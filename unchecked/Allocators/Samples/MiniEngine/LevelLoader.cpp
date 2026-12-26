#include "LevelLoader.h"

#include <cstring>

namespace mini {

bool LevelLoader::LoadPersistent(std::size_t bytes) noexcept
{
    void* persistent = m_stack.Allocate(bytes, 64);
    if (persistent == nullptr)
    {
        return false;
    }
    std::memset(persistent, 0, bytes);
    m_levelMarker = m_stack.GetMarker();
    return true;
}

const LevelData* LevelLoader::Load(std::uint32_t levelId, std::size_t objectCount) noexcept
{
    Unload();

    // 実際のゲームでは、ファイルから読み込んだデータを、確保したメモリに直接展開する
    auto* objects = static_cast<SceneObject*>(m_stack.Allocate(sizeof(SceneObject) * objectCount, alignof(SceneObject)));
    const std::size_t navMeshBytes = objectCount * 96;
    const std::size_t collisionBytes = objectCount * 160;
    auto* navMesh = static_cast<std::byte*>(m_stack.Allocate(navMeshBytes, 16));
    auto* collision = static_cast<std::byte*>(m_stack.Allocate(collisionBytes, 16));
    if (objects == nullptr || navMesh == nullptr || collision == nullptr)
    {
        m_stack.RewindTo(m_levelMarker); // 途中まで作ったものも、まとめて捨てる
        return nullptr;
    }

    // 物を格子状に並べる（レベルごとに少しずつずらす）
    for (std::size_t i = 0; i < objectCount; ++i)
    {
        const auto x = static_cast<float>(i % 128) * 4.0f;
        const auto z = static_cast<float>(i / 128) * 4.0f;
        objects[i] = SceneObject{{x + static_cast<float>(levelId), 0.0f, z}, 1.0f + static_cast<float>(i % 3),
                                 static_cast<std::uint32_t>(i % 200), static_cast<std::uint32_t>((i * 7 + levelId) % 32)};
    }
    std::memset(navMesh, 0, navMeshBytes);
    std::memset(collision, 0, collisionBytes);

    m_level = LevelData{levelId, {objects, objectCount}, {navMesh, navMeshBytes}, {collision, collisionBytes}};
    m_loaded = true;
    ++m_loadCount;
    return &m_level;
}

void LevelLoader::Unload() noexcept
{
    if (!m_loaded)
    {
        return;
    }
    // レベルのデータは、トリビアルに壊せる型だけで作っているので、デストラクタを呼ぶ必要はない。
    // デストラクタが必要な物を置くなら、第25章の ScopeStack を使う
    m_stack.RewindTo(m_levelMarker);
    m_level = LevelData{};
    m_loaded = false;
}

} // namespace mini
