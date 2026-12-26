#pragma once

#include <cmath>

// 3つの値の組。位置、向き、色などに使う。
struct Float3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    friend constexpr bool operator==(const Float3&, const Float3&) = default;
};

constexpr Float3 operator+(const Float3& a, const Float3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Float3 operator-(const Float3& a, const Float3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Float3 operator*(const Float3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }

// 内積。向きがそろうほど大きく、直角なら0になる。
constexpr float Dot(const Float3& a, const Float3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// 外積。aとbの両方に直角なベクトル。左手系では、左手の親指をa、人差し指をbとした、中指の向き。
constexpr Float3 Cross(const Float3& a, const Float3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float Length(const Float3& v) { return std::sqrt(Dot(v, v)); }

// 向きを変えずに、長さを1にする。長さ0のベクトルには使えない。
inline Float3 Normalize(const Float3& v) { return v * (1.0f / Length(v)); }
