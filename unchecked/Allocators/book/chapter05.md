# 第5章 システムメモリの一括確保とメモリアリーナ

[← 前章：アロケータ共通インターフェースの設計](chapter04.md) ｜ [目次へ戻る](README.md) ｜ [次章：テストとベンチマークの基盤づくり →](chapter06.md)

本章では、本書の大原則「起動時に OS からメモリを一度だけ確保し、それだけを管理する」を実現する2つのクラスを作ります。

- **`VirtualMemory`**：OS の仮想メモリ API（`VirtualAlloc` / `VirtualFree`）を包む RAII クラス
- **`MemoryArena`**：予約したアドレス空間を、サブシステムごとの名前付きの領域（`ArenaRegion`）に切り分けるクラス

第2部以降のアロケータは、すべて `ArenaRegion` からメモリを受け取って動きます。

## 5.1 「最初に一度だけ OS から確保する」設計

[第1章](chapter01.md)で、メモリ予算とメモリマップの考え方を説明しました。本章で作るのは、そのメモリマップを実際のアドレス空間に作る仕組みです。

```mermaid
flowchart TD
    Start["起動"] --> Init["MemoryArena::Initialize<br/>アドレス空間を予約（例：8GB）"]
    Init --> R1["CreateRegion: Engine 256MB<br/>Upfront + prefault"]
    Init --> R2["CreateRegion: Level 1GB<br/>OnDemand"]
    Init --> R3["CreateRegion: Frame 64MB<br/>Upfront + prefault"]
    R1 --> A1["LinearAllocator（第7章）"]
    R2 --> A2["StackAllocator（第8章）"]
    R3 --> A3["FrameAllocator（第10章）"]
    A1 --> Run["ゲームループ<br/>OS は呼ばない"]
    A2 --> Run
    A3 --> Run
```

使い方のイメージは次のとおりです。

```cpp
using namespace gmem::literals;

gmem::MemoryArena arena;
if (auto result = arena.Initialize({.reserveSize = 8_GiB}); !result)
{
    Fatal("アドレス空間を予約できません: {}", gmem::ToString(result.error()));
}

auto engine = arena.CreateRegion({.name = "Engine", .size = 256_MiB, .prefault = true});
auto level  = arena.CreateRegion({.name = "Level", .size = 1_GiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
// engine、level をそれぞれのアロケータに渡す
```

### 設計上の判断

**1つの大きな予約から切り出す。** 領域ごとに `VirtualAlloc` で予約することもできますが、1つの予約から切り出すことにしました。すべての領域が連続したアドレス範囲に収まるので、「このポインタは gmem が管理するメモリか」を範囲の比較1回で判定できます。また、予約は 64KB 単位なので、小さな領域をたくさん予約すると端数のアドレス空間が無駄になります。

**領域の大きさが予算。** 領域は作るときに大きさが決まり、後から大きくできません。この大きさが、そのサブシステムのメモリ予算です。予算を超えた確保は、その領域の中で失敗します。他の領域のメモリを使ってしまうことはありません。

**領域は起動時に作る。** `CreateRegion` は起動時にメインスレッドから呼ぶ前提で、スレッドセーフにはしていません。領域を解放して作り直す機能もありません。動的に作ったり消したりする必要があるメモリは、領域の中でアロケータが管理します。

## 5.2 `VirtualMemory` クラス：予約・コミット・解放の RAII ラッパ

まず、OS の API を直接使う部分を1つのクラスに閉じ込めます。`<Windows.h>` を読み込むのは `.cpp` ファイルだけにして、ヘッダからは Windows の型やマクロが漏れないようにします。こうしておけば、別のプラットフォームに移植するときも、このクラスの `.cpp` を書き換えるだけで済みます。

**`Allocators/include/gmem/VirtualMemory.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/MemoryError.h"

#include <cstddef>

namespace gmem {

// OS のページサイズ（x64 Windows では 4KB）
[[nodiscard]] std::size_t GetPageSize() noexcept;

// アドレス空間を予約する単位（x64 Windows では 64KB）
[[nodiscard]] std::size_t GetAllocationGranularity() noexcept;

//------------------------------------------------------------------------------
// VirtualMemory
//   OS から予約したアドレス空間を所有する RAII クラス。
//   予約・コミット・デコミット・解放を、OS の API を直接使わずに行えるようにする。
//   ムーブはできるがコピーはできない（予約の持ち主は常に1つ）。
//------------------------------------------------------------------------------

class VirtualMemory
{
public:
    // 何も予約していない空の状態
    VirtualMemory() noexcept = default;
    ~VirtualMemory();

    VirtualMemory(VirtualMemory&& other) noexcept;
    VirtualMemory& operator=(VirtualMemory&& other) noexcept;
    VirtualMemory(const VirtualMemory&) = delete;
    VirtualMemory& operator=(const VirtualMemory&) = delete;

    // size バイトのアドレス空間を予約する。size は予約の単位（64KB）に切り上げる。
    // 予約しただけのメモリにはアクセスできない。使う前に Commit すること。
    [[nodiscard]] static MemoryResult<VirtualMemory> Reserve(std::size_t size) noexcept;

    // [offset, offset + size) をコミットして読み書きできるようにする。
    // offset と size はページサイズの倍数であること。すでにコミット済みのページを含んでもよい。
    [[nodiscard]] MemoryResult<void> Commit(std::size_t offset, std::size_t size) noexcept;

    // [offset, offset + size) のコミットを解除して物理メモリを返す。予約は残る。
    // offset と size はページサイズの倍数であること。
    void Decommit(std::size_t offset, std::size_t size) noexcept;

    // 予約ごと解放して空の状態に戻す。
    void Release() noexcept;

    [[nodiscard]] std::byte* Base() const noexcept
    {
        return m_base;
    }

    // 予約した大きさ（予約の単位に切り上げた後の値）
    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] bool IsReserved() const noexcept
    {
        return m_base != nullptr;
    }

    [[nodiscard]] bool Contains(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_base, m_size);
    }

private:
    VirtualMemory(std::byte* base, std::size_t size) noexcept : m_base(base), m_size(size) {}

    // [offset, offset + size) がページ境界にそろっていて、予約の範囲内なら true
    [[nodiscard]] bool IsValidPageRange(std::size_t offset, std::size_t size) const noexcept;

    std::byte* m_base = nullptr;
    std::size_t m_size = 0;
};

} // namespace gmem
```


**`Allocators/src/VirtualMemory.cpp`**（新規）

