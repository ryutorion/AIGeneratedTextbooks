# 第13章 TLSF アロケータ

[← 前章：フリーリストアロケータ](chapter12.md) ｜ [目次へ戻る](README.md) ｜ [次章：バディアロケータ →](chapter14.md)

[第12章](chapter12.md)のフリーリストアロケータには、根本的な弱点がありました。空きブロックの探索に、空きブロックの数に比例する時間がかかることです。First-Fit は速いけれど断片化しやすく、Best-Fit は断片化しにくいけれど遅い、というトレードオフもありました。

**TLSF**（Two-Level Segregated Fit）は、この問題を解決するアルゴリズムです。2004 年に、リアルタイムシステムのために M. Masmano らによって発表されました。TLSF の特徴は次のとおりです。

- 確保も解放も **O(1)**。空きブロックの数に関係なく、決まった数の命令で終わる
- Best-Fit に近い選び方をするので、断片化しにくい
- 管理情報が小さく、実装が比較的単純

最悪の場合の時間が保証されることから、ゲームエンジンの汎用ヒープとして広く使われています。本章では TLSF を実装し、第12章のアロケータと、速さ、断片化、そして**1回ごとの時間の分布**を比べます。

## 13.1 TLSF の原理と O(1) 保証

### 大きさで分類したリスト

TLSF の基本的な考え方は、空きブロックを**大きさごとに別々のリスト**に入れておくことです。リストを1本にすると、十分な大きさのブロックを探すために全体を調べる必要がありました。大きさごとに分けておけば、「要求以上の大きさのブロックが入っているリスト」の先頭を取るだけで済みます。

問題は、リストの数です。大きさの1バイトごとにリストを作ると、リストが多すぎます。大きさを 2 のべき乗ごと（16〜31、32〜63、64〜127、…）に分けると、リストの数は少なくなりますが、1つのリストの中の大きさの幅が広すぎて、「要求以上のブロック」を保証するには1つ上のリストを使うしかなく、最大で約 2 倍の無駄が出ます。

TLSF は、この2つを組み合わせて **2 段階**で分類します。

1. **第1段階（First Level, FL）**：大きさの 2 のべき乗の範囲。`[256, 512)`、`[512, 1024)`、`[1024, 2048)`、…
2. **第2段階（Second Level, SL）**：その範囲をさらに **16 等分**する

```text
FL=1: [256, 512)   → 16 個のリスト: [256,272) [272,288) ... [496,512)   （16 バイト刻み）
FL=2: [512, 1024)  → 16 個のリスト: [512,544) [544,576) ... [992,1024)  （32 バイト刻み）
FL=3: [1024, 2048) → 16 個のリスト: [1024,1088) ...                     （64 バイト刻み）
...
```

各リストの大きさの幅は、範囲の 1/16 です。したがって、要求に対して1つ上のリストを使っても、無駄は最大で約 1/16（6.25%）に収まります。

### ビットマップで「空でないリスト」を探す

リストが分類されていても、要求以上の大きさのリストが空なら、さらに上のリストを探す必要があります。これを1つずつ調べていては O(1) になりません。

そこで、**どのリストが空でないかをビットで記録**しておきます。

- 第1段階のビットマップ（64 ビット）：ビット `fl` が 1 なら、第1段階 `fl` の中に空でないリストがある
- 第2段階のビットマップ（第1段階ごとに 16 ビット）：ビット `sl` が 1 なら、リスト `(fl, sl)` は空でない

「`sl` 以上で空でない最初のリスト」は、ビットマップの `sl` 未満のビットを 0 にしてから、**一番下の 1 のビットの位置**を求めれば分かります。

```cpp
std::uint32_t slMap = slBitmap[fl] & (~0u << sl); // sl 未満のビットを消す
std::uint32_t found = std::countr_zero(slMap);    // 一番下の 1 の位置
```

`std::countr_zero`（C++20 の `<bit>`）は、x64 では `tzcnt` という1命令になります。[第4章](chapter04.md)で `<bit>` を紹介したときに予告したとおり、これが TLSF の O(1) の秘密です。どれだけリストがあっても、ビット演算数回で、使うべきリストが決まります。

## 13.2 大きさとリストの対応

### `MapInsert`：ブロックを入れるリスト

空きブロックを入れるときは、その大きさを含むリストを求めます。

- 256 未満：第1段階は 0。第2段階は `size / 16`（16 バイト刻み）
- 256 以上：最上位ビットの位置 `log2 = bit_width(size) - 1` を求め、第1段階は `log2 - 7`（256 なら 1）。第2段階は、最上位ビットの次の 4 ビット `(size >> (log2 - 4)) - 16`

```text
size = 1100 (0b100_0100_1100)
log2 = 10 → FL = 10 - 7 = 3（[1024, 2048)）
size >> (10 - 4) = 0b10001 = 17 → SL = 17 - 16 = 1（[1088, 1152)）
```

第2段階の番号が「最上位ビットの次の 4 ビット」になるのは、範囲 `[2^log2, 2^(log2+1))` を 16 等分すると、その中の位置が最上位ビットの次の 4 ビットで表されるからです。

### `MapSearch`：探し始めるリスト

確保するときは、**要求以上の大きさが保証されたリスト**から探す必要があります。`MapInsert` をそのまま使うと、リストの中に要求より小さいブロックが混ざっている可能性があります（`[1088, 1152)` のリストに、要求 1100 より小さい 1090 のブロックがあるかもしれない）。

そこで、要求の大きさを**次のリストの境目まで切り上げて**から `MapInsert` を使います。切り上げた先のリストのブロックは、どれも要求以上の大きさです。リストの中を探す必要がなく、先頭を取るだけで済みます。これが「Good-Fit」と呼ばれる TLSF の選び方で、Best-Fit に近い結果を O(1) で得られます。

## 13.3 実装

### ブロックの形式を共有する

TLSF のブロックの構造（ヘッダ、フッタ、転送用のヘッダ）は、[第12章](chapter12.md)のフリーリストアロケータとまったく同じにしました。違うのは、空きブロックの管理（1本のリストか、分類したリストとビットマップか）だけです。

そこで、ブロックの形式に関わる定義を、ライブラリの内部用のヘッダ `BoundaryTagBlock.h` に移して、2つのアロケータで共有します。利用者が使うものではないので、公開ヘッダの `include/gmem` ではなく、`src` に置きました。

**`Allocators/src/BoundaryTagBlock.h`**（新規）

```cpp
#pragma once

// FreeListAllocator（第12章）と TlsfAllocator（第13章）が共有する、ブロックの形式。
// ライブラリの内部だけで使うので、公開ヘッダ（include/gmem）ではなく src に置く。
//
//   使用中: [Header 16][ペイロード ............ ][Footer 8]
//   空き:   [Header 16][FreeListNode 16][未使用  ][Footer 8]
//
//   Header.size と Footer はブロック全体の大きさ（16 の倍数）。
//   Footer があるので、あるブロックの直前のブロックの先頭を、直前の Footer から求められる（境界タグ）。
//
//   アライメントが 16 より大きい確保では、ペイロードの途中にそろった位置を作り、
//   その直前に「本当のペイロードまで何バイト戻るか」を書いた転送用のヘッダを置く。

#include <cstddef>
#include <new>

namespace gmem::detail {

struct FreeListNode
{
    FreeListNode* next;
    FreeListNode* prev;
};

struct BlockHeader
{
    std::size_t size; // ブロック全体の大きさ（転送用のヘッダでは、本当のペイロードまでの距離）
    std::size_t tag;  // ブロックの状態を表す決まった値
};

inline constexpr std::size_t kBlockHeaderSize = sizeof(BlockHeader);
inline constexpr std::size_t kBlockFooterSize = sizeof(std::size_t);
static_assert(kBlockHeaderSize == 16);

// 状態を表す値。0 や 1 ではなく珍しい値にしておくと、壊れたヘッダや無関係なポインタを見分けやすい
inline constexpr std::size_t kFreeTag = 0xF4EE'B10C'F4EE'B10Cull;
inline constexpr std::size_t kUsedTag = 0x05ED'B10C'05ED'B10Cull;
inline constexpr std::size_t kRedirectTag = 0xA119'4ED0'A119'4ED0ull;

// ヘッダなどは、バイト列の上に placement new で作ったオブジェクト。
// 後でアドレスから触るときは std::launder を通す

inline BlockHeader* HeaderAt(std::byte* block) noexcept
{
    return std::launder(reinterpret_cast<BlockHeader*>(block));
}

inline std::size_t& FooterOf(std::byte* blockEnd) noexcept
{
    return *std::launder(reinterpret_cast<std::size_t*>(blockEnd - kBlockFooterSize));
}

inline FreeListNode* NodeAt(std::byte* block) noexcept
{
    return std::launder(reinterpret_cast<FreeListNode*>(block + kBlockHeaderSize));
}

inline std::byte* BlockOf(const FreeListNode* node) noexcept
{
    return const_cast<std::byte*>(reinterpret_cast<const std::byte*>(node)) - kBlockHeaderSize;
}

// ブロックのヘッダとフッタを書く
inline void WriteBoundaryTags(std::byte* block, std::size_t size, std::size_t tag) noexcept
{
    ::new (block) BlockHeader{size, tag};
    ::new (block + size - kBlockFooterSize) std::size_t(size);
}

} // namespace gmem::detail
```


