#pragma once

#include "LinearMath.h"

// 球が、画面に写る範囲に少しでも入っているか。入っていないのにtrueを返すことはあるが、その逆はない。
inline bool IsSphereVisible(const Float4x4& viewProjection, const Float3& center, float radius)
{
    // 行ベクトルでは、クリップ空間のx、y、z、wが、行列の列との内積になる。
    // 写る条件「-w ≦ x ≦ w」などを、位置についての平面の式に書き換える。
    const auto isInside = [&](int column, float sign)
    {
        const auto coefficient = [&](int row) { return viewProjection.m[row][3] + sign * viewProjection.m[row][column]; };
        const Float3 normal{coefficient(0), coefficient(1), coefficient(2)};
        return Dot(normal, center) + coefficient(3) >= -radius * Length(normal);
    };
    return isInside(0, 1.0f) && isInside(0, -1.0f) && isInside(1, 1.0f) && isInside(1, -1.0f) &&
           isInside(2, -1.0f); // z ≦ w。近い面より奥にあるか
}
