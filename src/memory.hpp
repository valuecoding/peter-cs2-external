#pragma once

#include <windows.h>
#include <tlhelp32.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class ProcessMemory {
public:
    bool attach(const wchar_t* processName, const wchar_t* scanModuleName);
    void detach();

    bool isAttached() const;
    DWORD pid() const;
    uintptr_t moduleBase() const;
    std::size_t moduleSize() const;

    std::uint64_t readU64(uintptr_t address) const;
    std::int32_t readI32(uintptr_t address) const;
    float readF32(uintptr_t address) const;
    bool readBytes(uintptr_t address, void* buffer, std::size_t size) const;

    std::optional<uintptr_t> findPattern(const std::string& pattern) const;
    std::optional<std::uint64_t> resolveRipRelative(uintptr_t instructionAddress) const;
    std::optional<std::uint64_t> readPointerChain(uintptr_t start, const std::vector<std::uint32_t>& offsets) const;

private:
    HANDLE process_ = nullptr;
    uintptr_t base_ = 0;
    std::size_t moduleSize_ = 0;
    DWORD pid_ = 0;
};