第12章のフリーリストアロケータは、自分の中の定義を消して、このヘッダを使うように書き換えます。

**`Allocators/src/FreeListAllocator.cpp`**（変更）

```diff
@@ -1,88 +1,27 @@
 #include "gmem/FreeListAllocator.h"
 
 #include "gmem/MemoryArena.h"
 
+#include "BoundaryTagBlock.h"
+
 #include <algorithm>
 #include <new>
 #include <utility>
 
 namespace gmem {
 
-//------------------------------------------------------------------------------
-// ブロックの構造
-//
-//   使用中: [Header 16][ペイロード ............ ][Footer 8]
-//   空き:   [Header 16][FreeNode 16][未使用 ...  ][Footer 8]
-//
-//   Header.size と Footer はブロック全体の大きさ（16 の倍数）。
-//   Footer があるので、あるブロックの直前のブロックの先頭を、直前の Footer から求められる（境界タグ）。
-//
-//   アライメントが 16 より大きい確保では、ペイロードの途中にそろった位置を作り、
-//   その直前に「本当のペイロードまで何バイト戻るか」を書いた転送用のヘッダを置く。
-//------------------------------------------------------------------------------
-
-namespace detail {
-
-struct FreeListNode
-{
-    FreeListNode* next;
-    FreeListNode* prev;
-};
-
-} // namespace detail
+// ブロックの形式（ヘッダ・フッタ・転送用ヘッダ）は BoundaryTagBlock.h を参照
+using namespace detail;
 
 namespace {
 
-using FreeNode = detail::FreeListNode;
-
 constexpr std::size_t kHeaderSize = FreeListAllocator::kHeaderSize;
 constexpr std::size_t kFooterSize = FreeListAllocator::kFooterSize;
-
-struct Header
-{
-    std::size_t size; // ブロック全体の大きさ（転送用のヘッダでは、本当のペイロードまでの距離）
-    std::size_t tag;  // ブロックの状態を表す決まった値
-};
-static_assert(sizeof(Header) == kHeaderSize);
-static_assert(sizeof(FreeNode) + kHeaderSize + kFooterSize <= FreeListAllocator::kMinBlockSize);
-
-// 状態を表す値。0 や 1 ではなく珍しい値にしておくと、壊れたヘッダや無関係なポインタを見分けやすい
-constexpr std::size_t kFreeTag = 0xF4EE'B10C'F4EE'B10Cull;
-constexpr std::size_t kUsedTag = 0x05ED'B10C'05ED'B10Cull;
-constexpr std::size_t kRedirectTag = 0xA119'4ED0'A119'4ED0ull;
-
-// ヘッダなどは、バイト列の上に placement new で作ったオブジェクト。
-// 後でアドレスから触るときは std::launder を通す
-
-Header* HeaderAt(std::byte* block) noexcept
-{
-    return std::launder(reinterpret_cast<Header*>(block));
-}
-
-std::size_t& FooterOf(std::byte* blockEnd) noexcept
-{
-    return *std::launder(reinterpret_cast<std::size_t*>(blockEnd - kFooterSize));
-}
-
-FreeNode* NodeAt(std::byte* block) noexcept
-{
-    return std::launder(reinterpret_cast<FreeNode*>(block + kHeaderSize));
-}
-
-std::byte* BlockOf(const FreeNode* node) noexcept
-{
-    return const_cast<std::byte*>(reinterpret_cast<const std::byte*>(node)) - kHeaderSize;
-}
-
-// ブロックのヘッダとフッタを書く
-void WriteBoundaryTags(std::byte* block, std::size_t size, std::size_t tag) noexcept
-{
-    ::new (block) Header{size, tag};
-    ::new (block + size - kFooterSize) std::size_t(size);
-}
+static_assert(kHeaderSize == kBlockHeaderSize && kFooterSize == kBlockFooterSize);
+static_assert(sizeof(FreeListNode) + kHeaderSize + kFooterSize <= FreeListAllocator::kMinBlockSize);
 
 } // namespace
 
 FreeListAllocator::FreeListAllocator(void* buffer, std::size_t size, FitPolicy policy) noexcept : m_policy(policy)
 {
     GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
@@ -300,13 +239,13 @@ void* FreeListAllocator::Allocate(std::size_t size, std::size_t alignment) noexc
 
     std::byte* payload = block + kHeaderSize;
     if (overAligned)
     {
         // 転送用のヘッダの分（16 バイト）以上あけて、そろった位置を作る
         std::byte* aligned = AlignUp(payload + kHeaderSize, alignment);
-        ::new (aligned - kHeaderSize) Header{static_cast<std::size_t>(aligned - payload), kRedirectTag};
+        ::new (aligned - kHeaderSize) BlockHeader{static_cast<std::size_t>(aligned - payload), kRedirectTag};
         payload = aligned;
     }
     DebugFill(payload, size, kAllocatedFill);
     return payload;
 }
 
@@ -316,13 +255,13 @@ void FreeListAllocator::Deallocate(void* ptr) noexcept
     {
         return;
     }
     GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");
 
     auto* payload = static_cast<std::byte*>(ptr);
-    Header* header = HeaderAt(payload - kHeaderSize);
+    BlockHeader* header = HeaderAt(payload - kHeaderSize);
     if (header->tag == kRedirectTag)
     {
         payload -= header->size; // アライメントのためにずらした位置から、本当のペイロードに戻る
         header = HeaderAt(payload - kHeaderSize);
     }
     if (header->tag != kUsedTag) [[unlikely]]
@@ -387,13 +326,13 @@ bool FreeListAllocator::Validate() const noexcept
     std::size_t freeBlocks = 0;
     std::size_t freeBytes = 0;
     std::size_t usedBlocks = 0;
     bool previousWasFree = false;
     for (std::byte* block = m_begin; block < m_begin + m_capacity;)
     {
-        const Header* header = HeaderAt(block);
+        const BlockHeader* header = HeaderAt(block);
         const std::size_t size = header->size;
         if (size < kMinBlockSize || !IsAligned(size, kGranularity) ||
             size > static_cast<std::size_t>(m_begin + m_capacity - block))
         {
             return false; // 大きさがおかしい
         }
```


### TLSF 本体

