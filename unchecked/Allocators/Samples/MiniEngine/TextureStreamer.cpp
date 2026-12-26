#include "TextureStreamer.h"

#include "gmem/SizeLiterals.h"

#include <cstring>

namespace mini {

using namespace gmem::literals;

std::size_t TextureStreamer::TextureSize(std::uint32_t textureId) noexcept
{
    // 64KB 〜 4MB。小さいものが多く、大きいものは少ない
    constexpr std::size_t kSizes[] = {64_KiB, 64_KiB, 128_KiB, 256_KiB, 256_KiB, 512_KiB, 1_MiB, 4_MiB};
    return kSizes[(textureId * 2654435761u >> 16) % std::size(kSizes)];
}

bool TextureStreamer::Request(std::uint32_t textureId, std::uint64_t frame) noexcept
{
    Entry& entry = m_entries[textureId % kTextureCount];
    entry.lastUsedFrame = frame;
    if (m_heap.IsValid(entry.handle))
    {
        return true; // 読み込み済み
    }

    const std::size_t size = TextureSize(textureId);
    gmem::HeapHandle handle = m_heap.Allocate(size);
    // 末尾に空きがなければ、古いテクスチャを追い出して、詰め直してから、もう一度
    while (handle.IsNull())
    {
        if (!EvictOldest(frame))
        {
            ++m_stats.failures;
            return false;
        }
        if (m_heap.DeadBytes() >= size)
        {
            // 少しずつのデフラグが間に合わなかった。全体を詰め直す（このフレームは重くなる）
            ++m_stats.fullDefrags;
            m_heap.DefragmentAll();
        }
        handle = m_heap.Allocate(size);
    }

    // 実際のゲームでは、ここで非同期の読み込みを始める。ここでは決まった値で埋めるだけ
    std::memset(m_heap.Get(handle), static_cast<int>(textureId & 0xFF), size);
    entry.handle = handle;
    ++m_stats.loads;
    ++m_stats.resident;
    return true;
}

bool TextureStreamer::EvictOldest(std::uint64_t frame) noexcept
{
    // このフレームで使っていないもののうち、最も長く使っていないものを追い出す
    Entry* oldest = nullptr;
    for (Entry& entry : m_entries)
    {
        if (m_heap.IsValid(entry.handle) && entry.lastUsedFrame < frame &&
            (oldest == nullptr || entry.lastUsedFrame < oldest->lastUsedFrame))
        {
            oldest = &entry;
        }
    }
    if (oldest == nullptr)
    {
        return false;
    }
    m_heap.Free(oldest->handle);
    oldest->handle = {};
    ++m_stats.evictions;
    --m_stats.resident;
    return true;
}

void TextureStreamer::Update(std::uint64_t frame, std::uint64_t maxIdleFrames, std::size_t maxDefragBytes) noexcept
{
    for (Entry& entry : m_entries)
    {
        if (m_heap.IsValid(entry.handle) && entry.lastUsedFrame + maxIdleFrames < frame)
        {
            m_heap.Free(entry.handle); // 死んだ印を付けるだけ。O(1)
            entry.handle = {};
            ++m_stats.releases;
            --m_stats.resident;
        }
    }
    m_stats.bytesMoved += m_heap.Defragment(maxDefragBytes);
}

const void* TextureStreamer::Data(std::uint32_t textureId) const noexcept
{
    return m_heap.Get(m_entries[textureId % kTextureCount].handle);
}

} // namespace mini
