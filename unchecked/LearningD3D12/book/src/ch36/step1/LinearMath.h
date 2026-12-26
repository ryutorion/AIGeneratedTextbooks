#pragma once

#include <array>
#include <cmath>
#include <cstddef>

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

struct Float4
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

// 4行4列の行列。m[行][列]の順に、行ごとに並ぶ（行優先）。HLSLも-Zprで同じ並びにする。
struct Float4x4
{
    std::array<std::array<float, 4>, 4> m{};
};

// ベクトルは行として、左から掛ける（行ベクトル）。
constexpr Float4 operator*(const Float4& v, const Float4x4& matrix)
{
    const auto& m = matrix.m;
    return {
        v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + v.w * m[3][0],
        v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + v.w * m[3][1],
        v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + v.w * m[3][2],
        v.x * m[0][3] + v.y * m[1][3] + v.z * m[2][3] + v.w * m[3][3],
    };
}

// aの変換をしてから、bの変換をする行列。左から右へ、行う順に並べる。
constexpr Float4x4 operator*(const Float4x4& a, const Float4x4& b)
{
    Float4x4 result;
    for (std::size_t row = 0; row < 4; ++row)
    {
        for (std::size_t column = 0; column < 4; ++column)
        {
            for (std::size_t k = 0; k < 4; ++k)
            {
                result.m[row][column] += a.m[row][k] * b.m[k][column];
            }
        }
    }
    return result;
}

constexpr Float4x4 Identity()
{
    return {{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}};
}

constexpr Float4x4 Scaling(const Float3& s)
{
    return {{{{s.x, 0, 0, 0}, {0, s.y, 0, 0}, {0, 0, s.z, 0}, {0, 0, 0, 1}}}};
}

constexpr Float4x4 Translation(const Float3& t)
{
    return {{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {t.x, t.y, t.z, 1}}}};
}

// 角度はラジアン。回る向きは、xからy、yからz、zからxへ向かうほうが正。
inline Float4x4 RotationX(float angle)
{
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {{{{1, 0, 0, 0}, {0, c, s, 0}, {0, -s, c, 0}, {0, 0, 0, 1}}}};
}

inline Float4x4 RotationY(float angle)
{
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {{{{c, 0, -s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}, {0, 0, 0, 1}}}};
}

inline Float4x4 RotationZ(float angle)
{
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {{{{c, s, 0, 0}, {-s, c, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}}};
}

// 長さが1のクォータニオン（x, y, z, w）が表す回転。軸の向きaを中心に角度θだけ回すとき、値は(a×sin(θ/2), cos(θ/2))。
constexpr Float4x4 RotationQuaternion(const Float4& q)
{
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;
    return {{{{1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy), 0},
              {2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 0},
              {2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy), 0},
              {0, 0, 0, 1}}}};
}

// 位置を変換する。平行移動も効く。
constexpr Float3 TransformPoint(const Float3& p, const Float4x4& matrix)
{
    const Float4 r = Float4{p.x, p.y, p.z, 1.0f} * matrix;
    return {r.x, r.y, r.z};
}

// 向きを変換する。平行移動は効かない。
constexpr Float3 TransformDirection(const Float3& d, const Float4x4& matrix)
{
    const Float4 r = Float4{d.x, d.y, d.z, 0.0f} * matrix;
    return {r.x, r.y, r.z};
}

// 遠近を付ける投影。カメラは原点にいて、+zの向きを見る。
// fovYは縦の画角（ラジアン）、aspectは幅÷高さ。奥行きは、nearが1、無限の遠くが0になる（Reversed-Z）。
inline Float4x4 Perspective(float fovY, float aspect, float nearZ)
{
    const float focal = 1.0f / std::tan(fovY / 2.0f);
    return {{{{focal / aspect, 0, 0, 0}, {0, focal, 0, 0}, {0, 0, 0, 1}, {0, 0, nearZ, 0}}}};
}

// 遠近を付けない投影。+zの向きを見て、幅と高さの範囲が画面に収まる。奥行きは、0が1、farZが0になる（Reversed-Z）。
constexpr Float4x4 Orthographic(float width, float height, float farZ)
{
    return {{{{2.0f / width, 0, 0, 0}, {0, 2.0f / height, 0, 0}, {0, 0, -1.0f / farZ, 0}, {0, 0, 1, 1}}}};
}

// 原点から、forwardの向き（長さ1）を見る変換。真上か真下を見るとき以外に使える。
inline Float4x4 LookTo(const Float3& forward)
{
    const Float3 right = Normalize(Cross({0.0f, 1.0f, 0.0f}, forward));
    const Float3 up = Cross(forward, right);
    return {{{{right.x, up.x, forward.x, 0}, {right.y, up.y, forward.y, 0}, {right.z, up.z, forward.z, 0}, {0, 0, 0, 1}}}};
}

// 投影した位置を、NDCで返す。
constexpr Float3 ProjectPoint(const Float3& p, const Float4x4& matrix)
{
    const Float4 r = Float4{p.x, p.y, p.z, 1.0f} * matrix;
    return {r.x / r.w, r.y / r.w, r.z / r.w};
}
