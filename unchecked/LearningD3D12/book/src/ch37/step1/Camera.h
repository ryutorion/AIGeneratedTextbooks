#pragma once

#include "LinearMath.h"

#include <algorithm>
#include <cmath>
#include <numbers>

// 位置と向きを持つカメラ。向きは、左右の回転（yaw）と上下の回転（pitch）で表す。
class Camera
{
public:
    Camera(const Float3& position, float yaw, float pitch) : position_(position), yaw_(yaw), pitch_(pitch) {}

    // ラジアンで回す。yawは右、pitchは下が正。真上と真下の手前で止める。
    void Turn(float yaw, float pitch)
    {
        constexpr float limit = std::numbers::pi_v<float> / 2.0f - 0.01f;
        yaw_ = std::remainder(yaw_ + yaw, 2.0f * std::numbers::pi_v<float>); // 増え続けて粗くなるのを防ぐ
        pitch_ = std::clamp(pitch_ + pitch, -limit, limit);
    }

    // カメラから見た向きで動かす。xは右、zは前。yだけは、世界の真上。
    void Move(const Float3& amount)
    {
        const Float3 inPlane = TransformDirection({amount.x, 0.0f, amount.z}, Rotation());
        position_ = position_ + inPlane + Float3{0.0f, amount.y, 0.0f};
    }

    // カメラを置く変換（回転してから移動）の、逆の変換。
    Float4x4 View() const { return Translation(position_ * -1.0f) * RotationY(-yaw_) * RotationX(-pitch_); }

    const Float3& Position() const { return position_; }
    Float3 Forward() const { return TransformDirection({0.0f, 0.0f, 1.0f}, Rotation()); }

    // カメラの向き。先に上下、次に左右。逆にすると、画面が傾く。
    Float4x4 Rotation() const { return RotationX(pitch_) * RotationY(yaw_); }

private:
    Float3 position_;
    float yaw_;
    float pitch_;
};