```cpp
#include "gmem/VirtualMemory.h"

#include <Windows.h>

#include <limits>
#include <utility>

namespace gmem {
namespace {

// GetSystemInfo の結果は変わらないので、最初の1回だけ取得する
const SYSTEM_INFO& SystemInfo() noexcept
{
    static const SYSTEM_INFO info = [] {
        SYSTEM_INFO result{};
        ::GetSystemInfo(&result);
        return result;
    }();
    return info;
}

// VirtualAlloc の失敗理由を MemoryError に変換する
MemoryError ToMemoryError(DWORD lastError, MemoryError outOfMemory) noexcept
{
    switch (lastError)
    {
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
    case ERROR_COMMITMENT_LIMIT:
        return outOfMemory;
    case ERROR_INVALID_PARAMETER:
        return MemoryError::InvalidArgument;
    default:
        return MemoryError::SystemCallFailed;
    }
}

} // namespace

std::size_t GetPageSize() noexcept
{
    return SystemInfo().dwPageSize;
}

std::size_t GetAllocationGranularity() noexcept
{
    return SystemInfo().dwAllocationGranularity;
}

VirtualMemory::~VirtualMemory()
{
    Release();
}

VirtualMemory::VirtualMemory(VirtualMemory&& other) noexcept
    : m_base(std::exchange(other.m_base, nullptr)), m_size(std::exchange(other.m_size, 0))
{
}

VirtualMemory& VirtualMemory::operator=(VirtualMemory&& other) noexcept
{
    if (this != &other)
    {
        Release();
        m_base = std::exchange(other.m_base, nullptr);
        m_size = std::exchange(other.m_size, 0);
    }
    return *this;
}

MemoryResult<VirtualMemory> VirtualMemory::Reserve(std::size_t size) noexcept
{
    if (size == 0)
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }

    const std::size_t granularity = GetAllocationGranularity();
    if (size > std::numeric_limits<std::size_t>::max() - granularity)
    {
        return std::unexpected(MemoryError::OutOfAddressSpace); // 切り上げるとあふれる
    }
    const std::size_t reserveSize = AlignUp(size, granularity);

    void* base = ::VirtualAlloc(nullptr, reserveSize, MEM_RESERVE, PAGE_NOACCESS);
    if (base == nullptr)
    {
        return std::unexpected(ToMemoryError(::GetLastError(), MemoryError::OutOfAddressSpace));
    }
    return VirtualMemory(static_cast<std::byte*>(base), reserveSize);
}

bool VirtualMemory::IsValidPageRange(std::size_t offset, std::size_t size) const noexcept
{
    const std::size_t pageSize = GetPageSize();
    return IsReserved() && IsAligned(offset, pageSize) && IsAligned(size, pageSize) && offset <= m_size &&
           size <= m_size - offset;
}

MemoryResult<void> VirtualMemory::Commit(std::size_t offset, std::size_t size) noexcept
{
    if (!IsValidPageRange(offset, size))
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }
    if (size == 0)
    {
        return {};
    }

    if (::VirtualAlloc(m_base + offset, size, MEM_COMMIT, PAGE_READWRITE) == nullptr)
    {
        return std::unexpected(ToMemoryError(::GetLastError(), MemoryError::OutOfMemory));
    }
    return {};
}

void VirtualMemory::Decommit(std::size_t offset, std::size_t size) noexcept
{
    if (!IsValidPageRange(offset, size))
    {
        GMEM_ASSERT(false, "Decommit の範囲が不正です");
        return;
    }
    if (size == 0)
    {
        return;
    }

    // MEM_DECOMMIT はコミットしていないページを含んでいても成功する
    [[maybe_unused]] const BOOL result = ::VirtualFree(m_base + offset, size, MEM_DECOMMIT);
    GMEM_ASSERT(result != FALSE, "VirtualFree(MEM_DECOMMIT) に失敗しました");
}

void VirtualMemory::Release() noexcept
{
    if (m_base == nullptr)
    {
        return;
    }

    // MEM_RELEASE ではサイズに 0 を渡す決まり
    [[maybe_unused]] const BOOL result = ::VirtualFree(m_base, 0, MEM_RELEASE);
    GMEM_ASSERT(result != FALSE, "VirtualFree(MEM_RELEASE) に失敗しました");
    m_base = nullptr;
    m_size = 0;
}

} // namespace gmem
```


### 所有権とムーブ

`VirtualMemory` は、予約したアドレス空間の**持ち主**です。デストラクタで予約を解放します（RAII）。コピーを許すと、2つのオブジェクトが同じ予約を解放しようとして二重解放になるので、コピーは禁止し、ムーブだけを許します。ムーブコンストラクタでは `std::exchange` を使い、ムーブ元のメンバを空の値に置き換えながら、元の値を受け取っています。

### `std::expected` を返すファクトリ関数

予約は `VirtualMemory::Reserve` という静的関数で行い、`MemoryResult<VirtualMemory>`（= `std::expected<VirtualMemory, MemoryError>`）を返します。コンストラクタで予約すると、失敗を伝えるには例外を投げるしかありません。ファクトリ関数にすれば、失敗の理由を戻り値で返せます。

```cpp
auto memory = gmem::VirtualMemory::Reserve(1_GiB);
if (!memory)
{
    // memory.error() で理由が分かる
}
memory->Commit(0, 64_KiB); // 成功していれば -> で中身を使える
```

成功したときは `return VirtualMemory(base, size);` のように値を返すだけで、`std::expected` に暗黙に変換されます。失敗したときは `std::unexpected(エラー)` を返します。

### エラーの変換

`VirtualAlloc` が失敗したときは、`GetLastError()` で理由を取得し、`MemoryError` に変換しています。同じ `ERROR_NOT_ENOUGH_MEMORY` でも、予約の失敗なら「アドレス空間が足りない」（`OutOfAddressSpace`）、コミットの失敗なら「物理メモリとページファイルが足りない」（`OutOfMemory`）という意味になるので、変換先を引数で受け取っています。

`Reserve` では、大きさを予約の単位に切り上げる前に、切り上げで `std::size_t` があふれないかを確かめています。`AlignUp` の計算は、値が最大値に近いとあふれて 0 になってしまうからです。

### 範囲の確認

`Commit` と `Decommit` は、範囲がページ境界にそろっているか、予約の範囲に収まっているかを `IsValidPageRange` で確かめます。範囲の確認では、`offset + size <= m_size` ではなく `size <= m_size - offset` と書いています。前者は `offset + size` があふれると間違った結果になるからです。

[第4章](chapter04.md)のエラー処理の方針に従い、`std::expected` を返す `Commit` は不正な範囲を `InvalidArgument` で知らせます。戻り値のない `Decommit` は、不正な範囲をアサートで知らせます。

### ページサイズの取得

`GetPageSize()` と `GetAllocationGranularity()` は、`GetSystemInfo` の結果を関数内の `static` 変数に保存して返します。関数内の `static` 変数の初期化は、C++11 以降、複数のスレッドから同時に呼ばれても1回だけ行われることが保証されています。

## 5.3 `MemoryArena`：確保済み領域の所有者

次に、予約したアドレス空間を領域に切り分ける `MemoryArena` を作ります。

**`Allocators/include/gmem/MemoryArena.h`**（新規）

