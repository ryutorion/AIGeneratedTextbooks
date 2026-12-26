#pragma once

#include "Geometry.h"
#include "LinearMath.h"

#include <cstdint>
#include <string>
#include <vector>

// 表面の性質。
struct ModelMaterial
{
    Float4 color{1.0f, 1.0f, 1.0f, 1.0f}; // 画像の色に掛ける。光の量
    float metallic = 0.0f;                // 1なら金属
    float roughness = 1.0f;               // 0なら鏡、1ならざらざら
    std::string image;                    // 画像のファイル名。なければ空
};

// 1つの材質で描ける形。
struct ModelPart
{
    MeshData mesh;
    std::uint32_t material = 0;
};

// 形を置く場所。同じ形を、何か所に置いてもよい。
struct ModelInstance
{
    std::uint32_t part = 0;
    Float4x4 world;
};

// ファイルから読んだモデル。GPUのことは知らない。左手系で、面は外から見て時計回り。
struct Model
{
    std::vector<ModelMaterial> materials;
    std::vector<ModelPart> parts;
    std::vector<ModelInstance> instances;
};
