#pragma once

#include "LinearMath.h"

#include <windows.h>

// 光の側から見た奥行きを描く、テクスチャの大きさ。縦も横も同じ。
inline constexpr UINT ShadowMapSize = 4096;

// 平行光の側から見る変換。toLightは光が来る向き、centerとradiusは、影を付ける範囲を囲む球。
Float4x4 LightViewProjection(const Float3& toLight, const Float3& center, float radius);