```cpp
#pragma once

#include "gmem/MemoryError.h"
#include "gmem/VirtualMemory.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace gmem {

// 領域のメモリをいつコミットするか
enum class CommitPolicy : std::uint8_t
{
    Upfront,  // 領域を作るときに全体をコミットする。実行中にコミットは起きない
    OnDemand, // EnsureCommitted で、使う分だけ後からコミットする
};

// 領域を作るときの指定
struct RegionDesc
{
    std::string_view name;                     // 領域の名前（文字列リテラルなど、アリーナより長く生きる文字列）
    std::size_t size = 0;                      // 領域の大きさ（予算）。ページサイズに切り上げる
    CommitPolicy commitPolicy = CommitPolicy::Upfront;
    bool prefault = false;                     // Upfront のとき、全ページに触れてファーストタッチを済ませる
    std::size_t commitGranularity = 64 * 1024; // OnDemand のとき、一度にコミットする単位（ページサイズの倍数）
};

//------------------------------------------------------------------------------
// ArenaRegion
//   MemoryArena から切り出した、1つのサブシステム用の連続した領域。
//   領域の大きさがそのサブシステムの予算になる。
//   MemoryArena が所有し、利用者はポインタで参照する。スレッドセーフではない。
//------------------------------------------------------------------------------

class ArenaRegion
{
public:
    ArenaRegion() noexcept = default;

    [[nodiscard]] std::string_view Name() const noexcept
    {
        return m_name;
    }

    [[nodiscard]] std::byte* Base() const noexcept
    {
        return m_base;
    }

    // 領域の大きさ（予算）
    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_size;
    }

    // 先頭からコミット済みのバイト数
    [[nodiscard]] std::size_t CommittedSize() const noexcept
    {
        return m_committedSize;
    }

    [[nodiscard]] CommitPolicy GetCommitPolicy() const noexcept
    {
        return m_commitPolicy;
    }

    [[nodiscard]] bool Contains(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_base, m_size);
    }

    // 先頭から bytes バイトがコミット済みであることを保証する。
    // 足りなければ commitGranularity 単位でコミットする。予算を超えると LimitExceeded。
    [[nodiscard]] MemoryResult<void> EnsureCommitted(std::size_t bytes) noexcept
    {
        if (bytes <= m_committedSize) [[likely]]
        {
            return {};
        }
        return Grow(bytes);
    }

    // 先頭から bytes バイト（ページサイズに切り上げ）だけを残し、それより後ろのコミットを解除する。
    void Shrink(std::size_t bytes) noexcept;

private:
    friend class MemoryArena;

    [[nodiscard]] MemoryResult<void> Grow(std::size_t bytes) noexcept;

    VirtualMemory* m_memory = nullptr; // 予約の持ち主（MemoryArena の中にある）
    std::byte* m_base = nullptr;
    std::size_t m_offset = 0;          // 予約の先頭から領域の先頭までのバイト数
    std::size_t m_size = 0;
    std::size_t m_committedSize = 0;
    std::size_t m_commitGranularity = 0;
    std::string_view m_name;
    CommitPolicy m_commitPolicy = CommitPolicy::Upfront;
};

// アリーナを作るときの指定
struct ArenaDesc
{
    std::size_t reserveSize = 0; // 予約するアドレス空間の大きさ
    bool guardPages = true;      // 各領域の後ろに、アクセスするとクラッシュするページを置く
};

//------------------------------------------------------------------------------
// MemoryArena
//   起動時に OS からアドレス空間を一度だけ予約し、それを名前付きの領域に切り分ける。
//   領域へのポインタを渡すため、MemoryArena はコピーもムーブもできない。
//   スレッドセーフではない。起動時にメインスレッドで領域を作ること。
//------------------------------------------------------------------------------

class MemoryArena
{
public:
    static constexpr std::size_t kMaxRegions = 32;

    MemoryArena() noexcept = default;
    ~MemoryArena();

    MemoryArena(const MemoryArena&) = delete;
    MemoryArena& operator=(const MemoryArena&) = delete;

    // アドレス空間を予約する。2回目の呼び出しは InvalidArgument。
    [[nodiscard]] MemoryResult<void> Initialize(const ArenaDesc& desc) noexcept;

    // すべての領域と予約を解放する。以前に返した ArenaRegion* はすべて無効になる。
    void Shutdown() noexcept;

    [[nodiscard]] bool IsInitialized() const noexcept
    {
        return m_memory.IsReserved();
    }

    // 予約したアドレス空間から、新しい領域を切り出す。
    [[nodiscard]] MemoryResult<ArenaRegion*> CreateRegion(const RegionDesc& desc) noexcept;

    // 名前で領域を探す。見つからなければ nullptr。
    [[nodiscard]] ArenaRegion* FindRegion(std::string_view name) noexcept;

    // ptr を含む領域を探す（デバッグ用）。見つからなければ nullptr。
    // FindRegion という同じ名前のオーバーロードにすると、FindRegion("Engine") の文字列リテラルが
    // string_view ではなく const void* に変換されてしまうので、名前を分けている。
    [[nodiscard]] ArenaRegion* FindRegionContaining(const void* ptr) noexcept;

    [[nodiscard]] std::span<const ArenaRegion> Regions() const noexcept
    {
        return {m_regions.data(), m_regionCount};
    }

    // 予約したアドレス空間の大きさ
    [[nodiscard]] std::size_t ReservedSize() const noexcept
    {
        return m_memory.Size();
    }

    // まだ領域に割り当てていないアドレス空間の大きさ
    [[nodiscard]] std::size_t RemainingSize() const noexcept
    {
        return m_memory.Size() - m_nextOffset;
    }

    // すべての領域のコミット済みバイト数の合計
    [[nodiscard]] std::size_t TotalCommittedSize() const noexcept;

    [[nodiscard]] bool Contains(const void* ptr) const noexcept
    {
        return m_memory.Contains(ptr);
    }

private:
    VirtualMemory m_memory;
    std::array<ArenaRegion, kMaxRegions> m_regions{};
    std::size_t m_regionCount = 0;
    std::size_t m_nextOffset = 0; // 次の領域を置く位置（予約の先頭からのバイト数）
    bool m_guardPages = true;
};

} // namespace gmem
```


**`Allocators/src/MemoryArena.cpp`**（新規）

```cpp
#include "gmem/MemoryArena.h"

#include <algorithm>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ArenaRegion
//------------------------------------------------------------------------------

MemoryResult<void> ArenaRegion::Grow(std::size_t bytes) noexcept
{
    if (bytes > m_size)
    {
        return std::unexpected(MemoryError::LimitExceeded); // 予算超過
    }

    // コミットの回数（システムコールの回数）を減らすため、まとめてコミットする
    const std::size_t newCommittedSize = std::min(AlignUp(bytes, m_commitGranularity), m_size);
    const auto result = m_memory->Commit(m_offset + m_committedSize, newCommittedSize - m_committedSize);
    if (!result)
    {
        return result;
    }
    m_committedSize = newCommittedSize;
    return {};
}

void ArenaRegion::Shrink(std::size_t bytes) noexcept
{
    const std::size_t keepSize = std::min(AlignUp(bytes, GetPageSize()), m_size);
    if (keepSize >= m_committedSize)
    {
        return;
    }
    m_memory->Decommit(m_offset + keepSize, m_committedSize - keepSize);
    m_committedSize = keepSize;
}

//------------------------------------------------------------------------------
// MemoryArena
//------------------------------------------------------------------------------

MemoryArena::~MemoryArena()
{
    Shutdown();
}

MemoryResult<void> MemoryArena::Initialize(const ArenaDesc& desc) noexcept
{
    if (IsInitialized())
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }

    auto memory = VirtualMemory::Reserve(desc.reserveSize);
    if (!memory)
    {
        return std::unexpected(memory.error());
    }

    m_memory = std::move(*memory);
    m_regionCount = 0;
    m_nextOffset = 0;
    m_guardPages = desc.guardPages;
    return {};
}

void MemoryArena::Shutdown() noexcept
{
    m_memory.Release();
    m_regions = {};
    m_regionCount = 0;
    m_nextOffset = 0;
}

MemoryResult<ArenaRegion*> MemoryArena::CreateRegion(const RegionDesc& desc) noexcept
{
    const std::size_t pageSize = GetPageSize();

    if (!IsInitialized() || desc.size == 0 || desc.name.empty() || FindRegion(desc.name) != nullptr)
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }
    if (desc.commitPolicy == CommitPolicy::OnDemand &&
        (desc.commitGranularity == 0 || !IsAligned(desc.commitGranularity, pageSize)))
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }
    if (m_regionCount == kMaxRegions)
    {
        return std::unexpected(MemoryError::LimitExceeded);
    }

    // 領域の大きさと、後ろに置くガードページを合わせて、残りのアドレス空間に収まるか確かめる
    const std::size_t guardSize = m_guardPages ? pageSize : 0;
    if (desc.size > RemainingSize() || AlignUp(desc.size, pageSize) + guardSize > RemainingSize())
    {
        return std::unexpected(MemoryError::OutOfAddressSpace);
    }
    const std::size_t regionSize = AlignUp(desc.size, pageSize);

    ArenaRegion region;
    region.m_memory = &m_memory;
    region.m_base = m_memory.Base() + m_nextOffset;
    region.m_offset = m_nextOffset;
    region.m_size = regionSize;
    region.m_name = desc.name;
    region.m_commitPolicy = desc.commitPolicy;
    region.m_commitGranularity = desc.commitPolicy == CommitPolicy::OnDemand ? desc.commitGranularity : regionSize;

    if (desc.commitPolicy == CommitPolicy::Upfront)
    {
        const auto committed = m_memory.Commit(region.m_offset, regionSize);
        if (!committed)
        {
            return std::unexpected(committed.error());
        }
        region.m_committedSize = regionSize;

        if (desc.prefault)
        {
            // 各ページに1回ずつ書き込み、ページフォールトを起動時に済ませておく。
            // volatile にして、書き込みが最適化で消されないようにする。
            volatile std::byte* bytes = region.m_base;
            for (std::size_t offset = 0; offset < regionSize; offset += pageSize)
            {
                bytes[offset] = std::byte{0};
            }
        }
    }

    // ガードページはコミットせずに予約のまま残す。アクセスするとアクセス違反になる。
    m_nextOffset += regionSize + guardSize;

    m_regions[m_regionCount] = region;
    return &m_regions[m_regionCount++];
}

ArenaRegion* MemoryArena::FindRegion(std::string_view name) noexcept
{
    for (std::size_t i = 0; i < m_regionCount; ++i)
    {
        if (m_regions[i].Name() == name)
        {
            return &m_regions[i];
        }
    }
    return nullptr;
}

ArenaRegion* MemoryArena::FindRegionContaining(const void* ptr) noexcept
{
    for (std::size_t i = 0; i < m_regionCount; ++i)
    {
        if (m_regions[i].Contains(ptr))
        {
            return &m_regions[i];
        }
    }
    return nullptr;
}

std::size_t MemoryArena::TotalCommittedSize() const noexcept
{
    std::size_t total = 0;
    for (const ArenaRegion& region : Regions())
    {
        total += region.CommittedSize();
    }
    return total;
}

} // namespace gmem
```


