#include "debug.hpp"

#include <cstdarg>
#include <cstdio>
#include <string>

namespace {

FILE* logFile = nullptr;

}

namespace dbg {

void openLog(const wchar_t* directory) {
    if (logFile) {
        return;
    }
    std::wstring path(directory);
    path += L"peter.log";
    logFile = _wfopen(path.c_str(), L"w");
    if (logFile) {
        setvbuf(logFile, nullptr, _IONBF, 0);
    }
}

int print(const char* format, ...) {
    if (!logFile) {
        return -1;
    }
    va_list args;
    va_start(args, format);
    const int result = vfprintf(logFile, format, args);
    va_end(args);
    return result;
}

}