#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// windows.h の後に読み込む。
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

#include <cstdio>
#include <exception>
#include <filesystem>
#include <print>
#include <string>
#include <vector>

#include "mapped_file_system.h"
#include "minilink_core/driver.h"

namespace {

std::string to_utf8(const wchar_t* text) {
    const std::u8string utf8 = std::filesystem::path(text).u8string();
    return std::string(utf8.begin(), utf8.end());
}

// 環境変数の値。なければ空にする。
std::string environment_variable(const wchar_t* name) {
    std::wstring value(32767, L'\0');  // 環境変数の長さの上限
    value.resize(GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size())));
    return to_utf8(value.c_str());
}

// Windowsの機能を使うので、minilink_core ではなくこちらに置く。
std::string demangle(const std::string& name) {
    char buffer[4096];
    if (!name.starts_with('?') ||
        UnDecorateSymbolName(name.c_str(), buffer, sizeof(buffer), UNDNAME_COMPLETE) == 0) {
        return name;
    }
    return buffer;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) args.push_back(to_utf8(argv[i]));

        minilink::MappedFileSystem files;
        const minilink::RunResult result = minilink::run(
            args, files, {.demangler = demangle, .library_folders = environment_variable(L"LIB")});
        std::print(stdout, "{}", result.output);
        std::print(stderr, "{}", result.errors);
        return result.exit_code;
    } catch (const std::exception& e) {
        std::println(stderr, "minilink: internal error: {}", e.what());
        return 2;
    }
}