**`Allocators/include/gmem/TlsfAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"
#include "gmem/FreeListAllocator.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// TlsfAllocator（Two-Level Segregated Fit）
//   空きブロックを大きさで 2 段階に分類したリストで管理し、確保も解放も O(1) で行う汎用のアロケータ。
//   - 第1段階（FL）：大きさの 2 のべき乗の範囲（[256, 512), [512, 1024), ...）
//   - 第2段階（SL）：その範囲をさらに 16 等分
//   空でないリストをビットマップで記録し、<bit> の countr_zero で「十分な大きさのリスト」を一発で見つける。
//   ブロックの構造（ヘッダ・フッタ・転送用ヘッダ）は第12章の FreeListAllocator と同じ。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class TlsfAllocator
{
public:
    static constexpr std::size_t kHeaderSize = 16;
    static constexpr std::size_t kFooterSize = 8;
    static constexpr std::size_t kGranularity = 16;
    static constexpr std::size_t kMinBlockSize = 48;

    static constexpr std::uint32_t kSLLog2 = 4;                    // 第2段階の分割数の log2
    static constexpr std::uint32_t kSLCount = 1u << kSLLog2;        // 第2段階の分割数（16）
    static constexpr std::size_t kSmallLimit = kSLCount * kGranularity; // これ未満は 16 バイト刻みのリスト（256）
    static constexpr auto kFLShift = static_cast<std::uint32_t>(std::bit_width(kSmallLimit) - 1); // log2(256) = 8
    static constexpr std::uint32_t kFLCount = 32;                   // 第1段階のリストの数

    // ブロックの大きさから、そのブロックを入れるリストの番号 (fl, sl) を求める（切り捨て）
    struct ListIndex
    {
        std::uint32_t fl;
        std::uint32_t sl;
    };

    [[nodiscard]] static constexpr ListIndex MapInsert(std::size_t size) noexcept
    {
        if (size < kSmallLimit)
        {
            return {0, static_cast<std::uint32_t>(size / kGranularity)};
        }
        const auto log2 = static_cast<std::uint32_t>(std::bit_width(size) - 1); // 最上位ビットの位置
        const auto sl = static_cast<std::uint32_t>(size >> (log2 - kSLLog2)) - kSLCount;
        return {log2 - kFLShift + 1, sl};
    }

    // 確保の要求から、探し始めるリストの番号を求める（切り上げ）。
    // そのリストのどのブロックも、要求以上の大きさであることが保証される
    [[nodiscard]] static constexpr ListIndex MapSearch(std::size_t size) noexcept
    {
        if (size >= kSmallLimit)
        {
            const auto log2 = static_cast<std::uint32_t>(std::bit_width(size) - 1);
            size += (std::size_t{1} << (log2 - kSLLog2)) - 1; // 次のリストの境目まで切り上げる
        }
        return MapInsert(size);
    }

    TlsfAllocator() noexcept;
    TlsfAllocator(void* buffer, std::size_t size) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    explicit TlsfAllocator(ArenaRegion& region) noexcept;

    TlsfAllocator(TlsfAllocator&& other) noexcept;
    TlsfAllocator& operator=(TlsfAllocator&& other) noexcept;
    TlsfAllocator(const TlsfAllocator&) = delete;
    TlsfAllocator& operator=(const TlsfAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_capacity);
    }

    void Reset() noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // 状態の集計（FreeListAllocator と同じ形式）。空きブロックの数に比例する時間がかかる
    [[nodiscard]] FreeListStats GetStats() const noexcept;

    // 内部の構造（ブロックの並び、リスト、ビットマップ）が正しいかを確かめる（テスト用）
    [[nodiscard]] bool Validate() const noexcept;

private:
    using FreeNode = detail::FreeListNode;

    void Initialize(void* buffer, std::size_t size) noexcept;
    void InsertFreeBlock(std::byte* block, std::size_t size) noexcept;
    void RemoveFreeBlock(std::byte* block, std::size_t size) noexcept;
    [[nodiscard]] std::byte* FindFreeBlock(std::size_t size) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::uint64_t m_flBitmap = 0;                         // ビット fl：第1段階 fl に空でないリストがある
    std::array<std::uint32_t, kFLCount> m_slBitmap{};     // ビット sl：リスト (fl, sl) が空でない
    std::array<std::array<FreeNode*, kSLCount>, kFLCount> m_heads{}; // 各リストの先頭
    std::size_t m_freeBlocks = 0;
    std::size_t m_freeBytes = 0;
    std::size_t m_usedBlocks = 0;
};

} // namespace gmem
```


**`Allocators/src/TlsfAllocator.cpp`**（新規）

