#include "ParticleSystem.h"

#include "gmem/MemoryArena.h"

#include <algorithm>

namespace mini {

ParticleSystem::ParticleSystem(gmem::ArenaRegion& region, Particle** aliveBuffer, std::size_t aliveCapacity) noexcept
    : m_pool(region), m_alive(aliveBuffer), m_aliveCapacity(aliveCapacity)
{
}

void ParticleSystem::Emit(std::size_t count, const float origin[3], std::uint32_t seed) noexcept
{
    std::uint32_t state = seed * 2654435761u + 1;
    auto random01 = [&state] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state & 0xFFFF) / 65535.0f;
    };

    for (std::size_t i = 0; i < count; ++i)
    {
        Particle* particle = m_aliveCount < m_aliveCapacity
                                 ? m_pool.Create(Particle{{origin[0], origin[1], origin[2]},
                                                          {random01() - 0.5f, random01() * 2.0f, random01() - 0.5f},
                                                          0.5f + random01() * 1.5f,
                                                          0.1f})
                                 : nullptr;
        if (particle == nullptr)
        {
            m_dropped += count - i; // 予算を使い切った。出さずに捨てる（見た目が少し寂しくなるだけ）
            return;
        }
        m_alive[m_aliveCount++] = particle;
    }
    m_peakAlive = std::max(m_peakAlive, m_aliveCount);
}

void ParticleSystem::Update(float deltaTime, gmem::JobSystem& jobs) noexcept
{
    // 1. 動かす：パーティクルどうしは独立しているので、ワーカーで並列に処理する
    jobs.ParallelFor(m_aliveCount, 1024, [this, deltaTime](std::size_t begin, std::size_t end, std::uint32_t) {
        for (std::size_t i = begin; i < end; ++i)
        {
            Particle& p = *m_alive[i];
            p.velocity[1] -= 9.8f * deltaTime;
            for (int axis = 0; axis < 3; ++axis)
            {
                p.position[axis] += p.velocity[axis] * deltaTime;
            }
            p.life -= deltaTime;
        }
    });

    // 2. 寿命が尽きたものをプールに返す。一覧からは、末尾と入れ替えて取り除く（順番は気にしない）
    for (std::size_t i = 0; i < m_aliveCount;)
    {
        if (m_alive[i]->life <= 0.0f)
        {
            m_pool.Destroy(m_alive[i]);
            m_alive[i] = m_alive[--m_aliveCount];
        }
        else
        {
            ++i;
        }
    }
}

} // namespace mini
