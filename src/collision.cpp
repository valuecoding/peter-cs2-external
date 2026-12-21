#include "collision.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace {

constexpr float kEpsilon = 0.00001f;
constexpr float kEndpointMargin = 0.125f;
constexpr float kMaxDistance = 32768.0f;
constexpr std::uint32_t kLeafSize = 12;

void includePoint(std::array<float, 6>& bounds, const float* point) {
    for (int axis = 0; axis < 3; ++axis) {
        bounds[axis] = std::min(bounds[axis], point[axis]);
        bounds[axis + 3] = std::max(bounds[axis + 3], point[axis]);
    }
}

bool positiveBounds(const std::array<float, 6>& bounds) {
    for (float value : bounds) {
        if (!std::isfinite(value) || std::fabs(value) > kMaxDistance) {
            return false;
        }
    }
    return true;
}

}

void CollisionMap::clear() {
    triangles_.clear();
    order_.clear();
    nodes_.clear();
    ready_ = false;
}

bool CollisionMap::load(const std::filesystem::path& path, const std::string& expectedMap) {
    clear();
    if (expectedMap.empty() || expectedMap.size() > 31 || path.filename() != expectedMap + ".col") {
        return false;
    }
    for (char value : expectedMap) {
        if (!(value >= 'a' && value <= 'z') && !(value >= '0' && value <= '9') && value != '_') {
            return false;
        }
    }
    std::error_code error;
    const std::uintmax_t fileSize = std::filesystem::file_size(path, error);
    if (error || fileSize < 104 || fileSize > 768ull * 1024ull * 1024ull) {
        return false;
    }
    const std::uint64_t declaredSize = (fileSize - 68ull) / 36ull;
    if (declaredSize == 0 || declaredSize > std::numeric_limits<std::uint32_t>::max()
        || fileSize != 68ull + declaredSize * 36ull) {
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    std::array<unsigned char, 68> header{};
    if (!stream.read(reinterpret_cast<char*>(header.data()), header.size())) {
        return false;
    }
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    std::memcpy(&version, header.data() + 4, sizeof(version));
    std::memcpy(&count, header.data() + 64, sizeof(count));
    std::array<float, 6> fileBounds{};
    std::memcpy(fileBounds.data(), header.data() + 40, 6 * sizeof(float));
    if (std::memcmp(header.data(), "PCOL", 4) != 0 || version != 1
        || count != declaredSize || !positiveBounds(fileBounds)) {
        return false;
    }
    if (std::memcmp(header.data() + 8, expectedMap.data(), expectedMap.size()) != 0
        || header[8 + expectedMap.size()] != 0) {
        return false;
    }
    std::vector<std::array<float, 9>> triangles(count);
    if (!stream.read(reinterpret_cast<char*>(triangles.data()), triangles.size() * 36ull)) {
        clear();
        return false;
    }
    triangles_ = std::move(triangles);
    order_.resize(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        order_[index] = index;
        for (float value : triangles_[index]) {
            if (!std::isfinite(value) || std::fabs(value) > kMaxDistance) {
                clear();
                return false;
            }
        }
    }
    try {
        nodes_.reserve(static_cast<std::size_t>(2 * count / kLeafSize + 1));
        buildNode(0, count);
    } catch (...) {
        clear();
        return false;
    }
    if (nodes_.empty()) {
        clear();
        return false;
    }
    for (int axis = 0; axis < 6; ++axis) {
        if (std::fabs(nodes_[0].bounds[axis] - fileBounds[axis]) > 0.01f) {
            clear();
            return false;
        }
    }
    ready_ = true;
    return true;
}

std::int32_t CollisionMap::buildNode(std::uint32_t start, std::uint32_t count) {
    const std::int32_t nodeIndex = static_cast<std::int32_t>(nodes_.size());
    nodes_.push_back({});
    Node& node = nodes_.back();
    node.bounds = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                   std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
                   -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
    for (std::uint32_t index = start; index < start + count; ++index) {
        const auto& triangle = triangles_[order_[index]];
        includePoint(node.bounds, triangle.data());
        includePoint(node.bounds, triangle.data() + 3);
        includePoint(node.bounds, triangle.data() + 6);
    }
    if (count <= kLeafSize) {
        node.start = start;
        node.count = count;
        return nodeIndex;
    }
    int axis = 0;
    float extent = node.bounds[3] - node.bounds[0];
    for (int current = 1; current < 3; ++current) {
        const float candidate = node.bounds[current + 3] - node.bounds[current];
        if (candidate > extent) {
            extent = candidate;
            axis = current;
        }
    }
    const std::uint32_t middle = start + count / 2;
    auto center = [this, axis](std::uint32_t index) {
        const auto& triangle = triangles_[index];
        return (triangle[axis] + triangle[axis + 3] + triangle[axis + 6]) / 3.0f;
    };
    std::nth_element(order_.begin() + start, order_.begin() + middle,
                     order_.begin() + start + count, [center](std::uint32_t left, std::uint32_t right) {
                         return center(left) < center(right);
                     });
    const std::int32_t left = buildNode(start, count / 2);
    const std::int32_t right = buildNode(start + count / 2, count - count / 2);
    nodes_[nodeIndex].left = left;
    nodes_[nodeIndex].right = right;
    return nodeIndex;
}

bool CollisionMap::intersectsBounds(const std::array<float, 6>& bounds,
                                    const std::array<float, 3>& origin,
                                    const std::array<float, 3>& direction) const {
    float nearDistance = 0.0f;
    float farDistance = 1.0f;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(direction[axis]) < kEpsilon) {
            if (origin[axis] < bounds[axis] || origin[axis] > bounds[axis + 3]) {
                return false;
            }
            continue;
        }
        const float inverse = 1.0f / direction[axis];
        float first = (bounds[axis] - origin[axis]) * inverse;
        float second = (bounds[axis + 3] - origin[axis]) * inverse;
        if (first > second) {
            std::swap(first, second);
        }
        nearDistance = std::max(nearDistance, first);
        farDistance = std::min(farDistance, second);
        if (nearDistance > farDistance) {
            return false;
        }
    }
    return farDistance >= 0.0f && nearDistance <= 1.0f;
}