```cpp
#include "gmem/TlsfAllocator.h"

#include "gmem/MemoryArena.h"

#include "BoundaryTagBlock.h"

#include <algorithm>
#include <new>
#include <utility>

namespace gmem {

// ブロックの形式（ヘッダ・フッタ・転送用ヘッダ）は第12章の FreeListAllocator と同じ（BoundaryTagBlock.h）
using namespace detail;

namespace {

constexpr std::size_t kHeaderSize = TlsfAllocator::kHeaderSize;
constexpr std::size_t kFooterSize = TlsfAllocator::kFooterSize;
static_assert(kHeaderSize == kBlockHeaderSize && kFooterSize == kBlockFooterSize);

} // namespace

TlsfAllocator::TlsfAllocator() noexcept = default;

TlsfAllocator::TlsfAllocator(void* buffer, std::size_t size) noexcept
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    Initialize(buffer, size);
}

TlsfAllocator::TlsfAllocator(ArenaRegion& region) noexcept
{
    const bool committed = region.CommittedSize() == region.Size();
    GMEM_ASSERT(committed, "TlsfAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
    Initialize(region.Base(), committed ? region.Size() : 0);
}

TlsfAllocator::TlsfAllocator(TlsfAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_flBitmap(std::exchange(other.m_flBitmap, 0)),
      m_slBitmap(std::exchange(other.m_slBitmap, {})),
      m_heads(std::exchange(other.m_heads, {})),
      m_freeBlocks(std::exchange(other.m_freeBlocks, 0)),
      m_freeBytes(std::exchange(other.m_freeBytes, 0)),
      m_usedBlocks(std::exchange(other.m_usedBlocks, 0))
{
}

TlsfAllocator& TlsfAllocator::operator=(TlsfAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_flBitmap = std::exchange(other.m_flBitmap, 0);
        m_slBitmap = std::exchange(other.m_slBitmap, {});
        m_heads = std::exchange(other.m_heads, {});
        m_freeBlocks = std::exchange(other.m_freeBlocks, 0);
        m_freeBytes = std::exchange(other.m_freeBytes, 0);
        m_usedBlocks = std::exchange(other.m_usedBlocks, 0);
    }
    return *this;
}

void TlsfAllocator::Initialize(void* buffer, std::size_t size) noexcept
{
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, kGranularity);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    m_capacity = size > padding ? AlignDown(size - padding, kGranularity) : 0;
    if (m_capacity < kMinBlockSize || MapInsert(m_capacity).fl >= kFLCount)
    {
        GMEM_ASSERT(m_capacity < kMinBlockSize, "TlsfAllocator が扱える大きさを超えています");
        m_capacity = 0;
    }
    Reset();
}

void TlsfAllocator::Reset() noexcept
{
    m_flBitmap = 0;
    m_slBitmap = {};
    m_heads = {};
    m_freeBlocks = 0;
    m_freeBytes = 0;
    m_usedBlocks = 0;
    if (m_capacity != 0)
    {
        InsertFreeBlock(m_begin, m_capacity);
    }
}

//------------------------------------------------------------------------------
// 分類されたリストとビットマップ
//------------------------------------------------------------------------------

void TlsfAllocator::InsertFreeBlock(std::byte* block, std::size_t size) noexcept
{
    const auto [fl, sl] = MapInsert(size);
    WriteBoundaryTags(block, size, kFreeTag);

    FreeNode*& head = m_heads[fl][sl];
    auto* node = ::new (block + kHeaderSize) FreeNode{head, nullptr};
    if (head != nullptr)
    {
        head->prev = node;
    }
    head = node;

    // リストが空でなくなったことをビットマップに記録する
    m_flBitmap |= std::uint64_t{1} << fl;
    m_slBitmap[fl] |= 1u << sl;
    ++m_freeBlocks;
    m_freeBytes += size;
}

void TlsfAllocator::RemoveFreeBlock(std::byte* block, std::size_t size) noexcept
{
    const auto [fl, sl] = MapInsert(size);
    FreeNode* node = NodeAt(block);

    if (node->prev != nullptr)
    {
        node->prev->next = node->next;
    }
    else
    {
        m_heads[fl][sl] = node->next;
    }
    if (node->next != nullptr)
    {
        node->next->prev = node->prev;
    }

    // リストが空になったら、ビットマップのビットを下ろす
    if (m_heads[fl][sl] == nullptr)
    {
        m_slBitmap[fl] &= ~(1u << sl);
        if (m_slBitmap[fl] == 0)
        {
            m_flBitmap &= ~(std::uint64_t{1} << fl);
        }
    }
    --m_freeBlocks;
    m_freeBytes -= size;
}

std::byte* TlsfAllocator::FindFreeBlock(std::size_t size) noexcept
{
    auto [fl, sl] = MapSearch(size);
    if (fl >= kFLCount)
    {
        return nullptr;
    }

    // 1. 同じ第1段階の中で、sl 以上の空でないリストを探す
    std::uint32_t slMap = m_slBitmap[fl] & (~0u << sl);
    if (slMap == 0)
    {
        // 2. なければ、fl より大きい第1段階の中で、空でないものを探す
        const std::uint64_t flMap = m_flBitmap & (~std::uint64_t{0} << (fl + 1));
        if (flMap == 0)
        {
            return nullptr; // 十分な大きさの空きブロックがない
        }
        fl = static_cast<std::uint32_t>(std::countr_zero(flMap));
        slMap = m_slBitmap[fl];
    }
    sl = static_cast<std::uint32_t>(std::countr_zero(slMap));

    // そのリストの先頭のブロックを使う。どのブロックも要求以上の大きさなので、探す必要はない
    return BlockOf(m_heads[fl][sl]);
}

//------------------------------------------------------------------------------
// 確保と解放（流れは第12章と同じ。探す処理だけが O(1) になっている）
//------------------------------------------------------------------------------

void* TlsfAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (size == 0 || size > m_capacity || alignment > m_capacity)
    {
        return nullptr;
    }

    const bool overAligned = alignment > kGranularity;
    const std::size_t payloadSize = overAligned ? size + alignment : size;
    if (payloadSize > m_capacity)
    {
        return nullptr;
    }
    const std::size_t blockSize =
        std::max(AlignUp(kHeaderSize + payloadSize + kFooterSize, kGranularity), kMinBlockSize);

    std::byte* block = FindFreeBlock(blockSize);
    if (block == nullptr)
    {
        return nullptr;
    }

    std::size_t foundSize = HeaderAt(block)->size;
    RemoveFreeBlock(block, foundSize);

    if (foundSize - blockSize >= kMinBlockSize)
    {
        InsertFreeBlock(block + blockSize, foundSize - blockSize);
        foundSize = blockSize;
    }

    WriteBoundaryTags(block, foundSize, kUsedTag);
    ++m_usedBlocks;

    std::byte* payload = block + kHeaderSize;
    if (overAligned)
    {
        std::byte* aligned = AlignUp(payload + kHeaderSize, alignment);
        ::new (aligned - kHeaderSize) BlockHeader{static_cast<std::size_t>(aligned - payload), kRedirectTag};
        payload = aligned;
    }
    DebugFill(payload, size, kAllocatedFill);
    return payload;
}

void TlsfAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");

    auto* payload = static_cast<std::byte*>(ptr);
    BlockHeader* header = HeaderAt(payload - kHeaderSize);
    if (header->tag == kRedirectTag)
    {
        payload -= header->size;
        header = HeaderAt(payload - kHeaderSize);
    }
    if (header->tag != kUsedTag) [[unlikely]]
    {
        GMEM_ASSERT(false, "二重解放か、ヘッダが壊れています");
        return;
    }

    std::byte* block = payload - kHeaderSize;
    std::size_t size = header->size;
    DebugFill(payload, size - kHeaderSize - kFooterSize, kFreedFill);
    --m_usedBlocks;

    std::byte* next = block + size;
    if (next < m_begin + m_capacity && HeaderAt(next)->tag == kFreeTag)
    {
        const std::size_t nextSize = HeaderAt(next)->size;
        RemoveFreeBlock(next, nextSize);
        size += nextSize;
    }

    if (block > m_begin)
    {
        const std::size_t previousSize = FooterOf(block);
        std::byte* previous = block - previousSize;
        if (HeaderAt(previous)->tag == kFreeTag)
        {
            RemoveFreeBlock(previous, previousSize);
            block = previous;
            size += previousSize;
        }
    }

    InsertFreeBlock(block, size);
}

//------------------------------------------------------------------------------
// 集計と検証
//------------------------------------------------------------------------------

FreeListStats TlsfAllocator::GetStats() const noexcept
{
    FreeListStats stats;
    stats.usedBlocks = m_usedBlocks;
    stats.freeBlocks = m_freeBlocks;
    stats.freeBytes = m_freeBytes;
    stats.usedBytes = m_capacity - m_freeBytes;

    // 最大の空きブロックは、空でない最も大きな第1段階のリストの中にある
    if (m_flBitmap != 0)
    {
        const auto fl = static_cast<std::uint32_t>(std::bit_width(m_flBitmap) - 1);
        for (std::uint32_t sl = 0; sl < kSLCount; ++sl)
        {
            for (const FreeNode* node = m_heads[fl][sl]; node != nullptr; node = node->next)
            {
                stats.largestFreeBlock = std::max(stats.largestFreeBlock, HeaderAt(BlockOf(node))->size);
            }
        }
    }
    return stats;
}

bool TlsfAllocator::Validate() const noexcept
{
    // 1. 先頭から順にすべてのブロックをたどる
    std::size_t freeBlocks = 0;
    std::size_t freeBytes = 0;
    std::size_t usedBlocks = 0;
    bool previousWasFree = false;
    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
    {
        const BlockHeader* header = HeaderAt(block);
        const std::size_t size = header->size;
        if (size < kMinBlockSize || !IsAligned(size, kGranularity) ||
            size > static_cast<std::size_t>(m_begin + m_capacity - block) || FooterOf(block + size) != size)
        {
            return false;
        }
        if (header->tag == kFreeTag)
        {
            if (previousWasFree)
            {
                return false;
            }
            ++freeBlocks;
            freeBytes += size;
            previousWasFree = true;
        }
        else if (header->tag == kUsedTag)
        {
            ++usedBlocks;
            previousWasFree = false;
        }
        else
        {
            return false;
        }
        block += size;
    }

    // 2. すべてのリストをたどり、ブロックが正しいリストにあり、ビットマップと一致するか確かめる
    std::size_t listed = 0;
    for (std::uint32_t fl = 0; fl < kFLCount; ++fl)
    {
        const bool flBit = (m_flBitmap >> fl) & 1;
        if (flBit != (m_slBitmap[fl] != 0))
        {
            return false;
        }
        for (std::uint32_t sl = 0; sl < kSLCount; ++sl)
        {
            const bool slBit = (m_slBitmap[fl] >> sl) & 1;
            if (slBit != (m_heads[fl][sl] != nullptr))
            {
                return false;
            }
            const FreeNode* previous = nullptr;
            for (const FreeNode* node = m_heads[fl][sl]; node != nullptr; node = node->next)
            {
                const BlockHeader* header = HeaderAt(BlockOf(node));
                const ListIndex index = MapInsert(header->size);
                if (node->prev != previous || header->tag != kFreeTag || index.fl != fl || index.sl != sl)
                {
                    return false;
                }
                previous = node;
                ++listed;
            }
        }
    }

    return listed == freeBlocks && freeBlocks == m_freeBlocks && freeBytes == m_freeBytes &&
           usedBlocks == m_usedBlocks;
}

} // namespace gmem
```


### 第12章との違い

`Allocate` と `Deallocate` の流れ（分割、ヘッダとフッタの書き込み、前後の結合）は、第12章とまったく同じです。違うのは次の3つの関数だけです。

**`InsertFreeBlock`**：`MapInsert` でリストを求め、その先頭に入れて、ビットマップの2つのビットを立てます。

**`RemoveFreeBlock`**：リストから取り除き、リストが空になったら第2段階のビットを、第1段階のすべてのリストが空になったら第1段階のビットを下ろします。リストのどこにあるブロックでも、双方向リストなので O(1) で取り除けます。どのリストにあるかは、ブロックの大きさから `MapInsert` で計算できるので、記録しておく必要はありません。

**`FindFreeBlock`**：13.1節のビット演算です。まず同じ第1段階の中で `sl` 以上の空でないリストを探し、なければ第1段階のビットマップで `fl` より大きい空でない段階を探します。どちらも `std::countr_zero` 1回です。見つかったリストの先頭のブロックを、そのまま使います。**ループが1つもない**ことに注目してください。

### 定数の選び方

| 定数 | 値 | 意味 |
|---|---|---|
| `kSLLog2` | 4 | 第2段階の分割数は 16。8 や 32 にする実装もある。大きいほど無駄は減るが、ビットマップとリストの先頭の配列が大きくなる |
| `kSmallLimit` | 256 | これ未満の大きさは、16 バイト刻みのリストで正確に扱う |
| `kFLCount` | 32 | 第1段階の数。最大で 2^38 バイト（256GB）程度のブロックまで扱える |

リストの先頭の配列は 32 × 16 = 512 個のポインタで、4KB になります。これがアロケータのオブジェクトの中に入るので、`TlsfAllocator` のオブジェクトは 4KB 強の大きさになります。

`Validate` は、第12章の検証に加えて、すべての空きブロックが正しいリスト（大きさから計算した `(fl, sl)`）に入っていることと、ビットマップのビットとリストの空き具合が一致していることを確かめます。

## 13.4 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -47,24 +47,29 @@
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
+    <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
+  <ItemGroup>
+    <ClInclude Include="src\BoundaryTagBlock.h" />
+  </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
+    <ClCompile Include="src\TlsfAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -50,12 +50,13 @@
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
+    <ClCompile Include="TlsfAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocatorConformance.h" />
     <ClInclude Include="TestUtil.h" />