### 指定は構造体で渡す

`Initialize` と `CreateRegion` の引数は、`ArenaDesc` と `RegionDesc` という構造体にまとめました。C++20 の**指示付き初期化**（designated initializers）を使うと、呼び出し側でメンバの名前を書けるので、引数の意味が一目で分かります。

```cpp
arena.CreateRegion({.name = "Level", .size = 1_GiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
```

省略したメンバは、構造体に書いた既定値になります。引数が増えても、呼び出し側のコードを壊さずに済むのも利点です。指示付き初期化では、メンバを宣言の順番どおりに書く必要がある点に注意してください。

### コピーもムーブもできない

`MemoryArena` は、領域の情報を `std::array<ArenaRegion, kMaxRegions>` に持ち、利用者には `ArenaRegion*` を返します。もし `MemoryArena` をムーブできると、配列ごと別の場所に移動して、渡したポインタがすべて無効になってしまいます。そこで `MemoryArena` はコピーもムーブも禁止し、`Initialize` と `Shutdown` で初期化と後片付けをする**2段階の初期化**にしました。ゲームエンジンでは、サブシステムの初期化と終了の順番を明示的に制御したいことが多いので、この形はよく使われます。

`ArenaRegion` の配列を `std::vector` ではなく固定長の `std::array` にしたのは、**アリーナ自身がヒープを使わないため**です。メモリを管理する仕組みが `new` に頼っていては、本書の原則が崩れます。領域の数は多くても数十個なので、上限を決めても困りません。

### `ArenaRegion` は情報の窓口

`ArenaRegion` は、領域の先頭アドレス、大きさ、コミット済みの量を持つ小さなクラスです。コミットの操作は、`MemoryArena` の中の `VirtualMemory` を通して行います。`ArenaRegion` の内部を設定するのは `MemoryArena` だけなので、`friend class MemoryArena;` で `MemoryArena` にだけ private メンバへのアクセスを許しています。

名前は `std::string_view` で持つので、文字列はコピーしません。`IAllocator` と同じく、文字列リテラルのようにアリーナより長く生きる文字列を渡す決まりです。

### オーバーロードの落とし穴（ふたたび）

`FindRegion` には、名前で探す版と、アドレスで探す版の2つを作りました。最初は両方とも `FindRegion` という名前にしていたのですが、テストで `m_arena.FindRegion("Engine")` と書くと、**アドレスで探す版**が呼ばれてしまいました。

文字列リテラル `"Engine"` の型は `const char[7]` です。これを `const void*` に変換するのは「標準変換」、`std::string_view` に変換するのは「ユーザー定義変換」です。C++ のオーバーロード解決では標準変換のほうが優先されるので、`FindRegion(const void*)` が選ばれたのです。コンパイルエラーにもならず、静かに間違った関数が呼ばれるという、たちの悪いバグです。[第4章](chapter04.md)の `AlignUp(0, 16)` と同じく、ポインタを受け取るオーバーロードには注意が必要です。ここでは、アドレスで探す版を `FindRegionContaining` という別の名前にして解決しました。

## 5.4 サブシステムごとの領域分割と予算管理

`CreateRegion` は、予約したアドレス空間の先頭から順に領域を切り出していきます。`m_nextOffset` が「次の領域を置く位置」です。

```text
予約の先頭
│
├─ Engine  [m_offset = 0,             大きさ 256MB] ─┐
├─ ガードページ（4KB、予約のまま）                    │ m_nextOffset は
├─ Level   [m_offset = 256MB + 4KB,   大きさ 1GB  ]  │ ここまで進む
├─ ガードページ                                     ─┘
└─ 未使用（RemainingSize）
```

領域の大きさはページサイズに切り上げます。コミットやガードページはページ単位でしか扱えないからです。

`CreateRegion` が失敗する条件と、返すエラーは次のとおりです。

| 条件 | エラー |
|---|---|
| アリーナが初期化されていない、大きさが 0、名前が空、名前が重複、コミットの単位がページの倍数でない | `InvalidArgument` |
| 領域の数が `kMaxRegions` に達した | `LimitExceeded` |
| 残りのアドレス空間に収まらない | `OutOfAddressSpace` |
| コミットに失敗した（`Upfront` のとき） | `OutOfMemory` など |

失敗したときは、`m_nextOffset` も `m_regionCount` も変えません。失敗しても、アリーナの状態は呼び出す前のままです。

予算を超えたことを表すために、[第4章](chapter04.md)の `MemoryError::LimitExceeded` の説明を「個数や予算などの上限」に広げました。

**`Allocators/include/gmem/MemoryError.h`**（変更）

```diff
@@ -9,13 +9,13 @@ namespace gmem {
 // 初期化や OS の呼び出しなど、失敗の理由を呼び出し側に伝えたい処理のエラー
 enum class MemoryError : std::uint8_t
 {
     InvalidArgument,   // 引数が不正（大きさが 0、アライメントが 2 のべき乗でない など）
     OutOfMemory,       // メモリ（コミットできる量）が足りない
     OutOfAddressSpace, // 予約したアドレス空間が足りない
-    LimitExceeded,     // 個数などの上限を超えた
+    LimitExceeded,     // 個数や予算などの上限を超えた
     SystemCallFailed,  // OS の呼び出しが、上記以外の理由で失敗した
 };
 
 [[nodiscard]] constexpr std::string_view ToString(MemoryError error) noexcept
 {
     switch (error)
```


`TotalCommittedSize()` で、すべての領域が実際にコミットしているメモリの合計が分かります。予約の大きさではなくコミットの大きさが、ゲームが実際に使っているメモリ量です。メモリの統計は[第27章](chapter27.md)で本格的に扱います。

