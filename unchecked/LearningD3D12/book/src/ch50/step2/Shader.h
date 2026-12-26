#pragma once

#include <cstddef>
#include <string_view>
#include <span>
#include <string>
#include <vector>

// EXEの隣のShadersフォルダーから、コンパイル済みのシェーダーを読む。
// 壊れていれば例外を投げる。中身の一覧と、対応するPDBの有無も表示する。
std::vector<std::byte> LoadShader(std::wstring_view fileName);

// コンテナーの見出しにある、中身のハッシュ。16進数の文字で返す。
std::wstring ShaderHash(std::span<const std::byte> shader);
