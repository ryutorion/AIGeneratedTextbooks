// 第3章の学習テスト。
// ライブラリのテストではなく、OS と C++ のメモリの性質を実際に確かめるためのテスト。

#include <gtest/gtest.h>

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

namespace {

// アドレスが align の倍数かどうか
bool IsAddressAligned(const void* p, std::size_t align)
{
    return reinterpret_cast<std::uintptr_t>(p) % align == 0;
}

// p を含むページの状態（MEM_RESERVE / MEM_COMMIT / MEM_FREE）を返す
DWORD QueryState(const void* p)
{
    MEMORY_BASIC_INFORMATION info{};
    ::VirtualQuery(p, &info, sizeof(info));
    return info.State;
}

} // namespace

//------------------------------------------------------------------------------
// 3.1 / 3.2 仮想メモリ
//------------------------------------------------------------------------------

TEST(MemoryBasicsTest, PageSizeAndAllocationGranularity)
{
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);

    // x64 Windows のページサイズは 4KB、予約の単位（アロケーション粒度）は 64KB
    EXPECT_EQ(info.dwPageSize, 4u * 1024u);
    EXPECT_EQ(info.dwAllocationGranularity, 64u * 1024u);
}

TEST(MemoryBasicsTest, ReserveThenCommit)
{
    constexpr std::size_t kPage = 4 * 1024;
    constexpr std::size_t kReserveSize = 1024 * 1024;

    // 予約：アドレス空間だけを確保する。物理メモリはまだ使わない
    auto* base = static_cast<std::byte*>(::VirtualAlloc(nullptr, kReserveSize, MEM_RESERVE, PAGE_NOACCESS));
    ASSERT_NE(base, nullptr);
    EXPECT_TRUE(IsAddressAligned(base, 64 * 1024)); // 予約の先頭は 64KB 境界になる
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_RESERVE));

    // コミット：予約した範囲の一部に物理メモリ（またはページファイル）を割り当てる
    void* committed = ::VirtualAlloc(base + kPage, kPage, MEM_COMMIT, PAGE_READWRITE);
    ASSERT_EQ(committed, base + kPage);
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_RESERVE));             // 先頭ページは予約のまま
    EXPECT_EQ(QueryState(base + kPage), static_cast<DWORD>(MEM_COMMIT));      // コミットしたページ
    EXPECT_EQ(QueryState(base + 2 * kPage), static_cast<DWORD>(MEM_RESERVE)); // 次のページも予約のまま

    // コミットしたばかりのメモリは 0 で埋められている
    for (std::size_t i = 0; i < kPage; ++i)
    {
        ASSERT_EQ(base[kPage + i], std::byte{0});
    }

    // デコミット：物理メモリを返す。アドレス空間は予約されたまま残る
    ASSERT_TRUE(::VirtualFree(base + kPage, kPage, MEM_DECOMMIT));
    EXPECT_EQ(QueryState(base + kPage), static_cast<DWORD>(MEM_RESERVE));

    // 解放：予約ごと返す。サイズには 0 を渡す決まり
    ASSERT_TRUE(::VirtualFree(base, 0, MEM_RELEASE));
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_FREE));
}

//------------------------------------------------------------------------------
// 3.3 アライメント
//------------------------------------------------------------------------------

TEST(MemoryBasicsTest, AlignmentOfTypes)
{
    EXPECT_EQ(alignof(char), 1u);
    EXPECT_EQ(alignof(int), 4u);
    EXPECT_EQ(alignof(double), 8u);
    EXPECT_EQ(alignof(void*), 8u);

    // MSVC では max_align_t は 8 だが、new が保証するアライメントは 16
    EXPECT_EQ(alignof(std::max_align_t), 8u);
    EXPECT_EQ(__STDCPP_DEFAULT_NEW_ALIGNMENT__, 16u);

    struct alignas(64) CacheAligned
    {
        int value;
    };
    EXPECT_EQ(alignof(CacheAligned), 64u);
    EXPECT_EQ(sizeof(CacheAligned), 64u); // サイズはアライメントの倍数に切り上げられる
}

TEST(MemoryBasicsTest, PaddingDependsOnMemberOrder)
{
    struct Bad
    {
        char a; // 1 バイト + 詰め物 3 バイト
        int b;  // 4 バイト
        char c; // 1 バイト + 詰め物 3 バイト
    };
    struct Good
    {
        int b;  // 4 バイト
        char a; // 1 バイト
        char c; // 1 バイト + 詰め物 2 バイト
    };
    EXPECT_EQ(sizeof(Bad), 12u);
    EXPECT_EQ(sizeof(Good), 8u);
}

TEST(MemoryBasicsTest, PowerOfTwoAlignmentByMask)
{
    // 2 のべき乗のアライメントなら、切り上げはビット演算でできる
    constexpr std::size_t kAlign = 16;
    constexpr std::size_t kMask = kAlign - 1;
    EXPECT_EQ((std::size_t{1} + kMask) & ~kMask, 16u);
    EXPECT_EQ((std::size_t{16} + kMask) & ~kMask, 16u);
    EXPECT_EQ((std::size_t{17} + kMask) & ~kMask, 32u);
}

//------------------------------------------------------------------------------
// 3.4 キャッシュ
//------------------------------------------------------------------------------

TEST(MemoryBasicsTest, CacheLineSize)
{
    // x64 のキャッシュラインは 64 バイト
    EXPECT_EQ(std::hardware_destructive_interference_size, 64u);
    EXPECT_EQ(std::hardware_constructive_interference_size, 64u);
}

//------------------------------------------------------------------------------
// 3.6 オブジェクトの生存期間
//------------------------------------------------------------------------------

namespace {

struct Counter
{
    static inline int s_alive = 0;
    int value;

    explicit Counter(int v) : value(v) { ++s_alive; }
    ~Counter() { --s_alive; }
};

struct Vec3
{
    float x, y, z;
};

} // namespace

TEST(MemoryBasicsTest, ConstructAtAndDestroyAt)
{
    // アロケータが返すのは「ただのバイト列」。オブジェクトは自分で作り、自分で壊す
    alignas(Counter) std::byte storage[sizeof(Counter)];

    Counter* c = std::construct_at(reinterpret_cast<Counter*>(storage), 42);
    EXPECT_EQ(c->value, 42);
    EXPECT_EQ(Counter::s_alive, 1);

    std::destroy_at(c);
    EXPECT_EQ(Counter::s_alive, 0);
}

TEST(MemoryBasicsTest, PlacementNewAndLaunder)
{
    alignas(Counter) std::byte storage[sizeof(Counter)];
    auto* first = ::new (storage) Counter(1);
    std::destroy_at(first);

    ::new (storage) Counter(2);
    // 元のバイト列のアドレスから新しいオブジェクトに触るときは std::launder を通す
    Counter* second = std::launder(reinterpret_cast<Counter*>(storage));
    EXPECT_EQ(second->value, 2);
    std::destroy_at(second);
}

TEST(MemoryBasicsTest, StartLifetimeAsForTrivialTypes)
{
    // ファイルから読んだバイト列などを、コピーせずにそのまま構造体として扱う
    alignas(Vec3) std::byte bytes[sizeof(Vec3)]{};
    const float values[3] = {1.0f, 2.0f, 3.0f};
    std::memcpy(bytes, values, sizeof(values));

    Vec3* v = std::start_lifetime_as<Vec3>(bytes);
    EXPECT_FLOAT_EQ(v->x, 1.0f);
    EXPECT_FLOAT_EQ(v->y, 2.0f);
    EXPECT_FLOAT_EQ(v->z, 3.0f);
}