## 5.5 必要時コミット（予約は大きく、コミットは小さく）

領域のコミットの方針は、`CommitPolicy` で選びます。

| 方針 | コミットするとき | 長所 | 短所 |
|---|---|---|---|
| `Upfront` | 領域を作るとき（起動時） | 実行中にシステムコールが起きない | 使わない分もメモリを消費する |
| `OnDemand` | `EnsureCommitted` を呼んだとき | 使った分しかメモリを消費しない | 実行中にシステムコールとページフォールトが起きる |

ゲームの実行中に確保が起きる領域（フレームデータ、ゲームオブジェクトなど）は `Upfront` にします。ロード中にだけ伸びる領域（レベルデータなど）や、最大量の見積もりが難しい領域（エディタやツール用）は `OnDemand` が向いています。

### `EnsureCommitted` と `Shrink`

`OnDemand` の領域を使うアロケータは、メモリを使う前に `EnsureCommitted(bytes)` を呼び、「先頭から `bytes` バイトがコミット済み」であることを保証してもらいます。

`EnsureCommitted` は、アロケータの確保のたびに呼ばれる可能性があります。そこで、すでにコミット済みの場合（ほとんどの呼び出し）は、比較1回で返るようにヘッダの中でインライン関数として書き、コミットが必要な場合だけ `.cpp` の `Grow` を呼ぶようにしました。`[[likely]]` は、速い経路を通ることが多いとコンパイラに伝える属性です。こうした「速い経路はインライン、遅い経路は別の関数」という分け方は、アロケータの実装で繰り返し使う定番の手法です。

`Grow` は、コミットの量を `commitGranularity`（既定は 64KB）の単位に切り上げます。1ページずつコミットすると、システムコールの回数が増えるからです。ただし、領域の大きさを超えてはコミットしません。

`Shrink(bytes)` は、先頭から `bytes` バイトを残して、それより後ろのコミットを解除します。レベルをアンロードしたときに、レベル用の領域の物理メモリを OS に返すといった使い方をします。

### prefault：ファーストタッチを起動時に済ませる

[第3章](chapter03.md)の学習ベンチマークで、コミットしたばかりのページに初めて触れると、1ページあたり数百ナノ秒かかることを確かめました。`Upfront` でコミットしただけでは、まだ物理ページは割り当てられておらず、ゲームの実行中に初めてアクセスしたときにこのコストが発生します。

`prefault = true` を指定すると、領域を作るときに全ページに1バイトずつ書き込み、ページフォールトを起動時に済ませておきます。書き込みには `volatile` なポインタを使っています。コンパイラは「書き込んだ値を誰も読まない」と判断すると、書き込みそのものを最適化で消してしまうことがあるためです。

## 5.6 ガードページによるオーバーラン検出

`ArenaDesc::guardPages` が `true`（既定値）のとき、各領域の後ろに1ページ分の隙間を空けます。この隙間は**予約したまま、コミットしません**。[第3章](chapter03.md)で説明したように、予約だけのページにアクセスするとアクセス違反になるので、これがそのままガードページとして働きます。`VirtualProtect` で保護属性を変える必要すらありません。

領域の末尾を越えて書き込むバグがあると、隣の領域のデータを静かに壊すのではなく、その場でクラッシュします。クラッシュしたときのコールスタックが、バグのある場所を直接指すので、原因の調査が非常に楽になります。メモリ破壊のバグは「壊した場所」と「壊れたことに気づく場所」が離れているのが厄介なので、壊した瞬間に止まる仕組みには大きな価値があります。

コストは、領域1つにつき4KBのアドレス空間だけです。物理メモリは使いません。

## 5.7 単体テストとベンチマーク

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -35,16 +35,20 @@
   </ImportGroup>
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
+    <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\Version.h" />
+    <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
+    <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\Version.cpp" />
+    <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -41,13 +41,15 @@
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="main.cpp" />
+    <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
+    <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
     </ProjectReference>
   </ItemGroup>
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -40,12 +40,13 @@
       <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
+    <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="BaselineBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
     </ProjectReference>
```


### `VirtualMemory` のテスト

**`Tests/VirtualMemoryTests.cpp`**（新規）

```cpp
#include "gmem/SizeLiterals.h"
#include "gmem/VirtualMemory.h"

#include <gtest/gtest.h>

#include <Windows.h>

#include <limits>
#include <utility>

using namespace gmem::literals;

namespace {

DWORD QueryState(const void* ptr)
{
    MEMORY_BASIC_INFORMATION info{};
    ::VirtualQuery(ptr, &info, sizeof(info));
    return info.State;
}

} // namespace

TEST(VirtualMemoryTest, PageSizeAndGranularity)
{
    EXPECT_EQ(gmem::GetPageSize(), 4_KiB);
    EXPECT_EQ(gmem::GetAllocationGranularity(), 64_KiB);
}

TEST(VirtualMemoryTest, DefaultConstructedIsEmpty)
{
    gmem::VirtualMemory memory;
    EXPECT_FALSE(memory.IsReserved());
    EXPECT_EQ(memory.Base(), nullptr);
    EXPECT_EQ(memory.Size(), 0u);
}

TEST(VirtualMemoryTest, ReserveRoundsUpToGranularity)
{
    auto memory = gmem::VirtualMemory::Reserve(100_KiB);
    ASSERT_TRUE(memory.has_value());

    EXPECT_TRUE(memory->IsReserved());
    EXPECT_EQ(memory->Size(), 128_KiB);
    EXPECT_TRUE(gmem::IsAligned(memory->Base(), 64_KiB));
    EXPECT_EQ(QueryState(memory->Base()), static_cast<DWORD>(MEM_RESERVE));
}

TEST(VirtualMemoryTest, ReserveLargeAddressSpaceIsCheap)
{
    // 予約は物理メモリを使わないので、搭載メモリより大きくても成功する
    auto memory = gmem::VirtualMemory::Reserve(256_GiB);
    ASSERT_TRUE(memory.has_value());
    EXPECT_EQ(memory->Size(), 256_GiB);
}

TEST(VirtualMemoryTest, ReserveRejectsInvalidSize)
{
    auto zero = gmem::VirtualMemory::Reserve(0);
    ASSERT_FALSE(zero.has_value());
    EXPECT_EQ(zero.error(), gmem::MemoryError::InvalidArgument);

    auto huge = gmem::VirtualMemory::Reserve(std::numeric_limits<std::size_t>::max());
    ASSERT_FALSE(huge.has_value());
    EXPECT_EQ(huge.error(), gmem::MemoryError::OutOfAddressSpace);
}

TEST(VirtualMemoryTest, CommitAndDecommit)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());
    std::byte* base = memory->Base();

    ASSERT_TRUE(memory->Commit(64_KiB, 8_KiB).has_value());
    EXPECT_EQ(QueryState(base + 64_KiB), static_cast<DWORD>(MEM_COMMIT));
    EXPECT_EQ(QueryState(base + 68_KiB), static_cast<DWORD>(MEM_COMMIT));
    EXPECT_EQ(QueryState(base + 72_KiB), static_cast<DWORD>(MEM_RESERVE));

    // コミットしたメモリは読み書きできる
    base[64_KiB] = std::byte{0xAB};
    EXPECT_EQ(base[64_KiB], std::byte{0xAB});

    memory->Decommit(64_KiB, 8_KiB);
    EXPECT_EQ(QueryState(base + 64_KiB), static_cast<DWORD>(MEM_RESERVE));
}

TEST(VirtualMemoryTest, CommitTwiceIsAllowed)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());

    ASSERT_TRUE(memory->Commit(0, 16_KiB).has_value());
    EXPECT_TRUE(memory->Commit(0, 32_KiB).has_value()); // 一部がコミット済みでもよい
}