```


### テストコード

**`Tests/TlsfAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using Tlsf = gmem::TlsfAllocator;

static_assert(gmem::Allocator<Tlsf>);
static_assert(gmem::OwningAllocator<Tlsf>);
static_assert(gmem::ResettableAllocator<Tlsf>);

//------------------------------------------------------------------------------
// 大きさからリストの番号への対応（コンパイル時に確かめる）
//------------------------------------------------------------------------------

// 256 未満は 16 バイト刻み
static_assert(Tlsf::MapInsert(48).fl == 0 && Tlsf::MapInsert(48).sl == 3);
static_assert(Tlsf::MapInsert(240).fl == 0 && Tlsf::MapInsert(240).sl == 15);
// [256, 512) は 16 バイト刻みで 16 個のリスト
static_assert(Tlsf::MapInsert(256).fl == 1 && Tlsf::MapInsert(256).sl == 0);
static_assert(Tlsf::MapInsert(271).fl == 1 && Tlsf::MapInsert(271).sl == 0);
static_assert(Tlsf::MapInsert(272).fl == 1 && Tlsf::MapInsert(272).sl == 1);
static_assert(Tlsf::MapInsert(511).fl == 1 && Tlsf::MapInsert(511).sl == 15);
// [1024, 2048) は 64 バイト刻み
static_assert(Tlsf::MapInsert(1024).fl == 3 && Tlsf::MapInsert(1024).sl == 0);
static_assert(Tlsf::MapInsert(1088).fl == 3 && Tlsf::MapInsert(1088).sl == 1);
// 探すときは切り上げる：257 バイトは [272, 288) のリストから探す
static_assert(Tlsf::MapSearch(257).fl == 1 && Tlsf::MapSearch(257).sl == 1);
static_assert(Tlsf::MapSearch(272).fl == 1 && Tlsf::MapSearch(272).sl == 1);
static_assert(Tlsf::MapSearch(1025).fl == 3 && Tlsf::MapSearch(1025).sl == 1);

namespace {

// リスト (fl, sl) に入るブロックの最小の大きさ
std::size_t ListLowerBound(Tlsf::ListIndex index)
{
    if (index.fl == 0)
    {
        return index.sl * Tlsf::kGranularity;
    }
    const std::size_t rangeBegin = std::size_t{1} << (index.fl + Tlsf::kFLShift - 1);
    return rangeBegin + index.sl * (rangeBegin >> Tlsf::kSLLog2);
}

} // namespace

TEST(TlsfMappingTest, SearchedListAlwaysSatisfiesRequest)
{
    for (std::size_t size = Tlsf::kMinBlockSize; size < 4_MiB; size += 16)
    {
        // 探し始めるリストのどのブロックも、要求以上の大きさである
        const std::size_t lower = ListLowerBound(Tlsf::MapSearch(size));
        ASSERT_GE(lower, size) << size;
        // 切り上げによる無駄は、要求の 1/16 程度に収まる
        ASSERT_LE(lower - size, size / Tlsf::kSLCount + Tlsf::kGranularity) << size;
        // 入れるときのリストは、その大きさを含む
        ASSERT_LE(ListLowerBound(Tlsf::MapInsert(size)), size) << size;
    }
}

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

struct TlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    TlsfEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Tlsf", .size = kCapacity});
        allocator = Tlsf(*region);
    }

    ~TlsfEnv()
    {
        EXPECT_TRUE(allocator.Validate());
    }

    Tlsf& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    Tlsf allocator;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Tlsf, AllocatorConformanceTest, ::testing::Types<TlsfEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// TLSF 固有のテスト
//------------------------------------------------------------------------------

namespace {

class TlsfAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[64 * 1024]{};
    Tlsf m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(TlsfAllocatorTest, StartsAsOneFreeBlock)
{
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.largestFreeBlock, sizeof(m_buffer));
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_F(TlsfAllocatorTest, PrefersSmallBlockOverLargeOne)
{
    // 小さな空き（128 バイト）を作り、その後ろに大きな空きが残っている状態にする
    void* small = m_allocator.Allocate(128 - 24);
    void* separator = m_allocator.Allocate(8);
    ASSERT_NE(separator, nullptr);
    m_allocator.Deallocate(small);
    ASSERT_EQ(m_allocator.GetStats().freeBlocks, 2u);

    // 100 バイトの要求には、大きな空きを切り分けずに、ちょうど良い小さな空きが使われる（Best-Fit に近い）
    EXPECT_EQ(m_allocator.Allocate(100), small);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_F(TlsfAllocatorTest, CoalescesNeighbors)
{
    void* a = m_allocator.Allocate(1000);
    void* b = m_allocator.Allocate(2000);
    void* c = m_allocator.Allocate(3000);
    m_allocator.Deallocate(a);
    m_allocator.Deallocate(c);
    m_allocator.Deallocate(b);

    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 1u);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_F(TlsfAllocatorTest, OverAlignedAllocation)
{
    for (std::size_t alignment = 32; alignment <= 4096; alignment *= 2)
    {
        void* p = m_allocator.Allocate(100, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
        m_allocator.Deallocate(p);
    }
    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 1u);
}

TEST_F(TlsfAllocatorTest, DoubleFreeIsDetectedAndIgnored)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(64);
    void* b = m_allocator.Allocate(64);
    m_allocator.Deallocate(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_TRUE(m_allocator.Validate());
    m_allocator.Deallocate(b);
}

TEST_F(TlsfAllocatorTest, ReturnsNullWhenNoListIsLargeEnough)
{
    EXPECT_EQ(m_allocator.Allocate(sizeof(m_buffer)), nullptr); // ヘッダの分だけ入らない
    EXPECT_NE(m_allocator.Allocate(sizeof(m_buffer) / 2), nullptr);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST(TlsfAllocatorStressTest, RandomStress)
{
    std::vector<std::byte> memory(4_MiB);
    Tlsf allocator(memory.data(), memory.size());

    struct Live
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(2025);

    for (std::uint32_t step = 0; step < 50'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            // 小さいものが多く、ときどき大きいものが混ざる
            const std::size_t size = rng() % 10 == 0 ? 1 + rng() % 65536 : 1 + rng() % 512;
            const std::size_t alignment = std::size_t{1} << (rng() % 9); // 1 〜 256
            void* p = allocator.Allocate(size, alignment);
            if (p != nullptr)
            {
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                gmem::test::FillPattern(p, size, step);
                live.push_back({p, size, step});
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(live[index].ptr, live[index].size, live[index].seed))
                << "step " << step;
            allocator.Deallocate(live[index].ptr);
            live[index] = live.back();
            live.pop_back();
        }
        if (step % 2000 == 0)
        {
            ASSERT_TRUE(allocator.Validate()) << "step " << step;
        }
    }

    for (const Live& block : live)
    {
        allocator.Deallocate(block.ptr);
    }
    EXPECT_EQ(allocator.GetStats().freeBlocks, 1u);
    EXPECT_TRUE(allocator.Validate());
}

TEST(TlsfRegionDeathTest, OnDemandRegionIsRejected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Lazy", .size = 256_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    EXPECT_DEATH(Tlsf allocator(*region), "Upfront");
}
```


**対応のテスト。** `MapInsert` と `MapSearch` は `constexpr` なので、代表的な値を `static_assert` でコンパイル時に確かめています。さらに `SearchedListAlwaysSatisfiesRequest` で、48 バイトから 4MB までのすべての大きさ（16 バイト刻み）について、次の3つを確かめます。

1. 探し始めるリストの最小の大きさは、要求以上である（Good-Fit の保証）
2. 切り上げの無駄は、要求の 1/16 程度に収まる
3. 入れるときのリストは、その大きさを含む

この3つは TLSF の正しさの根幹です。数学的に正しいはずの性質でも、実装のビット演算を1つ間違えれば崩れるので、網羅的にテストしておきます。

**`PrefersSmallBlockOverLargeOne`。** 小さな空きブロックと巨大な空きブロックがあるとき、小さな要求には小さなブロックが使われることを確かめます。First-Fit では、リストの順番によっては巨大なブロックが切り分けられてしまいますが、TLSF は大きさで分類しているので、常に小さいほうが選ばれます。

**ランダムなストレステスト。** 第12章よりも厳しく、5 万回の操作で、ときどき 64KB までの大きなブロックと、256 バイトまでのアライメントを混ぜています。

## 13.5 ベンチマーク

### 1回ごとの時間の分布

TLSF の価値は、平均の速さよりも、**最悪の場合の時間が短く、予測できる**ことにあります。これまでのベンチマークは、多くの回数の平均（合計の時間 ÷ 回数）しか測っていませんでした。そこで、トレースを再生しながら1回ごとの時間を記録し、その分布を報告する `BM_TraceLatency` を共通ベンチマークに追加します。

**`Benchmarks/AllocatorBenchmarks.h`**（変更）

```diff
@@ -10,22 +10,28 @@
 //       LinearEnv();                  // アロケータを準備する（計測には含まれない）
 //       gmem::LinearAllocator& Get(); // 測るアロケータを返す
 //   };
 //
 //   GMEM_ALLOCATOR_BENCHMARKS(LinearEnv);
 //
-// ResettableAllocator（リニアなど）は、各繰り返しの最後に Reset する。Reset の時間も計測に含む。
+// 個別の解放でメモリが戻らないアロケータ（リニア、フレーム）は、環境クラスで
+//   static constexpr bool kResetEachIteration = true;
+// を宣言する。各繰り返しの最後に Reset し、その時間も計測に含む。
 //------------------------------------------------------------------------------
 
 #include "AllocationTrace.h"
 
 #include "gmem/Allocator.h"
 #include "gmem/MallocAllocator.h"
 
 #include <benchmark/benchmark.h>
 
+#include <intrin.h>
+
+#include <algorithm>
+#include <chrono>
 #include <cstddef>
 #include <cstdint>
 #include <cstdlib>
 #include <random>
 #include <type_traits>
 #include <vector>
@@ -40,17 +46,31 @@ struct MallocEnv
         return allocator;
     }
 
