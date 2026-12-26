#pragma once

// 第28章 ケーススタディ：パーティクルシステム（プール）
//   パーティクルは、毎フレーム数千個が生まれて消える。大きさはすべて同じ。
//   → プールアロケータが最適：確保と解放が O(1)、断片化しない、上限（予算）がはっきりしている。

#include "gmem/JobSystem.h"
#include "gmem/TypedPool.h"

#include <cstddef>
#include <cstdint>

namespace gmem {
class ArenaRegion;
}

namespace mini {

struct Particle
{
    float position[3];
    float velocity[3];
    float life; // 残りの寿命（秒）
    float size;
};

class ParticleSystem
{
public:
    // region をパーティクルのプールにする。生きているパーティクルの一覧（ポインタの配列）は
    // aliveBuffer に置く（プールの容量分の大きさが必要。MaxParticles で求める）
    ParticleSystem(gmem::ArenaRegion& region, Particle** aliveBuffer, std::size_t aliveCapacity) noexcept;

    [[nodiscard]] static std::size_t MaxParticles(std::size_t regionSize) noexcept
    {
        return regionSize / sizeof(Particle);
    }

    // count 個を origin から出す。プールが一杯なら、出せなかった数を数えて捨てる（落ちない）
    void Emit(std::size_t count, const float origin[3], std::uint32_t seed) noexcept;

    // 動かして、寿命が尽きたものをプールに返す
    void Update(float deltaTime, gmem::JobSystem& jobs) noexcept;

    [[nodiscard]] std::size_t AliveCount() const noexcept
    {
        return m_aliveCount;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_pool.Capacity();
    }

    [[nodiscard]] std::uint64_t DroppedCount() const noexcept
    {
        return m_dropped;
    }

    [[nodiscard]] std::size_t PeakAlive() const noexcept
    {
        return m_peakAlive;
    }

private:
    gmem::TypedPool<Particle> m_pool;
    Particle** m_alive;
    std::size_t m_aliveCapacity;
    std::size_t m_aliveCount = 0;
    std::size_t m_peakAlive = 0;
    std::uint64_t m_dropped = 0;
};

} // namespace mini
