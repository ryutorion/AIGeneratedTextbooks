#pragma once

#include "Model.h"

#include <filesystem>

// glTF 2.0の.gltfファイルを読む。本書で使う範囲だけに対応し、それ以外は例外で知らせる。
// 対応: 別ファイルの.bin、三角形、浮動小数点の位置と法線とUV0、ノードの階層。
// 非対応: .glb、文字列に埋め込んだデータ、スパース、アニメーション、スキン、拡張。
Model LoadGltf(const std::filesystem::path& path);