     MallocAllocator allocator;
 };
 
-// 個別に解放できないアロケータは、繰り返しの区切りで Reset する
-template <class A>
-void ResetIfPossible(A& allocator) noexcept
+// 環境クラスが kResetEachIteration = true を宣言しているか
+template <class Env>
+inline constexpr bool kResetEachIteration = [] {
+    if constexpr (requires { Env::kResetEachIteration; })
+    {
+        return Env::kResetEachIteration;
+    }
+    else
+    {
+        return false;
+    }
+}();
+
+// 個別の解放でメモリが戻らないアロケータだけ、繰り返しの区切りで Reset する。
+// Reset を持っていても、個別に解放できるアロケータでは呼ばない（Reset が重いアロケータもあるため）
+template <class Env, class A>
+void ResetIfNeeded(A& allocator) noexcept
 {
-    if constexpr (ResettableAllocator<A>)
+    if constexpr (kResetEachIteration<Env>)
     {
         allocator.Reset();
     }
 }
 
 // 同じ大きさの確保と解放を1回ずつ繰り返す。最も単純で、アロケータにとって最も有利なパターン
@@ -63,13 +83,13 @@ void BM_AllocDealloc(benchmark::State& state)
 
     for (auto _ : state)
     {
         void* p = allocator.Allocate(size, kDefaultAlignment);
         benchmark::DoNotOptimize(p);
         allocator.Deallocate(p);
-        ResetIfPossible(allocator);
+        ResetIfNeeded<Env>(allocator);
     }
     state.SetItemsProcessed(state.iterations());
 }
 
 // count 個を続けて確保し、確保と逆の順番（LIFO）で解放する。スタック的な使い方
 template <class Env>
@@ -88,13 +108,13 @@ void BM_Batch_LIFO(benchmark::State& state)
         }
         benchmark::DoNotOptimize(blocks.data());
         for (std::size_t i = count; i > 0; --i)
         {
             allocator.Deallocate(blocks[i - 1]);
         }
-        ResetIfPossible(allocator);
+        ResetIfNeeded<Env>(allocator);
     }
     state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
 }
 
 // count 個を続けて確保し、確保と同じ順番（FIFO）で解放する。キュー的な使い方
 template <class Env>
@@ -113,13 +133,13 @@ void BM_Batch_FIFO(benchmark::State& state)
         }
         benchmark::DoNotOptimize(blocks.data());
         for (std::size_t i = 0; i < count; ++i)
         {
             allocator.Deallocate(blocks[i]);
         }
-        ResetIfPossible(allocator);
+        ResetIfNeeded<Env>(allocator);
     }
     state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
 }
 
 // ゲームらしいトレース（大きさも解放の順番もばらばら）を再生する
 template <class Env>
@@ -142,13 +162,13 @@ void BM_GameLikeTrace(benchmark::State& state)
             else
             {
                 allocator.Deallocate(slots[op.slot]);
             }
         }
         benchmark::DoNotOptimize(slots.data());
-        ResetIfPossible(allocator);
+        ResetIfNeeded<Env>(allocator);
     }
     state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
 }
 
 //------------------------------------------------------------------------------
 // 個別に登録して使うベンチマーク（共通マクロには含めない）
@@ -251,12 +271,80 @@ void BM_ListTraversal(benchmark::State& state)
         Node* next = node->next;
         allocator.Deallocate(node);
         node = next;
     }
 }
 
+//------------------------------------------------------------------------------
+// 1回ごとの時間（レイテンシ）の分布：ゲームらしいトレースを再生し、確保と解放の1回ごとの時間を記録して、
+// 中央値・99 パーセンタイル・99.9 パーセンタイル・最大値を報告する。
+// 時間は CPU のタイムスタンプカウンタ（rdtsc）で測り、起動時に測った周波数でナノ秒に直す。
+//------------------------------------------------------------------------------
+
+// タイムスタンプカウンタの 1 ナノ秒あたりのカウント数を、steady_clock と比べて求める
+inline double TscTicksPerNanosecond()
+{
+    static const double ticksPerNs = [] {
+        const auto start = std::chrono::steady_clock::now();
+        const std::uint64_t tscStart = __rdtsc();
+        while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(50))
+        {
+        }
+        const std::uint64_t tscEnd = __rdtsc();
+        const auto elapsed = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start);
+        return static_cast<double>(tscEnd - tscStart) / elapsed.count();
+    }();
+    return ticksPerNs;
+}
+
+template <class Env>
+void BM_TraceLatency(benchmark::State& state)
+{
+    static const std::vector<AllocationOp> trace = MakeGameLikeTrace();
+    const double ticksPerNs = TscTicksPerNanosecond();
+
+    Env env;
+    auto& allocator = env.Get();
+    std::vector<void*> slots(TraceDesc{}.maxLive, nullptr);
+    std::vector<std::uint32_t> ticks;
+    ticks.reserve(trace.size() * 8);
+
+    for (auto _ : state)
+    {
+        for (const AllocationOp& op : trace)
+        {
+            const std::uint64_t begin = __rdtsc();
+            if (op.kind == AllocationOp::Kind::Allocate)
+            {
+                slots[op.slot] = allocator.Allocate(op.size, kDefaultAlignment);
+            }
+            else
+            {
+                allocator.Deallocate(slots[op.slot]);
+            }
+            const std::uint64_t end = __rdtsc();
+            if (ticks.size() < ticks.capacity())
+            {
+                ticks.push_back(static_cast<std::uint32_t>(std::min<std::uint64_t>(end - begin, UINT32_MAX)));
+            }
+        }
+        ResetIfNeeded<Env>(allocator);
+    }
+
+    std::sort(ticks.begin(), ticks.end());
+    auto percentile = [&](double p) {
+        const auto index = static_cast<std::size_t>(p * static_cast<double>(ticks.size() - 1));
+        return static_cast<double>(ticks[index]) / ticksPerNs;
+    };
+    state.counters["p50_ns"] = percentile(0.50);
+    state.counters["p99_ns"] = percentile(0.99);
+    state.counters["p99.9_ns"] = percentile(0.999);
+    state.counters["max_ns"] = static_cast<double>(ticks.back()) / ticksPerNs;
+    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
+}
+
 } // namespace gmem::bench
 
 // 共通ベンチマークをまとめて登録する。
 // BENCHMARK_TEMPLATE は関数名をトークンとして連結するので、名前空間付きの名前を渡せない。
 // そこで using 宣言で関数名を持ち込んでから登録する。
 #define GMEM_ALLOCATOR_BENCHMARKS(Env)                                             \
