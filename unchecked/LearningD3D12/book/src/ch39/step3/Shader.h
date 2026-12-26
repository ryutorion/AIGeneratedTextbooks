#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

// EXEの隣のShadersフォルダーから、コンパイル済みのシェーダーを読む。
// 壊れていれば例外を投げる。中身の一覧と、対応するPDBの有無も表示する。
std::vector<std::byte> LoadShader(std::wstring_view fileName);
