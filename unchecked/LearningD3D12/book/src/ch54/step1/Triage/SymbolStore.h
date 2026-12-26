#pragma once

#include <filesystem>
#include <map>
#include <string>

// ビルドの結果を、EXEの番号の名前のフォルダーへ写す。戻り値は、写した先。同じ番号の物があれば、何もしない。
std::filesystem::path StoreSymbols(const std::filesystem::path& build, const std::filesystem::path& store);

// 保管したシェーダーの、ハッシュから名前への表。
std::map<std::string, std::string> ReadShaderNames(const std::filesystem::path& folder);