TEST(VirtualMemoryTest, CommitRejectsInvalidRange)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());

    EXPECT_EQ(memory->Commit(100, 4_KiB).error(), gmem::MemoryError::InvalidArgument);   // ページ境界でない
    EXPECT_EQ(memory->Commit(0, 100).error(), gmem::MemoryError::InvalidArgument);       // ページの倍数でない
    EXPECT_EQ(memory->Commit(0, 2_MiB).error(), gmem::MemoryError::InvalidArgument);     // 範囲外
    EXPECT_EQ(memory->Commit(1_MiB, 4_KiB).error(), gmem::MemoryError::InvalidArgument); // 範囲外

    gmem::VirtualMemory empty;
    EXPECT_EQ(empty.Commit(0, 4_KiB).error(), gmem::MemoryError::InvalidArgument);
}

TEST(VirtualMemoryTest, MoveTransfersOwnership)
{
    auto reserved = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(reserved.has_value());
    std::byte* base = reserved->Base();

    gmem::VirtualMemory moved = std::move(*reserved);
    EXPECT_FALSE(reserved->IsReserved()); // ムーブ元は空になる
    EXPECT_EQ(moved.Base(), base);
    EXPECT_EQ(moved.Size(), 1_MiB);

    gmem::VirtualMemory assigned;
    assigned = std::move(moved);
    EXPECT_FALSE(moved.IsReserved());
    EXPECT_EQ(assigned.Base(), base);
}

TEST(VirtualMemoryTest, ReleaseFreesAddressSpace)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());
    std::byte* base = memory->Base();

    memory->Release();
    EXPECT_FALSE(memory->IsReserved());
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_FREE));
}

TEST(VirtualMemoryTest, DestructorReleases)
{
    std::byte* base = nullptr;
    {
        auto memory = gmem::VirtualMemory::Reserve(1_MiB);
        ASSERT_TRUE(memory.has_value());
        base = memory->Base();
    }
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_FREE));
}
```


`VirtualQuery` でページの状態を調べ、予約・コミット・デコミット・解放がそれぞれ期待どおりにページの状態を変えることを確かめています。`ReserveLargeAddressSpaceIsCheap` では、256GB という、ほとんどの PC の搭載メモリより大きなアドレス空間が予約できることを確かめています。予約は物理メモリを使わないからです。

### `MemoryArena` のテスト

**`Tests/MemoryArenaTests.cpp`**（新規）

```cpp
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>
#include <format>
#include <string>
#include <vector>

using namespace gmem::literals;

namespace {

DWORD QueryState(const void* ptr)
{
    MEMORY_BASIC_INFORMATION info{};
    ::VirtualQuery(ptr, &info, sizeof(info));
    return info.State;
}

class MemoryArenaTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 64_MiB}).has_value());
    }

    gmem::MemoryArena m_arena;
};

} // namespace

TEST(MemoryArenaInitTest, InitializeAndShutdown)
{
    gmem::MemoryArena arena;
    EXPECT_FALSE(arena.IsInitialized());

    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    EXPECT_TRUE(arena.IsInitialized());
    EXPECT_EQ(arena.ReservedSize(), 1_MiB);
    EXPECT_EQ(arena.RemainingSize(), 1_MiB);

    // 2回目の Initialize はエラー
    EXPECT_EQ(arena.Initialize({.reserveSize = 1_MiB}).error(), gmem::MemoryError::InvalidArgument);

    arena.Shutdown();
    EXPECT_FALSE(arena.IsInitialized());
    EXPECT_TRUE(arena.Regions().empty());
}

TEST(MemoryArenaInitTest, CreateRegionBeforeInitializeFails)
{
    gmem::MemoryArena arena;
    auto region = arena.CreateRegion({.name = "Engine", .size = 4_KiB});
    ASSERT_FALSE(region.has_value());
    EXPECT_EQ(region.error(), gmem::MemoryError::InvalidArgument);
}

TEST_F(MemoryArenaTest, UpfrontRegionIsCommittedAndWritable)
{
    auto region = m_arena.CreateRegion({.name = "Engine", .size = 1_MiB});
    ASSERT_TRUE(region.has_value());
    gmem::ArenaRegion& engine = **region;

    EXPECT_EQ(engine.Name(), "Engine");
    EXPECT_EQ(engine.Size(), 1_MiB);
    EXPECT_EQ(engine.CommittedSize(), 1_MiB);
    EXPECT_TRUE(gmem::IsAligned(engine.Base(), gmem::GetPageSize()));

    // 領域全体に書き込める
    std::fill_n(engine.Base(), engine.Size(), std::byte{0x5A});
    EXPECT_EQ(engine.Base()[engine.Size() - 1], std::byte{0x5A});
}

TEST_F(MemoryArenaTest, SizeIsRoundedUpToPageSize)
{
    auto region = m_arena.CreateRegion({.name = "Small", .size = 100});
    ASSERT_TRUE(region.has_value());
    EXPECT_EQ((*region)->Size(), 4_KiB);
}

TEST_F(MemoryArenaTest, PrefaultedRegionIsCommitted)
{
    auto region = m_arena.CreateRegion({.name = "Frame", .size = 256_KiB, .prefault = true});
    ASSERT_TRUE(region.has_value());
    EXPECT_EQ((*region)->CommittedSize(), 256_KiB);
    EXPECT_EQ((*region)->Base()[0], std::byte{0});
}

TEST_F(MemoryArenaTest, RegionsAreSeparatedByGuardPages)
{
    auto first = m_arena.CreateRegion({.name = "First", .size = 64_KiB});
    auto second = m_arena.CreateRegion({.name = "Second", .size = 64_KiB});
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());

    std::byte* firstEnd = (*first)->Base() + (*first)->Size();
    EXPECT_EQ(QueryState(firstEnd), static_cast<DWORD>(MEM_RESERVE)); // ガードページは予約のまま
    EXPECT_EQ((*second)->Base(), firstEnd + gmem::GetPageSize());
}

TEST_F(MemoryArenaTest, GuardPageCatchesOverrun)
{
    auto region = m_arena.CreateRegion({.name = "Victim", .size = 4_KiB});
    ASSERT_TRUE(region.has_value());
    volatile std::byte* end = (*region)->Base() + (*region)->Size();

    // 領域の直後に書き込むと、その場でアクセス違反になる
    EXPECT_DEATH(*end = std::byte{1}, "");
}

TEST(MemoryArenaNoGuardTest, RegionsAreContiguousWithoutGuardPages)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB, .guardPages = false}).has_value());

    auto first = arena.CreateRegion({.name = "First", .size = 64_KiB});
    auto second = arena.CreateRegion({.name = "Second", .size = 64_KiB});
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ((*second)->Base(), (*first)->Base() + 64_KiB);
}

