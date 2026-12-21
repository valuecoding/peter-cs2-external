#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

class CollisionMap {
public:
    bool load(const std::filesystem::path& path, const std::string& expectedMap);
    void clear();
    bool visible(const std::array<float, 3>& from, const std::array<float, 3>& to) const;
    bool isReady() const;
    std::uint32_t triangleCount() const;

private:
    struct Node {
        std::array<float, 6> bounds{};
        std::int32_t left = -1;
        std::int32_t right = -1;
        std::uint32_t start = 0;
        std::uint32_t count = 0;
    };

    std::vector<std::array<float, 9>> triangles_;
    std::vector<std::uint32_t> order_;
    std::vector<Node> nodes_;
    bool ready_ = false;

    std::int32_t buildNode(std::uint32_t start, std::uint32_t count);
    bool intersectsTriangle(std::uint32_t index, const std::array<float, 3>& origin,
                            const std::array<float, 3>& direction) const;
    bool intersectsBounds(const std::array<float, 6>& bounds,
                          const std::array<float, 3>& origin,
                          const std::array<float, 3>& direction) const;
};