```


1回の確保や解放は数十ナノ秒しかかからないので、時計の読み取りそのもののコストが問題になります。`std::chrono::steady_clock` は読むのに 20ns 前後かかるので、ここでは CPU の**タイムスタンプカウンタ**（`__rdtsc()`、1命令で読める）を使います。カウンタの値をナノ秒に直すための係数は、最初に一度だけ、`steady_clock` と比べて求めます。

報告する値は次のとおりです。

| 値 | 意味 |
|---|---|
| `p50_ns` | 中央値。半分の操作はこれより速い |
| `p99_ns` | 99 パーセンタイル。100 回に 1 回はこれより遅い |
| `p99.9_ns` | 99.9 パーセンタイル。1000 回に 1 回はこれより遅い |
| `max_ns` | 最大値 |

1フレームに1万回の確保と解放があれば、99.9 パーセンタイルの遅さは毎フレーム 10 回起きます。ゲームにとって大切なのは、この「まれだけれど毎フレーム起きる遅さ」です。

### TLSF のベンチマーク

**`Benchmarks/TlsfAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

using namespace gmem::literals;

namespace {

struct TlsfEnv
{
    TlsfEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Tlsf", .size = 64_MiB, .prefault = true});
        allocator = gmem::TlsfAllocator(*region);
    }

    gmem::TlsfAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::TlsfAllocator allocator;
};

// 比較用：第12章の First-Fit と Best-Fit（同じ条件の領域）
template <gmem::FitPolicy Policy>
struct FreeListCompareEnv
{
    FreeListCompareEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "FreeList", .size = 64_MiB, .prefault = true});
        allocator = gmem::FreeListAllocator(*region, Policy);
    }

    gmem::FreeListAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FreeListAllocator allocator;
};

using FirstFitCompareEnv = FreeListCompareEnv<gmem::FitPolicy::FirstFit>;
using BestFitCompareEnv = FreeListCompareEnv<gmem::FitPolicy::BestFit>;

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(TlsfEnv);

using gmem::bench::BM_TraceLatency;
using gmem::bench::MallocEnv;

