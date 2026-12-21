#include "memory.hpp"

#include <cstring>

namespace {

std::vector<int> parsePattern(const std::string& pattern) {
    std::vector<int> bytes;
    std::string token;
    for (char c : pattern) {
        if (c == ' ') {
            if (!token.empty()) {
                bytes.push_back(token == "?" ? -1 : std::stoi(token, nullptr, 16));
                token.clear();
            }
        } else {
            token += c;
        }
    }
    if (!token.empty()) {
        bytes.push_back(token == "?" ? -1 : std::stoi(token, nullptr, 16));
    }
    return bytes;
}

bool matchesAt(const std::vector<int>& pattern, const unsigned char* data, std::size_t offset) {
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != -1 && data[offset + i] != static_cast<unsigned char>(pattern[i])) {
            return false;
        }
    }
    return true;
}

DWORD findProcessIdByName(const wchar_t* processName) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    DWORD result = 0;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, processName) == 0) {
                result = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return result;
}

}

bool ProcessMemory::attach(const wchar_t* processName, const wchar_t* scanModuleName) {
    DWORD pid = findProcessIdByName(processName);
    if (pid == 0) {
        return false;
    }
    HANDLE process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!process) {
        return false;
    }
    uintptr_t moduleBase = 0;
    MODULEENTRY32W moduleEntry;
    moduleEntry.dwSize = sizeof(moduleEntry);
    HANDLE moduleSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (moduleSnapshot != INVALID_HANDLE_VALUE) {
        if (Module32FirstW(moduleSnapshot, &moduleEntry)) {
            do {
                if (_wcsicmp(moduleEntry.szModule, scanModuleName) == 0) {
                    moduleBase = reinterpret_cast<uintptr_t>(moduleEntry.modBaseAddr);
                    moduleSize_ = moduleEntry.modBaseSize;
                    break;
                }
            } while (Module32NextW(moduleSnapshot, &moduleEntry));
        }
        CloseHandle(moduleSnapshot);
    }
    if (moduleBase == 0) {
        CloseHandle(process);
        return false;
    }
    process_ = process;
    pid_ = pid;
    base_ = moduleBase;
    return true;
}

void ProcessMemory::detach() {
    if (process_) {
        CloseHandle(process_);
        process_ = nullptr;
    }
    base_ = 0;
    moduleSize_ = 0;
    pid_ = 0;
}

bool ProcessMemory::isAttached() const {
    return process_ != nullptr && base_ != 0;
}

DWORD ProcessMemory::pid() const {
    return pid_;
}

uintptr_t ProcessMemory::moduleBase() const {
    return base_;
}

std::size_t ProcessMemory::moduleSize() const {
    return moduleSize_;
}

bool ProcessMemory::readBytes(uintptr_t address, void* buffer, std::size_t size) const {
    if (!isAttached() || address == 0) {
        return false;
    }
    SIZE_T read = 0;
    return ReadProcessMemory(process_, reinterpret_cast<LPCVOID>(address), buffer, size, &read)
        && read == size;
}

std::uint64_t ProcessMemory::readU64(uintptr_t address) const {
    std::uint64_t value = 0;
    readBytes(address, &value, sizeof(value));
    return value;
}

std::int32_t ProcessMemory::readI32(uintptr_t address) const {
    std::int32_t value = 0;
    readBytes(address, &value, sizeof(value));
    return value;
}

float ProcessMemory::readF32(uintptr_t address) const {
    float value = 0.0f;
    readBytes(address, &value, sizeof(value));
    return value;
}

std::optional<uintptr_t> ProcessMemory::findPattern(const std::string& pattern) const {
    std::vector<int> bytes = parsePattern(pattern);
    if (bytes.empty() || !isAttached()) {
        return std::nullopt;
    }
    const std::size_t chunkSize = 1024 * 1024;
    const std::size_t overlap = bytes.size() - 1;
    std::vector<unsigned char> buffer(chunkSize + overlap);
    for (std::size_t offset = 0; offset < moduleSize_; offset += chunkSize) {
        std::size_t toRead = std::min(chunkSize + overlap, moduleSize_ - offset);
        if (!readBytes(base_ + offset, buffer.data(), toRead)) {
            continue;
        }
        std::size_t limit = toRead - bytes.size();
        for (std::size_t i = 0; i <= limit; ++i) {
            if (matchesAt(bytes, buffer.data(), i)) {
                return base_ + offset + i;
            }
        }
    }
    return std::nullopt;
}

std::optional<std::uint64_t> ProcessMemory::resolveRipRelative(uintptr_t instructionAddress) const {
    std::int32_t displacement = 0;
    if (!readBytes(instructionAddress + 3, &displacement, sizeof(displacement))) {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(
        static_cast<std::int64_t>(instructionAddress) + 7 + displacement);
}

std::optional<std::uint64_t> ProcessMemory::readPointerChain(
    uintptr_t start, const std::vector<std::uint32_t>& offsets) const {
    std::uint64_t value = readU64(start);
    if (value == 0) {
        return std::nullopt;
    }
    for (std::uint32_t offset : offsets) {
        value = readU64(value + offset);
        if (value == 0) {
            return std::nullopt;
        }
    }
    return value;
}