bool CollisionMap::intersectsTriangle(std::uint32_t index,
                                      const std::array<float, 3>& origin,
                                      const std::array<float, 3>& direction) const {
    const auto& values = triangles_[order_[index]];
    std::array<float, 3> edge1{};
    std::array<float, 3> edge2{};
    std::array<float, 3> distance{};
    std::array<float, 3> p{};
    std::array<float, 3> q{};
    for (int axis = 0; axis < 3; ++axis) {
        edge1[axis] = values[axis + 3] - values[axis];
        edge2[axis] = values[axis + 6] - values[axis];
        distance[axis] = origin[axis] - values[axis];
    }
    p[0] = direction[1] * edge2[2] - direction[2] * edge2[1];
    p[1] = direction[2] * edge2[0] - direction[0] * edge2[2];
    p[2] = direction[0] * edge2[1] - direction[1] * edge2[0];
    const float determinant = edge1[0] * p[0] + edge1[1] * p[1] + edge1[2] * p[2];
    if (std::fabs(determinant) < kEpsilon) {
        return false;
    }
    const float inverse = 1.0f / determinant;
    const float u = (distance[0] * p[0] + distance[1] * p[1] + distance[2] * p[2]) * inverse;
    if (u < -kEpsilon || u > 1.0f + kEpsilon) {
        return false;
    }
    q[0] = distance[1] * edge1[2] - distance[2] * edge1[1];
    q[1] = distance[2] * edge1[0] - distance[0] * edge1[2];
    q[2] = distance[0] * edge1[1] - distance[1] * edge1[0];
    const float v = (direction[0] * q[0] + direction[1] * q[1] + direction[2] * q[2]) * inverse;
    if (v < -kEpsilon || u + v > 1.0f + kEpsilon) {
        return false;
    }
    const float along = (edge2[0] * q[0] + edge2[1] * q[1] + edge2[2] * q[2]) * inverse;
    return along > kEpsilon && along < 1.0f - kEpsilon;
}

bool CollisionMap::visible(const std::array<float, 3>& from, const std::array<float, 3>& to) const {
    if (!ready_) {
        return false;
    }
    for (float value : from) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    for (float value : to) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    std::array<float, 3> delta = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    const float distance = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    if (distance < kEpsilon || distance > kMaxDistance) {
        return false;
    }
    const float fraction = std::clamp(1.0f - kEndpointMargin / distance, 0.0f, 1.0f);
    if (fraction <= kEpsilon) {
        return false;
    }
    const std::array<float, 3> direction = {delta[0] * fraction, delta[1] * fraction,
                                            delta[2] * fraction};
    std::vector<std::int32_t> pending;
    pending.reserve(64);
    pending.push_back(0);
    while (!pending.empty()) {
        const std::int32_t nodeIndex = pending.back();
        pending.pop_back();
        const Node& node = nodes_[nodeIndex];
        if (node.count == 0 && !intersectsBounds(node.bounds, from, direction)) {
            continue;
        }
        if (node.count != 0) {
            for (std::uint32_t offset = 0; offset < node.count; ++offset) {
                if (intersectsTriangle(node.start + offset, from, direction)) {
                    return false;
                }
            }
        } else {
            pending.push_back(node.left);
            pending.push_back(node.right);
        }
    }
    return true;
}

bool CollisionMap::isReady() const {
    return ready_;
}

std::uint32_t CollisionMap::triangleCount() const {
    return static_cast<std::uint32_t>(triangles_.size());
}