// 1回ごとの時間の分布（最悪の場合の時間を比べる）
BENCHMARK_TEMPLATE(BM_TraceLatency, MallocEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, FirstFitCompareEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, BestFitCompareEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, TlsfEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
```


### ベンチマークの値がばらつく原因：P コアと E コア

TLSF のベンチマークを測っていたところ、`BM_AllocDealloc<TlsfEnv>` の値が、実行するたびに約 30ns と約 90ns の2つに分かれる、という現象に出会いました。同じプログラム、同じ引数でも、ある実行では 30ns、別の実行では 90ns になります。

これまでの章でも似たことがありました。[第6章](chapter06.md)の `BM_MallocFree` は、同じ実行の中で 22ns と 50ns に分かれ、変動係数が 40% にもなりました。第6章では、これを汎用アロケータのヒープの状態のせいだと考えました。しかし、TLSF の確保と解放は、内部の状態によって手順が変わらないはずです。

原因は CPU にありました。筆者の環境の Core i9-12900K は、**性能の高い P コア**（8 個、16 スレッド）と、**省電力の E コア**（8 個）を持つハイブリッド構成の CPU です。OS は、スレッドをどちらのコアでも動かします。ベンチマークのスレッドが E コアに載ると、同じ処理に 2〜3 倍の時間がかかるのです。

そこで、ベンチマークの `main` で、プロセスを**性能の高いコアだけ**で動かすようにしました。

**`Benchmarks/main.cpp`**（変更）

```diff
@@ -1,11 +1,16 @@
 #include "gmem/Config.h"
 
 #include <benchmark/benchmark.h>
 
+#include <Windows.h>
+
+#include <algorithm>
 #include <cstdio>
+#include <string>
+#include <vector>
 
 namespace {
 
 constexpr const char* BuildConfigName()
 {
 #if GMEM_CONFIG_RELEASE
@@ -14,24 +19,77 @@ constexpr const char* BuildConfigName()
     return "Profile";
 #else
     return "Debug";
 #endif
 }
 
+// 性能の高いコア（P コア）だけでプロセスを動かす。
+// P コアと E コアが混在する CPU では、スレッドがどちらで動くかで速さが 2〜3 倍変わり、
+// ベンチマークの値が実行ごとに大きくばらつく。性能の高いコアの集合に固定して、ばらつきを抑える。
+// 戻り値は、使うコアの説明（結果のコンテキストに記録する）。
+std::string PinToPerformanceCores()
+{
+    ULONG length = 0;
+    ::GetSystemCpuSetInformation(nullptr, 0, &length, ::GetCurrentProcess(), 0);
+    std::vector<std::byte> buffer(length);
+    auto* first = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*>(buffer.data());
+    if (!::GetSystemCpuSetInformation(first, length, &length, ::GetCurrentProcess(), 0))
+    {
+        return "all (GetSystemCpuSetInformation failed)";
+    }
+
+    // EfficiencyClass が大きいほど性能の高いコア
+    BYTE maxClass = 0;
+    BYTE minClass = 0xFF;
+    for (ULONG offset = 0; offset < length;)
+    {
+        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
+        if (info->Type == CpuSetInformation)
+        {
+            maxClass = std::max(maxClass, info->CpuSet.EfficiencyClass);
+            minClass = std::min(minClass, info->CpuSet.EfficiencyClass);
+        }
+        offset += info->Size;
+    }
+    if (maxClass == minClass)
+    {
+        return "all (homogeneous)"; // すべてのコアが同じ種類なら何もしない
+    }
+
+    std::vector<ULONG> ids;
+    for (ULONG offset = 0; offset < length;)
+    {
+        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
+        if (info->Type == CpuSetInformation && info->CpuSet.EfficiencyClass == maxClass)
+        {
+            ids.push_back(info->CpuSet.Id);
+        }
+        offset += info->Size;
+    }
+    if (!::SetProcessDefaultCpuSets(::GetCurrentProcess(), ids.data(), static_cast<ULONG>(ids.size())))
+    {
+        return "all (SetProcessDefaultCpuSets failed)";
+    }
+    // メインスレッドはすでに動いているので、スレッドにも同じ設定をする
+    ::SetThreadSelectedCpuSets(::GetCurrentThread(), ids.data(), static_cast<ULONG>(ids.size()));
+    return "performance cores (" + std::to_string(ids.size()) + " logical processors)";
+}
+
 } // namespace
 
 int main(int argc, char** argv)
 {
     benchmark::Initialize(&argc, argv);
     if (benchmark::ReportUnrecognizedArguments(argc, argv))
     {
         return 1;
     }
 
-    // 結果の先頭（コンテキスト）にビルド構成を記録する。JSON で保存したときにも残る
+    // 結果の先頭（コンテキスト）にビルド構成と使ったコアを記録する。JSON で保存したときにも残る
     benchmark::AddCustomContext("gmem_config", BuildConfigName());
+    benchmark::AddCustomContext("gmem_cpu_sets", PinToPerformanceCores());
 
 #if !GMEM_CONFIG_RELEASE
     std::fprintf(stderr, "警告: %s 構成で実行しています。ベンチマークは Release 構成で測ってください。\n",
                  BuildConfigName());
 #endif
 
```


`GetSystemCpuSetInformation` で、すべての論理プロセッサの情報を取得します。各プロセッサには `EfficiencyClass` という値があり、大きいほど性能の高いコアです。最大の `EfficiencyClass` を持つプロセッサだけを、`SetProcessDefaultCpuSets` でプロセスの既定のプロセッサにします。こうすると、後から作られるスレッド（第3部のマルチスレッドのベンチマークで使う）も P コアだけで動きます。すでに動いているメインスレッドには、`SetThreadSelectedCpuSets` で同じ設定をします。すべてのコアが同じ種類なら、何もしません。

効果は劇的でした。P コアに固定すると、`BM_AllocDealloc<MallocEnv>` は、どの大きさでも 23〜24ns、変動係数 2〜5% で安定しました。第6章で見た「22ns と 50ns に分かれる」現象は、ヒープの状態ではなく、**主にコアの種類の違い**だったのです。

> **これまでの章の測定値について。** 第2章から第12章のベンチマークの値は、コアを固定せずに測ったものです。同じ実行の中で比べた値の大小関係（「リニアアロケータは `malloc` より何倍速い」など）は概ね保たれていますが、絶対値、特に `malloc` の値には E コアで測った値が混ざっている可能性があります。すべてのアロケータを同じ条件で測り直した結果は、[第29章](chapter29.md)にまとめます。

ベンチマークの値がおかしいと感じたら、コードより先に**測定の環境**を疑う。これは、本書を通して最も大切な教訓の1つかもしれません。

### もう1つの落とし穴：毎回の `Reset`

P コアに固定した後も、`BM_AllocDealloc<TlsfEnv>` は約 30ns で、First-Fit（約 10ns）の 3 倍かかっていました。TLSF の確保と解放は、ビットマップの更新が少し増えるだけのはずなので、3 倍は多すぎます。

原因は、[第6章](chapter06.md)で作った共通ベンチマークにありました。共通ベンチマークは、アロケータが `Reset` を持っていれば、各繰り返しの最後に `Reset` を呼んでいました（`ResetIfPossible`）。これは、個別の解放でメモリが戻らないリニアアロケータのための仕組みでした。ところが TLSF も `Reset` を持っているので、毎回 `Reset` が呼ばれます。TLSF の `Reset` は、4KB あるリストの先頭の配列をすべて消すので、1回の確保と解放の組より何倍も重いのです。つまり、`BM_AllocDealloc<TlsfEnv>` は、ほとんど `Reset` の時間を測っていました。

そこで、毎回の `Reset` を**環境クラスが明示的に求めた場合だけ**行うように変えました。リニアアロケータとフレームアロケータの環境クラスは、`kResetEachIteration = true` を宣言します。共通ベンチマークのヘッダの変更は、上の `BM_TraceLatency` の追加と同じ差分に含まれています。

**`Benchmarks/LinearAllocatorBenchmarks.cpp`**（変更）

```diff
@@ -11,12 +11,14 @@ using namespace gmem::literals;
 namespace {
 
 // アリーナの領域を管理するリニアアロケータの環境。
 // ゲームらしいトレースの確保の合計（約 34MB）が余裕を持って収まる大きさにし、起動時にページに触れておく
 struct LinearEnv
 {
+    static constexpr bool kResetEachIteration = true; // 個別の解放ではメモリが戻らない
+
     LinearEnv()
     {
         (void)arena.Initialize({.reserveSize = 256_MiB});
         region = *arena.CreateRegion({.name = "Linear", .size = 128_MiB, .prefault = true});
         allocator = gmem::LinearAllocator(*region);
     }
```


**`Benchmarks/FrameAllocatorBenchmarks.cpp`**（変更）

```diff
@@ -14,12 +14,14 @@
 using namespace gmem::literals;
 
 namespace {
 
 struct DoubleBufferedEnv
 {
+    static constexpr bool kResetEachIteration = true; // 個別の解放ではメモリが戻らない
+
     DoubleBufferedEnv()
     {
         (void)arena.Initialize({.reserveSize = 64_MiB});
         region = *arena.CreateRegion({.name = "Frames", .size = 2 * 16_MiB, .prefault = true});
         allocator = gmem::FrameAllocator(*region, 2);
     }
```


「`Reset` を持っているなら呼んでよい」という判断は、`Reset` が安いアロケータしかなかった第6章の時点では正しく見えました。concept で「何ができるか」を判定するのは便利ですが、「それをしてよいか」「それが安いか」までは分かりません。測定の道具も、新しい使い方が増えるたびに見直す必要があります。

**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -48,12 +48,13 @@
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
+    <ClCompile Include="TlsfAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
   </ItemGroup>
   <ItemGroup>
```


### 結果

P コアに固定して測った結果です。

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="(Batch_LIFO|Batch_FIFO|GameLikeTrace|AllocDealloc)<(MallocEnv|TlsfEnv|FirstFitEnv|BestFitEnv)>(/64|/1000|)$" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

| ベンチマーク | `malloc` | First-Fit | Best-Fit | TLSF |
|---|---|---|---|---|
| `BM_AllocDealloc/64` | 22.6 ns | 8.9 ns | 8.7 ns | 12.9 ns |
| `BM_Batch_LIFO/1000` | 26.8 µs | 7.5 µs | 7.5 µs | 13.2 µs |
| `BM_Batch_FIFO/1000` | 26.7 µs | 8.9 µs | 8.9 µs | 13.0 µs |
| `BM_GameLikeTrace` | 2,567 µs | 1,680 µs | 9,648 µs | 1,627 µs |

1回ごとの時間の分布です（`BM_TraceLatency`、3回の中央値）。

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="TraceLatency" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

| アロケータ | p50 | p99 | p99.9 | 最大 |
|---|---|---|---|---|
| `malloc` | 35 ns | 156 ns | 1,306 ns | 142 µs |
| First-Fit | 17 ns | 51 ns | 464 ns | 114 µs |
| Best-Fit | 24 ns | 797 ns | 934 ns | 142 µs |
| **TLSF** | 20 ns | 50 ns | **94 ns** | 81 µs |

### 結果の読み方

**単純なパターンでは、TLSF は First-Fit より少し遅い。** 同じ大きさの確保と解放を繰り返すだけなら、First-Fit は約 9ns、TLSF は約 13ns でした。TLSF は、ブロックをリストに出し入れするたびに、リストの番号の計算とビットマップの更新を行います。First-Fit はポインタを付け替えるだけです。空きブロックが少なく、探索がすぐ終わる状況では、この固定の手間の分だけ TLSF が不利になります。

**ゲームらしいトレースでは、First-Fit と同等で `malloc` の約 1.6 倍速い。** 探索が O(1) なので、空きブロックが増えても遅くなりません。Best-Fit の約 6 倍の速さです。

**本当の差は、時間の分布の裾に現れる。** 99.9 パーセンタイルで、TLSF は 94ns、First-Fit は 464ns、Best-Fit は 934ns、`malloc` は 1,306ns でした。First-Fit は平均では TLSF と互角でも、ときどき長いリストをたどる確保が起き、その時間は TLSF の約 5 倍です。TLSF には長くなりうる処理がないので、1000 回に 1 回の遅い操作でも 100ns 未満に収まります。

**最大値は OS が支配する。** 最大値はどのアロケータでも数十〜百数十マイクロ秒でした。これはアロケータの処理ではなく、計測中に割り込みや他のスレッドへの切り替えが起きた時間です。最大値は1回の出来事で決まるので、アロケータの比較には 99 パーセンタイルや 99.9 パーセンタイルを使うのが適切です。

## 13.6 使いどころ

TLSF は、**ゲームの実行中に使う汎用のヒープ**として最適です。

| 場面 | 理由 |
|---|---|
| 大きさも寿命もばらばらなオブジェクト（他のアロケータが向かないもの全般） | どんな確保の順番でも、O(1) で、断片化しにくい |
| フレームの時間に厳しい処理の中での確保 | 最悪の場合の時間が短い |
| [第15章](chapter15.md)のサイズクラスアロケータの、大きなブロックの受け皿 | 小さなブロックはサイズクラス、大きなブロックは TLSF、と使い分ける |
| アセットのメモリ | 大きさがばらばらなテクスチャやメッシュを、断片化を抑えて管理する |

注意点もあります。

- **小さなブロックには管理情報の割合が大きい。** 1ブロックあたり 24 バイトのヘッダとフッタ、最小のブロックは 48 バイトです。16 バイトのオブジェクトを大量に確保するなら、プールやサイズクラスのほうが効率的です
- **断片化はゼロではない。** 結合と Good-Fit で断片化を抑えていますが、長時間の使用で断片化は少しずつ進みます。[第16章](chapter16.md)の再配置可能ヒープや、[第29章](chapter29.md)の長時間の評価も参考にしてください
- **スレッドセーフではない。** 複数のスレッドから使うには[第18章](chapter18.md)のロックで包みます

## まとめ

- TLSF は、空きブロックを大きさで 2 段階に分類したリストで管理し、空でないリストをビットマップで記録する
- 探し始めるリストを「要求以上が保証された境目」まで切り上げることで、リストの先頭を取るだけで十分な大きさのブロックが得られる（Good-Fit）。無駄は最大で約 1/16
- `std::countr_zero` のビット演算で、確保も解放も O(1) になる。ループが1つもない
- ブロックの形式を第12章と共有するために、内部用のヘッダに定義を移した
- 1回ごとの時間の分布を測るベンチマークを追加した。TLSF の 99.9 パーセンタイルは 94ns で、First-Fit の約 5 分の 1、`malloc` の約 14 分の 1 だった
- ベンチマークの値のばらつきの原因は、ハイブリッド CPU の P コアと E コアだった。ベンチマークは性能の高いコアに固定して測る
- 共通ベンチマークが毎回 `Reset` を呼んでいたため、`Reset` の重いアロケータを不当に遅く測っていた。毎回の `Reset` は、環境クラスが求めた場合だけにした