TEST_F(MemoryArenaTest, OnDemandRegionCommitsInChunks)
{
    auto region = m_arena.CreateRegion({
        .name = "Level",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    ASSERT_TRUE(region.has_value());
    gmem::ArenaRegion& level = **region;

    EXPECT_EQ(level.CommittedSize(), 0u);
    EXPECT_EQ(QueryState(level.Base()), static_cast<DWORD>(MEM_RESERVE));

    // 1 バイト求めても、64KB 単位でコミットされる
    ASSERT_TRUE(level.EnsureCommitted(1).has_value());
    EXPECT_EQ(level.CommittedSize(), 64_KiB);
    EXPECT_EQ(QueryState(level.Base()), static_cast<DWORD>(MEM_COMMIT));

    ASSERT_TRUE(level.EnsureCommitted(100_KiB).has_value());
    EXPECT_EQ(level.CommittedSize(), 128_KiB);

    // コミット済みの範囲なら何もしない
    ASSERT_TRUE(level.EnsureCommitted(10_KiB).has_value());
    EXPECT_EQ(level.CommittedSize(), 128_KiB);
}

TEST_F(MemoryArenaTest, OnDemandCommitIsClampedToRegionSize)
{
    auto region = m_arena.CreateRegion({
        .name = "Odd",
        .size = 100_KiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    ASSERT_TRUE(region.has_value());

    ASSERT_TRUE((*region)->EnsureCommitted(90_KiB).has_value());
    EXPECT_EQ((*region)->CommittedSize(), 100_KiB); // 128KB ではなく領域の大きさで止まる
}

TEST_F(MemoryArenaTest, EnsureCommittedBeyondBudgetFails)
{
    auto region = m_arena.CreateRegion({
        .name = "Budget",
        .size = 64_KiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
    });
    ASSERT_TRUE(region.has_value());

    auto result = (*region)->EnsureCommitted(64_KiB + 1);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), gmem::MemoryError::LimitExceeded);
}

TEST_F(MemoryArenaTest, ShrinkDecommitsTail)
{
    auto region = m_arena.CreateRegion({
        .name = "Shrink",
        .size = 256_KiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
    });
    ASSERT_TRUE(region.has_value());
    gmem::ArenaRegion& shrink = **region;

    ASSERT_TRUE(shrink.EnsureCommitted(256_KiB).has_value());
    shrink.Shrink(5_KiB); // ページ単位に切り上げて 8KB を残す

    EXPECT_EQ(shrink.CommittedSize(), 8_KiB);
    EXPECT_EQ(QueryState(shrink.Base() + 4_KiB), static_cast<DWORD>(MEM_COMMIT));
    EXPECT_EQ(QueryState(shrink.Base() + 8_KiB), static_cast<DWORD>(MEM_RESERVE));

    shrink.Shrink(0);
    EXPECT_EQ(shrink.CommittedSize(), 0u);
}

TEST_F(MemoryArenaTest, RejectsInvalidRegionDesc)
{
    EXPECT_EQ(m_arena.CreateRegion({.name = "Zero", .size = 0}).error(), gmem::MemoryError::InvalidArgument);
    EXPECT_EQ(m_arena.CreateRegion({.name = "", .size = 4_KiB}).error(), gmem::MemoryError::InvalidArgument);
    EXPECT_EQ(m_arena
                  .CreateRegion({
                      .name = "BadGranularity",
                      .size = 64_KiB,
                      .commitPolicy = gmem::CommitPolicy::OnDemand,
                      .commitGranularity = 1000,
                  })
                  .error(),
              gmem::MemoryError::InvalidArgument);

    ASSERT_TRUE(m_arena.CreateRegion({.name = "Dup", .size = 4_KiB}).has_value());
    EXPECT_EQ(m_arena.CreateRegion({.name = "Dup", .size = 4_KiB}).error(), gmem::MemoryError::InvalidArgument);
}

TEST_F(MemoryArenaTest, FailsWhenAddressSpaceRunsOut)
{
    ASSERT_TRUE(m_arena.CreateRegion({.name = "Big", .size = 60_MiB}).has_value());

    auto tooBig = m_arena.CreateRegion({.name = "TooBig", .size = 8_MiB});
    ASSERT_FALSE(tooBig.has_value());
    EXPECT_EQ(tooBig.error(), gmem::MemoryError::OutOfAddressSpace);

    // 失敗しても、残りに収まる領域は作れる
    EXPECT_TRUE(m_arena.CreateRegion({.name = "Fits", .size = 1_MiB}).has_value());
}

TEST_F(MemoryArenaTest, FailsWhenTooManyRegions)
{
    std::vector<std::string> names; // 名前は string_view で持たれるので、アリーナより長く生かす
    names.reserve(gmem::MemoryArena::kMaxRegions + 1);
    for (std::size_t i = 0; i < gmem::MemoryArena::kMaxRegions; ++i)
    {
        names.push_back(std::format("Region{}", i));
        ASSERT_TRUE(m_arena.CreateRegion({.name = names.back(), .size = 4_KiB}).has_value());
    }

    auto overflow = m_arena.CreateRegion({.name = "Overflow", .size = 4_KiB});
    ASSERT_FALSE(overflow.has_value());
    EXPECT_EQ(overflow.error(), gmem::MemoryError::LimitExceeded);
    m_arena.Shutdown(); // names より先に領域を捨てる
}

TEST_F(MemoryArenaTest, FindRegionByNameAndPointer)
{
    auto engine = m_arena.CreateRegion({.name = "Engine", .size = 64_KiB});
    auto level = m_arena.CreateRegion({.name = "Level", .size = 64_KiB});
    ASSERT_TRUE(engine.has_value());
    ASSERT_TRUE(level.has_value());

    EXPECT_EQ(m_arena.FindRegion("Engine"), *engine);
    EXPECT_EQ(m_arena.FindRegion("Level"), *level);
    EXPECT_EQ(m_arena.FindRegion("Missing"), nullptr);

    EXPECT_EQ(m_arena.FindRegionContaining((*level)->Base() + 100), *level);
    int local = 0;
    EXPECT_EQ(m_arena.FindRegionContaining(&local), nullptr);
}

TEST_F(MemoryArenaTest, TotalCommittedSize)
{
    ASSERT_TRUE(m_arena.CreateRegion({.name = "A", .size = 64_KiB}).has_value());
    auto b = m_arena.CreateRegion({.name = "B", .size = 1_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    ASSERT_TRUE(b.has_value());
    ASSERT_TRUE((*b)->EnsureCommitted(1).has_value());

    EXPECT_EQ(m_arena.TotalCommittedSize(), 64_KiB + 64_KiB);
    EXPECT_EQ(m_arena.Regions().size(), 2u);
}
```


主なテストは次のとおりです。

- `UpfrontRegionIsCommittedAndWritable`：`Upfront` の領域はすぐに全体を読み書きできる
- `RegionsAreSeparatedByGuardPages`：領域の直後のページが予約のままで、次の領域がその後ろから始まる
- `GuardPageCatchesOverrun`：領域の直後に書き込むと、プロセスが異常終了する
- `OnDemandRegionCommitsInChunks`：`EnsureCommitted(1)` で 64KB がコミットされ、必要に応じて増えていく
- `EnsureCommittedBeyondBudgetFails`：予算を1バイトでも超えると `LimitExceeded` になる
- `FailsWhenAddressSpaceRunsOut`：残りのアドレス空間に収まらない領域は作れないが、失敗した後も収まる領域は作れる

`GuardPageCatchesOverrun` では、GoogleTest の **Death Test**（`EXPECT_DEATH`）を使っています。Death Test は、文を別のプロセスで実行し、そのプロセスが異常終了することを確かめる仕組みです。アクセス違反でテストのプロセスそのものが落ちてしまうのを避けられます。Death Test の詳しい使い方は[第6章](chapter06.md)で説明します。

`FailsWhenTooManyRegions` では、領域の名前を `std::vector<std::string>` に保存しています。`ArenaRegion` は名前を `std::string_view` で持つので、`std::format` が返す一時的な文字列をそのまま渡すと、名前が指す文字列がすぐに破棄されてしまうからです。

### ベンチマーク

**`Benchmarks/MemoryArenaBenchmarks.cpp`**（新規）

```cpp
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/VirtualMemory.h"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>

using namespace gmem::literals;

//------------------------------------------------------------------------------
// VirtualMemory：システムコールのコスト
//------------------------------------------------------------------------------

// 予約と解放。大きさによらずほぼ一定であることを確かめる
static void BM_VirtualMemory_ReserveRelease(benchmark::State& state)
{
    const auto size = static_cast<std::size_t>(state.range(0)) * 1_MiB;
    for (auto _ : state)
    {
        auto memory = gmem::VirtualMemory::Reserve(size);
        benchmark::DoNotOptimize(memory->Base());
    }
}
BENCHMARK(BM_VirtualMemory_ReserveRelease)->Arg(1)->Arg(1024)->Arg(64 * 1024)->Unit(benchmark::kMicrosecond);

// 64KB のコミットとデコミット
static void BM_VirtualMemory_CommitDecommit(benchmark::State& state)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    for (auto _ : state)
    {
        auto result = memory->Commit(0, 64_KiB);
        benchmark::DoNotOptimize(result);
        memory->Decommit(0, 64_KiB);
    }
}
BENCHMARK(BM_VirtualMemory_CommitDecommit)->Unit(benchmark::kMicrosecond);

//------------------------------------------------------------------------------
// ArenaRegion：コミットの方針による違い
//------------------------------------------------------------------------------

namespace {

constexpr std::size_t kRegionSize = 16_MiB;
constexpr std::size_t kPageSize = 4_KiB;

// 領域の全ページに 1 バイトずつ書き込む
void TouchAllPages(std::byte* base, std::size_t size)
{
    for (std::size_t offset = 0; offset < size; offset += kPageSize)
    {
        base[offset] = std::byte{1};
    }
    benchmark::ClobberMemory();
}

} // namespace

// EnsureCommitted の速い経路（コミット済みの範囲）
static void BM_ArenaRegion_EnsureCommitted_FastPath(benchmark::State& state)
{
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Region", .size = kRegionSize});

    std::size_t bytes = 0;
    for (auto _ : state)
    {
        auto result = region->EnsureCommitted(bytes);
        benchmark::DoNotOptimize(result);
        bytes = (bytes + 64) & (kRegionSize - 1);
    }
}
BENCHMARK(BM_ArenaRegion_EnsureCommitted_FastPath);

// OnDemand：使いながらコミットする（コミットとファーストタッチが実行中に起きる）
static void BM_ArenaRegion_GrowOnDemand(benchmark::State& state)
{
    const auto granularity = static_cast<std::size_t>(state.range(0)) * 1_KiB;

    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({
        .name = "Region",
        .size = kRegionSize,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = granularity,
    });

    for (auto _ : state)
    {
        for (std::size_t offset = 0; offset < kRegionSize; offset += kPageSize)
        {
            (void)region->EnsureCommitted(offset + kPageSize);
            region->Base()[offset] = std::byte{1};
        }
        benchmark::ClobberMemory();

        state.PauseTiming();
        region->Shrink(0); // 次の繰り返しのために、すべてデコミットする
        state.ResumeTiming();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kRegionSize / kPageSize));
}
BENCHMARK(BM_ArenaRegion_GrowOnDemand)->Arg(4)->Arg(64)->Arg(1024)->Unit(benchmark::kMillisecond);

// Upfront + prefault：起動時にすべて済ませた領域に書き込む
static void BM_ArenaRegion_Prefaulted(benchmark::State& state)
{
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Region", .size = kRegionSize, .prefault = true});

    for (auto _ : state)
    {
        TouchAllPages(region->Base(), kRegionSize);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kRegionSize / kPageSize));
}
BENCHMARK(BM_ArenaRegion_Prefaulted)->Unit(benchmark::kMillisecond);

// 起動時のコスト：prefault ありとなしで領域を作る
static void BM_MemoryArena_CreateRegion(benchmark::State& state)
{
    const bool prefault = state.range(0) != 0;
    for (auto _ : state)
    {
        gmem::MemoryArena arena;
        (void)arena.Initialize({.reserveSize = 64_MiB});
        auto region = arena.CreateRegion({.name = "Region", .size = kRegionSize, .prefault = prefault});
        benchmark::DoNotOptimize(region);
    }
}
BENCHMARK(BM_MemoryArena_CreateRegion)->ArgName("prefault")->Arg(0)->Arg(1)->Unit(benchmark::kMillisecond);
```


Release 構成での実行結果です。

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="VirtualMemory|Arena"
```

```text
Benchmark                                        Time             CPU   Iterations
BM_VirtualMemory_ReserveRelease/1             2.27 us         2.15 us       320000
BM_VirtualMemory_ReserveRelease/1024          1.83 us         1.80 us       373333
BM_VirtualMemory_ReserveRelease/65536         12.7 us         12.0 us        56000
BM_VirtualMemory_CommitDecommit               4.10 us         3.99 us       172308
BM_ArenaRegion_EnsureCommitted_FastPath       1.05 ns         1.05 ns    640000000
BM_ArenaRegion_GrowOnDemand/4                 4.81 ms         4.24 ms          162 items_per_second=965.167k/s
BM_ArenaRegion_GrowOnDemand/64                1.63 ms         1.54 ms          407 items_per_second=2.66732M/s
BM_ArenaRegion_GrowOnDemand/1024              1.54 ms         1.68 ms          640 items_per_second=2.43148M/s
BM_ArenaRegion_Prefaulted                    0.012 ms        0.011 ms        56000 items_per_second=358.05M/s
BM_MemoryArena_CreateRegion/prefault:0       0.056 ms        0.056 ms        10000
BM_MemoryArena_CreateRegion/prefault:1        2.03 ms         1.99 ms          345
```

結果から次のことが分かります。

**予約は安い。** 1MB でも 1GB でも、予約と解放は約 2 マイクロ秒です。64GB でも約 12 マイクロ秒で済みます。アドレス空間を大きく予約することをためらう必要はありません。

**システムコールは高い。** 64KB のコミットとデコミットの組は約 4 マイクロ秒かかります。メモリへのアクセス（数ナノ秒）の千倍のオーダーです。ゲームの実行中に頻繁に呼ぶものではありません。

**`EnsureCommitted` の速い経路はほぼ無料。** コミット済みの範囲なら約 1ns です。アロケータの確保のたびに呼んでも問題ありません。

**コミットの単位は大きいほうがよい。** 16MB を 4KB ずつ使いながらコミットすると、1ページあたり約 1.0 マイクロ秒かかりました。コミットの単位を 64KB にすると約 0.38 マイクロ秒に下がります。これより大きくしても、残りはページフォールトのコストなので、あまり変わりません。

**prefault の効果は大きい。** 起動時にページフォールトを済ませた領域では、1ページあたりの書き込みは約 2.7ns でした。実行中にコミットとファーストタッチを行う場合（約 380ns）の 100 倍以上の速さです。代わりに、16MB の領域を作る時間が 0.056ms から 2ms に増えます。起動時の 2ms で、実行中のカクつきの原因を取り除けるなら、十分に割に合う取引です。

## まとめ

- `VirtualMemory` で OS の仮想メモリ API を包んだ。予約の持ち主を1つにするため、コピーを禁止してムーブだけを許した。失敗は `std::expected` で返す
- `MemoryArena` で、起動時に予約したアドレス空間を名前付きの領域に切り分けた。領域の大きさがサブシステムの予算になる
- 領域ごとに、起動時にすべてコミットする（`Upfront`）か、使う分だけ後からコミットする（`OnDemand`）かを選べるようにした。`prefault` でファーストタッチのコストを起動時に払える
- 領域の間に、予約だけのガードページを置いた。オーバーランはその場でクラッシュする
- ポインタを受け取るオーバーロードは、文字列リテラルや 0 を予想外に吸い込むことがある

次章では、ここまで場当たり的に書いてきたテストとベンチマークを整理し、第2部以降のすべてのアロケータで使う基盤を作ります。
