#include "gmem/GuardedPageAllocator.h"

#include <new>

namespace gmem {

namespace {

constexpr std::uint64_t kMagic = 0x6A4A'8DED'BA6E'5EEDull;

} // namespace

GuardedPageAllocator::GuardedPageAllocator(std::size_t reserveSize) noexcept : m_pageSize(GetPageSize())
{
    auto memory = VirtualMemory::Reserve(reserveSize);
    GMEM_ASSERT(memory.has_value(), "アドレス空間を予約できませんでした");
    if (memory)
    {
        m_memory = std::move(*memory);
    }
}

void* GuardedPageAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment) && alignment <= m_pageSize, "alignment はページサイズ以下の 2 のべき乗であること");
    if (size == 0 || size > m_memory.Size())
    {
        return nullptr;
    }

    // ヘッダのページ + データのページ + ガードページ
    const std::size_t blockBytes = AlignUp(size, alignment);
    const std::size_t dataPages = AlignUp(blockBytes, m_pageSize) / m_pageSize;
    const std::size_t totalBytes = (1 + dataPages + 1) * m_pageSize;
    if (totalBytes > m_memory.Size() - m_next)
    {
        return nullptr; // 予約したアドレス空間を使い切った
    }

    const std::size_t headerOffset = m_next;
    if (!m_memory.Commit(headerOffset, (1 + dataPages) * m_pageSize)) // ガードページはコミットしない
    {
        return nullptr;
    }
    m_next += totalBytes;

    std::byte* headerPage = m_memory.Base() + headerOffset;
    ::new (headerPage) Header{kMagic, size, dataPages};

    // ブロックを、データのページの末尾（ガードページの直前）に置く
    std::byte* dataEnd = headerPage + (1 + dataPages) * m_pageSize;
    std::byte* block = dataEnd - blockBytes;
    ++m_liveCount;
    return block;
}

void GuardedPageAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");

    // ブロックはデータの最初のページの中にあるので、その1つ前のページがヘッダのページ
    std::byte* firstDataPage = m_memory.Base() + AlignDown(static_cast<std::size_t>(static_cast<std::byte*>(ptr) - m_memory.Base()), m_pageSize);
    std::byte* headerPage = firstDataPage - m_pageSize;
    // 二重解放なら、ヘッダのページはコミットが解除されているので、ここでアクセス違反になる
    const Header* header = std::launder(reinterpret_cast<const Header*>(headerPage));
    GMEM_ASSERT(header->magic == kMagic, "このアロケータのブロックではありません");

    // ヘッダとデータのページのコミットを解除する。以後、このブロックに触るとアクセス違反になる。
    // アドレスは使い回さないので、解放した後のアクセスは必ず検出できる
    m_memory.Decommit(static_cast<std::size_t>(headerPage - m_memory.Base()), (1 + header->dataPages) * m_pageSize);
    --m_liveCount;
}

} // namespace gmem
