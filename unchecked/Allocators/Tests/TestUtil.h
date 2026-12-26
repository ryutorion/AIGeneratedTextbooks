#pragma once

// テストで共通して使う道具

#include "gmem/AsanSupport.h"
#include "gmem/Assert.h"

#include <cstddef>
#include <cstdint>

namespace gmem::test {

//------------------------------------------------------------------------------
// メモリの中身の確認
//   確保したブロックごとに違う模様を書き込み、後で模様が残っているか確かめる。
//   ブロックが重なっていたり、アロケータが管理情報で中身を壊したりすると模様が崩れる。
//------------------------------------------------------------------------------

inline std::byte PatternByte(std::uint32_t seed, std::size_t index) noexcept
{
    return static_cast<std::byte>((seed * 31u + static_cast<std::uint32_t>(index) * 7u) & 0xFFu);
}

inline void FillPattern(void* ptr, std::size_t size, std::uint32_t seed) noexcept
{
    auto* bytes = static_cast<std::byte*>(ptr);
    for (std::size_t i = 0; i < size; ++i)
    {
        bytes[i] = PatternByte(seed, i);
    }
}

[[nodiscard]] inline bool CheckPattern(const void* ptr, std::size_t size, std::uint32_t seed) noexcept
{
    const auto* bytes = static_cast<const std::byte*>(ptr);
    for (std::size_t i = 0; i < size; ++i)
    {
        if (bytes[i] != PatternByte(seed, i))
        {
            return false;
        }
    }
    return true;
}

//------------------------------------------------------------------------------
// PeekFreed
//   解放済みのメモリ（埋め尽くしの値）を、テストで確かめるために読む。
//   AddressSanitizer を有効にしたビルドでは、アロケータが解放済みのメモリに毒を入れているので、
//   読む 1 バイトだけ毒を抜いて読み、元に戻す。
//------------------------------------------------------------------------------

[[nodiscard]] inline std::byte PeekFreed(const std::byte* ptr, std::size_t index) noexcept
{
    const std::byte* p = ptr + index;
    GMEM_ASAN_UNPOISON(p, 1);
    const std::byte value = *p;
    GMEM_ASAN_POISON(p, 1);
    return value;
}

//------------------------------------------------------------------------------
// ScopedAssertCatcher
//   生きている間だけアサートのハンドラを差し替え、失敗の回数を数える。
//   アサートに失敗しても処理は続行する（AssertAction::Continue）。
//   ハンドラは関数ポインタなので、同時に使えるのは1つだけ。
//------------------------------------------------------------------------------

class ScopedAssertCatcher
{
public:
    ScopedAssertCatcher() noexcept
    {
        GMEM_ASSERT(s_current == nullptr, "ScopedAssertCatcher は入れ子にできません");
        s_current = this;
        m_previous = SetAssertHandler(&Handler);
    }

    ~ScopedAssertCatcher()
    {
        SetAssertHandler(m_previous);
        s_current = nullptr;
    }

    ScopedAssertCatcher(const ScopedAssertCatcher&) = delete;
    ScopedAssertCatcher& operator=(const ScopedAssertCatcher&) = delete;

    [[nodiscard]] int Count() const noexcept
    {
        return m_count;
    }

private:
    static AssertAction Handler(const AssertInfo&)
    {
        ++s_current->m_count;
        return AssertAction::Continue;
    }

    static inline ScopedAssertCatcher* s_current = nullptr;
    AssertHandler m_previous = nullptr;
    int m_count = 0;
};

} // namespace gmem::test

// アサートが無効な構成では、アサートを確かめるテストを飛ばす
#if GMEM_ENABLE_ASSERTS
#define GMEM_SKIP_IF_ASSERTS_DISABLED() static_cast<void>(0)
#else
#define GMEM_SKIP_IF_ASSERTS_DISABLED() GTEST_SKIP() << "この構成ではアサートが無効です"
#endif
