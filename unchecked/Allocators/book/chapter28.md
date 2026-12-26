# 第28章 ゲームエンジンへの組み込み

[← 前章：メモリトラッキングとプロファイリング](chapter27.md) ｜ [目次へ戻る](README.md) ｜ [次章：総合ベンチマークと比較評価 →](chapter29.md)

ここまでで、十数種類のアロケータと、それを支える道具をそろえました。本章では、それらを 1 つのゲームエンジンに組み込みます。

作るのは、描画も入力もない「小さなエンジン」`MiniEngine` です。そのかわり、メモリの使い方は本物のゲームと同じ形をしています。

- 起動時に OS からアドレス空間を一度だけ予約し、サブシステムごとの領域に分ける
- パーティクル、描画コマンド、レベル、テクスチャのストリーミング、ECS のコンポーネントに、それぞれ違うアロケータを使う
- ジョブシステムで並列に処理する
- ゲームのループの中では、グローバルな `new` を一度も使わない

## 28.1 起動シーケンス：一括確保からアロケータ階層の構築まで

### プロジェクトの追加

サンプルは、ソリューションに新しいプロジェクトとして追加します。

**`Allocators.slnx`**（変更）

```diff
@@ -11,8 +11,11 @@
     <File Path="Directory.Build.targets" />
     <File Path="vcpkg-configuration.json" />
     <File Path="vcpkg.json" />
   </Folder>
   <Project Path="Allocators/Allocators.vcxproj" />
   <Project Path="Benchmarks/Benchmarks.vcxproj" />
+  <Folder Name="/Samples/">
+    <Project Path="Samples/MiniEngine/MiniEngine.vcxproj" />
+  </Folder>
   <Project Path="Tests/Tests.vcxproj" />
 </Solution>
```


**`Samples/MiniEngine/MiniEngine.vcxproj`**（新規）

```xml
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Debug|x64">
      <Configuration>Debug</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Profile|x64">
      <Configuration>Profile</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Release|x64">
      <Configuration>Release</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <VCProjectVersion>18.0</VCProjectVersion>
    <ProjectGuid>{AB01FA26-32B2-4CA9-ABB9-8EAA78ED8733}</ProjectGuid>
    <RootNamespace>MiniEngine</RootNamespace>
    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>Application</ConfigurationType>
    <PlatformToolset>v145</PlatformToolset>
    <CharacterSet>Unicode</CharacterSet>
    <UseDebugLibraries Condition="'$(Configuration)' == 'Debug'">true</UseDebugLibraries>
    <UseDebugLibraries Condition="'$(Configuration)' != 'Debug'">false</UseDebugLibraries>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <ImportGroup Label="PropertySheets">
    <Import Project="$(UserRootDir)\Microsoft.Cpp.$(Platform).user.props" Condition="exists('$(UserRootDir)\Microsoft.Cpp.$(Platform).user.props')" Label="LocalAppDataPlatform" />
    <Import Project="..\..\Build\Common.props" />
  </ImportGroup>
  <ItemDefinitionGroup>
    <Link>
      <SubSystem>Console</SubSystem>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClCompile Include="EngineMemory.cpp" />
    <ClCompile Include="LevelLoader.cpp" />
    <ClCompile Include="main.cpp" />
    <ClCompile Include="ParticleSystem.cpp" />
    <ClCompile Include="RenderQueue.cpp" />
    <ClCompile Include="TextureStreamer.cpp" />
  </ItemGroup>
  <ItemGroup>
    <ClInclude Include="ComponentArray.h" />
    <ClInclude Include="EngineMemory.h" />
    <ClInclude Include="LevelLoader.h" />
    <ClInclude Include="ParticleSystem.h" />
    <ClInclude Include="RenderQueue.h" />
    <ClInclude Include="TextureStreamer.h" />
  </ItemGroup>
  <ItemGroup>
    <ProjectReference Include="..\..\Allocators\Allocators.vcxproj">
      <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
    </ProjectReference>
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
```


### メモリの構成

**`Samples/MiniEngine/EngineMemory.h`**（新規）

```cpp
#pragma once

// 第28章 エンジンのメモリの構成。起動時に一度だけ OS からアドレス空間を予約し、
// サブシステムごとの領域に分け、それぞれに合ったアロケータを作る。

#include "gmem/FrameAllocationMonitor.h"
#include "gmem/FrameAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/MemoryTracking.h"
#include "gmem/PerWorkerAllocators.h"
#include "gmem/PoolAllocator.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StackAllocator.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>

namespace mini {

using namespace gmem::literals;

// 汎用ヒープ：どのスレッドからも使える TLSF。Debug と Profile では使用量を数える
using GeneralHeap = gmem::TrackedAllocator<gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock>>;

// 予算の一覧。実際のゲームでは、プラットフォームごとの設定ファイルから読む
struct EngineMemoryConfig
{
    std::uint32_t workerCount = 4;
    std::size_t mainFrameBytes = 4_MiB;      // メインスレッドのフレームアロケータ（1 フレーム分）
    std::size_t workerFrameBytes = 2_MiB;    // ワーカーごとのフレームアロケータ（1 フレーム分）
    std::size_t levelBytes = 64_MiB;         // レベルのデータ（スタック）
    std::size_t particleBytes = 8_MiB;       // パーティクル（プール）
    std::size_t streamingBytes = 96_MiB;     // テクスチャのストリーミング（再配置可能ヒープ）
    std::uint32_t streamingHandles = 4096;
    std::size_t componentBytes = 32_MiB;     // ECS のコンポーネント（16KB のチャンクのプール）
    std::size_t generalBytes = 32_MiB;       // 汎用ヒープ（TLSF）
};

inline constexpr std::size_t kComponentChunkSize = 16_KiB;

class EngineMemory
{
public:
    EngineMemory() noexcept = default;
    ~EngineMemory();

    EngineMemory(const EngineMemory&) = delete;
    EngineMemory& operator=(const EngineMemory&) = delete;

    // 起動シーケンス：予約 → 領域 → アロケータ → 計測の順に作る。失敗したら false
    bool Initialize(const EngineMemoryConfig& config) noexcept;

    // 作ったのと逆の順番で壊す
    void Shutdown() noexcept;

    // フレームの始まりと終わり（メインスレッドから呼ぶ）
    void BeginFrame() noexcept;
    void EndFrame() noexcept;

    [[nodiscard]] gmem::FrameAllocator& MainFrame() noexcept
    {
        return *m_mainFrame;
    }

    [[nodiscard]] gmem::PerWorkerFrameAllocator& WorkerFrames() noexcept
    {
        return *m_workerFrames;
    }

    [[nodiscard]] gmem::StackAllocator& Level() noexcept
    {
        return *m_level;
    }

    [[nodiscard]] gmem::ArenaRegion& ParticleRegion() noexcept
    {
        return *m_particleRegion;
    }

    [[nodiscard]] gmem::RelocatableHeap& Streaming() noexcept
    {
        return *m_streaming;
    }

    [[nodiscard]] gmem::PoolAllocator& ComponentChunks() noexcept
    {
        return *m_componentChunks;
    }

    [[nodiscard]] GeneralHeap& General() noexcept
    {
        return *m_general;
    }

    [[nodiscard]] gmem::MemoryNode& Root() noexcept
    {
        return m_root;
    }

    [[nodiscard]] gmem::FrameAllocationMonitor& Monitor() noexcept
    {
        return m_monitor;
    }

    // 領域ごとの予算と使用量、汎用ヒープのツリー、タグ、フレームごとの確保回数を書き出す
    void DumpReport(std::FILE* out) const;

private:
    EngineMemoryConfig m_config;
    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_particleRegion = nullptr;

    std::optional<gmem::FrameAllocator> m_mainFrame;
    std::optional<gmem::PerWorkerFrameAllocator> m_workerFrames;
    std::optional<gmem::StackAllocator> m_level;
    std::optional<gmem::RelocatableHeap> m_streaming;
    std::optional<gmem::PoolAllocator> m_componentChunks;

    gmem::MemoryNode m_root{"Engine"};
    gmem::MemoryNode m_generalNode{"General", &m_root};
    std::optional<GeneralHeap> m_general;

    gmem::FrameAllocationMonitor m_monitor;
};

} // namespace mini
```


**`Samples/MiniEngine/EngineMemory.cpp`**（新規）

```cpp
#include "EngineMemory.h"

#include <format>
#include <string>

namespace mini {

namespace {

std::string Megabytes(std::size_t bytes)
{
    return std::format("{:.2f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

} // namespace

EngineMemory::~EngineMemory()
{
    Shutdown();
}

bool EngineMemory::Initialize(const EngineMemoryConfig& config) noexcept
{
    m_config = config;

    // 1. アドレス空間を一度だけ予約する。領域の合計に、ガードページと切り上げの余裕を足す
    const std::size_t frameRegionBytes = config.mainFrameBytes * 2;
    const std::size_t workerRegionBytes = config.workerFrameBytes * config.workerCount * 2;
    const std::size_t total = frameRegionBytes + workerRegionBytes + config.levelBytes + config.particleBytes +
                              config.streamingBytes + config.componentBytes + config.generalBytes;
    if (!m_arena.Initialize({.reserveSize = total + 16_MiB}))
    {
        return false;
    }

    // 2. サブシステムごとの領域を切り出す。毎フレーム使う領域は、起動時に全部コミットして、
    //    ページフォールトをゲームの最中に起こさない（prefault）
    using gmem::CommitPolicy;
    auto mainFrameRegion = m_arena.CreateRegion({.name = "MainFrame", .size = frameRegionBytes, .prefault = true});
    auto workerRegion = m_arena.CreateRegion({.name = "WorkerFrames", .size = workerRegionBytes, .prefault = true});
    auto levelRegion = m_arena.CreateRegion(
        {.name = "Level", .size = config.levelBytes, .commitPolicy = CommitPolicy::OnDemand, .commitGranularity = 1_MiB});
    auto particleRegion = m_arena.CreateRegion({.name = "Particles", .size = config.particleBytes, .prefault = true});
    auto streamingRegion = m_arena.CreateRegion({.name = "Streaming", .size = config.streamingBytes});
    auto componentRegion = m_arena.CreateRegion({.name = "Components",
                                                 .size = config.componentBytes,
                                                 .commitPolicy = CommitPolicy::OnDemand,
                                                 .commitGranularity = 256_KiB});
    auto generalRegion = m_arena.CreateRegion({.name = "General", .size = config.generalBytes, .prefault = true});
    if (!mainFrameRegion || !workerRegion || !levelRegion || !particleRegion || !streamingRegion || !componentRegion ||
        !generalRegion)
    {
        m_arena.Shutdown();
        return false;
    }

    // 3. 領域ごとに、使い方に合ったアロケータを作る
    m_mainFrame.emplace(**mainFrameRegion, 2);
    m_workerFrames.emplace(**workerRegion, config.workerCount, 2);
    m_level.emplace(**levelRegion);
    m_particleRegion = *particleRegion; // パーティクルのプールは ParticleSystem が持つ
    m_streaming.emplace(**streamingRegion, config.streamingHandles);
    m_componentChunks.emplace(**componentRegion, kComponentChunkSize, gmem::kCacheLineSize);
    m_general.emplace(m_generalNode, **generalRegion);

    // 4. 計測：汎用ヒープとグローバルな new の、フレームごとの確保回数を見張る
    m_monitor.Watch(m_generalNode, 256);
    m_monitor.WatchGlobalNew(0);
    return true;
}

void EngineMemory::Shutdown() noexcept
{
    if (!m_arena.IsInitialized())
    {
        return;
    }
    // 作ったのと逆の順番で壊す。最後にアリーナが、予約したアドレス空間をまとめて OS に返す
    m_general.reset();
    m_componentChunks.reset();
    m_streaming.reset();
    m_particleRegion = nullptr;
    m_level.reset();
    m_workerFrames.reset();
    m_mainFrame.reset();
    m_arena.Shutdown();
}

void EngineMemory::BeginFrame() noexcept
{
    m_mainFrame->BeginFrame();
    m_workerFrames->BeginFrame();
}

void EngineMemory::EndFrame() noexcept
{
    m_root.CheckBudgets();
    m_monitor.EndFrame();
}

void EngineMemory::DumpReport(std::FILE* out) const
{
    std::fputs("=== 領域（予算・コミット済み） ===\n", out);
    std::fputs(std::format("{:<14}{:>12}{:>12}\n", "Region", "Budget", "Committed").c_str(), out);
    for (const gmem::ArenaRegion& region : m_arena.Regions())
    {
        std::fputs(std::format("{:<14}{:>12}{:>12}\n", region.Name(), Megabytes(region.Size()),
                               Megabytes(region.CommittedSize()))
                       .c_str(),
                   out);
    }

    std::fputs("\n=== アロケータの使用量 ===\n", out);
    std::fputs(std::format("{:<14}{:>14}{:>14}\n", "Allocator", "Peak", "Capacity").c_str(), out);
    auto row = [out](std::string_view name, std::size_t peak, std::size_t capacity) {
        std::fputs(std::format("{:<14}{:>14}{:>14}\n", name, Megabytes(peak), Megabytes(capacity)).c_str(), out);
    };
    row("MainFrame", m_mainFrame->PeakPerFrame(), m_mainFrame->CapacityPerFrame());
    row("WorkerFrame", m_workerFrames->PeakPerFrame(), m_config.workerFrameBytes);
    row("Level", m_level->PeakUsed(), m_level->Capacity());
    row("Streaming*", m_streaming->UsedBytes(), m_streaming->Capacity()); // 再配置可能ヒープはピークを記録しない
    row("Components", m_componentChunks->PeakUsedBlocks() * kComponentChunkSize,
        m_componentChunks->BlockCount() * kComponentChunkSize);
    std::fputs("* Streaming は、ピークではなく今の使用量（死んだブロックを含む）\n", out);

    std::fputs("\n=== 汎用ヒープ（MemoryNode のツリー） ===\n", out);
    gmem::DumpMemoryTree(m_root, out);
    std::fputs("\n=== タグごと ===\n", out);
    gmem::DumpTagBreakdown(m_root, out);
    std::fputs("\n=== フレームごとの確保回数（直近 128 フレーム） ===\n", out);
    m_monitor.Dump(out);
}

} // namespace mini
```


`EngineMemory::Initialize` が起動シーケンスです。順番に意味があります。

1. **予算を集める**：`EngineMemoryConfig` にサブシステムごとの予算を並べます。実際のゲームでは、プラットフォーム（PC、各コンソール）ごとの設定ファイルから読みます。予算がコードの 1 か所にまとまっていることが大事です。予算の会議で「パーティクルを 2MB 減らして、ストリーミングに回す」と決まったら、1 行の変更で済みます
2. **一度だけ予約する**：予算の合計に、ガードページと切り上げの余裕を足した大きさを、[第5章](chapter05.md)の `MemoryArena` で予約します。ゲームが OS にメモリを求めるのは、ここだけです
3. **領域を切り出す**：サブシステムごとに名前付きの領域を作ります。コミットの方針は、使い方で決めます
4. **アロケータを作る**：領域ごとに、使い方に合ったアロケータを作ります
5. **計測を始める**：[第27章](chapter27.md)のノードと、フレームごとの確保回数の見張りを設定します

| 領域 | 予算 | コミット | アロケータ | 理由 |
|---|---|---|---|---|
| MainFrame | 4MB × 2 | 起動時、prefault | `FrameAllocator`（第10章） | 毎フレーム使い切って捨てる |
| WorkerFrames | 2MB × 4 × 2 | 起動時、prefault | `PerWorkerFrameAllocator`（第22章） | ワーカーごとにロックなしで使う |
| Level | 64MB | 必要に応じて | `StackAllocator`（第8章） | ロード順に積み、まとめて捨てる |
| Particles | 8MB | 起動時、prefault | `TypedPool`（第11章） | 同じ大きさのものが大量に出入りする |
| Streaming | 96MB | 起動時 | `RelocatableHeap`（第16章） | 大きさばらばら、順番も予測できない |
| Components | 32MB | 必要に応じて | `PoolAllocator`（16KB のチャンク） | 型ごとの配列を、チャンク単位で伸ばす |
| General | 32MB | 起動時、prefault | TLSF + ロック + 計測 | そのほかのすべて |

毎フレーム使う領域は、起動時に全部コミットし、さらに `prefault` で全ページに触れておきます。[第5章](chapter05.md)で見たとおり、コミットしたばかりのページに最初に触れると、ページフォールトが起きて数 µs かかります。それをゲームの最中に起こさないためです。

一方、レベルとコンポーネントは、最大の予算が大きいわりに、普段は一部しか使いません。必要に応じてコミットすれば、物理メモリを無駄にしません。実行結果（後述）では、Level は予算 64MB のうち 15MB、Components は 32MB のうち 0.75MB だけがコミットされていました。

### 終了の順番

`Shutdown` は、作ったのと**逆の順番**で壊します。アロケータは領域のメモリを指しているので、領域（アリーナ）より先に壊さなければなりません。`std::optional` で持っているのは、この順番を明示的に制御するためです。最後に `MemoryArena::Shutdown` が、予約したアドレス空間をまとめて OS に返します。

> **実務の話**　出荷するゲームでは、終了のときにメモリを個別に解放せず、プロセスの終了に任せることも多いです（終了が速くなります）。それでも、開発中のビルドでは、きちんと逆の順番で解放し、汎用ヒープに残ったブロック（リーク）を報告するようにしておきます。`main.cpp` の最後で、汎用ヒープの生きているブロックが 0 でなければ、終了コード 1 を返しているのはそのためです。

## 28.2 アロケータの選び方：判断フローチャートと早見表

### 判断フローチャート

新しいデータの置き場所を決めるときは、次の順に質問します。

```mermaid
flowchart TD
    Q1{寿命は<br/>1フレーム以内?}
    Q1 -- はい --> Q1a{複数のスレッドで<br/>書く?}
    Q1a -- はい --> A1[ワーカーごとのフレームアロケータ<br/>第22章]
    Q1a -- いいえ --> A2[フレームアロケータ<br/>第10章]
    Q1 -- いいえ --> Q2{まとめて捨てられる?<br/>レベル・ロード単位}
    Q2 -- はい --> Q2a{捨てる順番は<br/>作った順の逆?}
    Q2a -- はい --> A3[スタックアロケータ<br/>第8章 / 第9章]
    Q2a -- いいえ --> A4[リニアアロケータを<br/>レベルごとに用意<br/>第7章]
    Q2 -- いいえ --> Q3{大きさは<br/>すべて同じ?}
    Q3 -- はい --> Q3a{複数のスレッドで<br/>確保・解放する?}
    Q3a -- はい --> A5[スレッドキャッシュ付きプール<br/>第21章 / ロックフリープール 第20章]
    Q3a -- いいえ --> A6[プールアロケータ<br/>第11章]
    Q3 -- いいえ --> Q4{長時間、大きさの<br/>ばらばらな確保と解放が続く?}
    Q4 -- はい --> Q4a{ハンドルで<br/>参照できる?}
    Q4a -- はい --> A7[再配置可能ヒープ<br/>第16章]
    Q4a -- いいえ --> A8[TLSF / バディ<br/>第13章 / 第14章]
    Q4 -- いいえ --> A9[汎用ヒープ<br/>TLSF + サイズクラス<br/>第13章 / 第15章]
```

質問の順番は、**速くて断片化しないアロケータから**並べています。上の質問で「はい」になるデータほど、管理が簡単で、速く、断片化しません。汎用ヒープは最後の手段です。

### 早見表

| データの例 | 寿命 | 大きさ | スレッド | アロケータ |
|---|---|---|---|---|
| 描画コマンド、可視判定の結果 | 1 フレーム | ばらばら | 複数 | ワーカーごとのフレームアロケータ |
| 文字列の整形、一時的な配列 | 関数の中 | ばらばら | 1 | スコープ付きのリニア（`LinearScope`）、`ScopeStack` |
| レベルのジオメトリ、ナビメッシュ | レベル | ばらばら | 1（ロード時） | スタック |
| パーティクル、弾、ダメージ表示 | 数フレーム〜数秒 | 同じ | 1 | プール |
| ネットワークのパケット、ジョブ | 短い | 同じ | 複数 | スレッドキャッシュ付きプール |
| テクスチャ、音声のバッファ | 不定 | 大きくばらばら | 1 | 再配置可能ヒープ、バディ |
| GPU のメモリのブロック | 不定 | 2 のべき乗に近い | 1 | バディ（オフセットだけ管理） |
| エンティティのコンポーネント | 不定 | 型ごとに同じ | 1 | 型ごとの配列 + チャンクのプール |
| スクリプト、UI、そのほか | 不定 | ばらばら | 複数 | 汎用ヒープ（TLSF + ロック、サイズクラス） |

## 28.3 ケーススタディ

### パーティクルシステム（プール）

**`Samples/MiniEngine/ParticleSystem.h`**（新規）

```cpp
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
```


**`Samples/MiniEngine/ParticleSystem.cpp`**（新規）

```cpp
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
```


パーティクルは、毎フレーム数千個が生まれ、数秒で消えます。大きさはすべて同じです。プールアロケータの典型的な用途です。

- 生まれるのも消えるのも O(1)。何時間遊んでも断片化しない
- 上限がはっきりしている。8MB の領域に 262,144 個（1 個 32 バイト）
- **上限に達したら、落ちずに出さない**。`Emit` は、プールが一杯なら、出せなかった数を数えて戻ります。パーティクルが少し減っても、ゲームは続けられます。予算を超えたときに「何をあきらめるか」を、サブシステムごとに決めておくのが大事です

生きているパーティクルの一覧（ポインタの配列）は、汎用ヒープから起動時に一度だけ確保します。動かす処理はワーカーで並列に行い、寿命が尽きたものをプールに返すのはメインスレッドで行います。プールはスレッドセーフではないので、確保と解放は 1 つのスレッドに限ります。

> **実務の話**　本格的なパーティクルシステムでは、パーティクルを 1 個ずつプールから確保せず、エミッタごとに「位置の配列」「速度の配列」のように、構造体の配列ではなく配列の構造体（SoA）で持ち、SIMD で処理します。その場合も、エミッタ（または配列のチャンク）をプールで管理する考え方は同じです。

### 描画コマンド生成（フレームアロケータ + ジョブ）

**`Samples/MiniEngine/RenderQueue.h`**（新規）

```cpp
#pragma once

// 第28章 ケーススタディ：描画コマンドの生成（フレームアロケータ + ジョブ）
//   描画コマンドは、毎フレーム作って、GPU に渡したら捨てる。数は毎フレーム変わる。
//   → ワーカーごとのフレームアロケータに並列に書き、メインスレッドのフレームアロケータでまとめる。
//     解放のコードは1行もない。フレームが進むと、まとめて捨てられる。

#include "gmem/FrameAllocator.h"
#include "gmem/JobSystem.h"
#include "gmem/PerWorkerAllocators.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace mini {

// レベルに置かれた物（LevelLoader がレベルのスタックに作る）
struct SceneObject
{
    float position[3];
    float radius;
    std::uint32_t meshId;
    std::uint32_t materialId;
};

struct RenderCommand
{
    std::uint64_t sortKey; // マテリアル → メッシュ → 距離の順に並べるためのキー
    std::uint32_t objectIndex;
    std::uint32_t meshId;
};

struct Camera
{
    float position[3];
    float viewDistance;
};

// 見える物の描画コマンドを作り、並べ替えて返す。
// 返す配列は mainFrame から確保するので、次に同じバッファが使い回されるまで（2 フレーム）有効
[[nodiscard]] std::span<RenderCommand> BuildRenderQueue(std::span<const SceneObject> objects, const Camera& camera,
                                                        gmem::JobSystem& jobs,
                                                        gmem::PerWorkerFrameAllocator& workerFrames,
                                                        gmem::FrameAllocator& mainFrame) noexcept;

} // namespace mini
```


**`Samples/MiniEngine/RenderQueue.cpp`**（新規）

```cpp
#include "RenderQueue.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace mini {

namespace {

// 1 つのジョブが作ったコマンドの範囲
struct JobOutput
{
    RenderCommand* commands = nullptr;
    std::size_t count = 0;
};

constexpr std::size_t kObjectsPerJob = 512;

} // namespace

std::span<RenderCommand> BuildRenderQueue(std::span<const SceneObject> objects, const Camera& camera,
                                          gmem::JobSystem& jobs, gmem::PerWorkerFrameAllocator& workerFrames,
                                          gmem::FrameAllocator& mainFrame) noexcept
{
    // ジョブごとの出力の置き場所も、フレームアロケータから確保する
    const std::size_t jobCount = (objects.size() + kObjectsPerJob - 1) / kObjectsPerJob;
    auto* outputs = static_cast<JobOutput*>(mainFrame.Allocate(sizeof(JobOutput) * jobCount, alignof(JobOutput)));
    if (outputs == nullptr)
    {
        return {};
    }
    std::uninitialized_value_construct_n(outputs, jobCount);

    // 1. 並列：見える物を選び、そのワーカーのフレームアロケータにコマンドを書く。
    //    ワーカーごとのアロケータなので、ロックもアトミックな操作もいらない
    jobs.ParallelFor(objects.size(), kObjectsPerJob, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
        gmem::FrameAllocator& frame = workerFrames.ForWorker(worker);
        // 最大で end - begin 個。先に最大の数で確保し、使わなかった分は捨てる（フレームの終わりに消える）
        auto* commands = static_cast<RenderCommand*>(
            frame.Allocate(sizeof(RenderCommand) * (end - begin), alignof(RenderCommand)));
        if (commands == nullptr)
        {
            return; // 予算を超えた：このジョブの分は描かない
        }
        std::size_t count = 0;
        for (std::size_t i = begin; i < end; ++i)
        {
            const SceneObject& object = objects[i];
            float distanceSquared = 0.0f;
            for (int axis = 0; axis < 3; ++axis)
            {
                const float d = object.position[axis] - camera.position[axis];
                distanceSquared += d * d;
            }
            const float limit = camera.viewDistance + object.radius;
            if (distanceSquared > limit * limit)
            {
                continue; // 遠すぎる
            }
            const auto depth = static_cast<std::uint64_t>(std::min(distanceSquared, 65535.0f));
            commands[count++] = RenderCommand{
                (std::uint64_t{object.materialId} << 48) | (std::uint64_t{object.meshId & 0xFFFFFF} << 24) | depth,
                static_cast<std::uint32_t>(i), object.meshId};
        }
        outputs[begin / kObjectsPerJob] = JobOutput{commands, count};
    });

    // 2. メインスレッド：ジョブの出力を 1 つの配列にまとめ、キーで並べ替える
    std::size_t total = 0;
    for (std::size_t j = 0; j < jobCount; ++j)
    {
        total += outputs[j].count;
    }
    auto* merged = static_cast<RenderCommand*>(mainFrame.Allocate(sizeof(RenderCommand) * total, alignof(RenderCommand)));
    if (merged == nullptr)
    {
        return {};
    }
    std::size_t offset = 0;
    for (std::size_t j = 0; j < jobCount; ++j)
    {
        if (outputs[j].count != 0)
        {
            std::memcpy(merged + offset, outputs[j].commands, sizeof(RenderCommand) * outputs[j].count);
            offset += outputs[j].count;
        }
    }
    // std::sort は追加のメモリを確保しない（std::stable_sort は確保することがある）
    std::sort(merged, merged + total, [](const RenderCommand& a, const RenderCommand& b) { return a.sortKey < b.sortKey; });
    return {merged, total};
}

} // namespace mini
```


描画コマンドは、毎フレーム作って GPU に渡したら捨てます。[第22章](chapter22.md)の形そのままです。

1. ジョブごとの出力の置き場所を、メインスレッドのフレームアロケータから確保する
2. 各ジョブは、見える物を選び、**自分のワーカーの**フレームアロケータにコマンドを書く。ロックもアトミックな操作もいらない
3. メインスレッドで、ジョブの出力を 1 つの配列にまとめ、並べ替える

コマンドの数は前もって分からないので、ジョブは「最大の数」で確保し、実際に使った数だけを記録します。余った分は無駄になりますが、フレームの終わりにまとめて消えるので、気にする必要はありません。フレームアロケータでは、**多めに確保して一部を捨てる**ほうが、正確な数を数えてから確保するよりも、たいてい速くて簡単です。

`std::sort` は追加のメモリを確保しません。`std::stable_sort` は一時的なバッファを確保することがあるので、ループの中では使い方に注意します。

### レベルロードとアンロード（スタック）

**`Samples/MiniEngine/LevelLoader.h`**（新規）

```cpp
#pragma once

// 第28章 ケーススタディ：レベルのロードとアンロード（スタック）
//   レベルのデータは、ロードのときにまとめて作り、アンロードのときにまとめて捨てる。
//   寿命の短いデータほど後から作る（常駐データ → レベル → サブレベル）。
//   → スタックアロケータが最適：アンロードはマーカーまで巻き戻すだけで O(1)、断片化しない。

#include "RenderQueue.h"

#include "gmem/StackAllocator.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace mini {

struct LevelData
{
    std::uint32_t levelId = 0;
    std::span<SceneObject> objects;
    std::span<std::byte> navMesh;   // AI の経路探索用のデータ（ここでは中身のないバイト列）
    std::span<std::byte> collision; // 衝突判定用のデータ
};

class LevelLoader
{
public:
    explicit LevelLoader(gmem::StackAllocator& stack) noexcept : m_stack(stack) {}

    // 常駐データ（ゲームの最初から最後まで使うもの）を、スタックの一番下に作る。最初に 1 回だけ呼ぶ
    bool LoadPersistent(std::size_t bytes) noexcept;

    // レベルをロードする。今のレベルがあれば、先にアンロードする
    [[nodiscard]] const LevelData* Load(std::uint32_t levelId, std::size_t objectCount) noexcept;

    // 今のレベルをアンロードする：常駐データの直後まで巻き戻すだけ
    void Unload() noexcept;

    [[nodiscard]] const LevelData* Current() const noexcept
    {
        return m_loaded ? &m_level : nullptr;
    }

    [[nodiscard]] std::uint32_t LoadCount() const noexcept
    {
        return m_loadCount;
    }

private:
    gmem::StackAllocator& m_stack;
    gmem::StackAllocator::Marker m_levelMarker{}; // 常駐データの直後
    LevelData m_level;
    bool m_loaded = false;
    std::uint32_t m_loadCount = 0;
};

} // namespace mini
```


**`Samples/MiniEngine/LevelLoader.cpp`**（新規）

```cpp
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
```


レベルのデータは寿命が入れ子になっています。

```text
[常駐データ（8MB）][レベル 1 のデータ ......][（サブレベル）]
                   ↑ m_levelMarker             ↑ 一番上
```

`LoadPersistent` で常駐データ（UI のフォント、プレイヤーのデータなど）を一番下に積み、その直後のマーカーを覚えます。レベルのロードは、その上に積むだけです。アンロードは、マーカーまで巻き戻すだけで、レベルのすべてのデータが O(1) で消えます。

ロードの途中で予算を超えたら、途中まで作ったものもマーカーまで巻き戻してまとめて捨てます。個別に解放する処理を書く必要がありません。

レベルのデータには、デストラクタを持たない型だけを置いています。デストラクタが必要な物を置くときは、[第25章](chapter25.md)の `ScopeStack` を使えば、巻き戻すときにデストラクタも逆順に呼ばれます。

### アセットストリーミング（再配置可能ヒープ + 少しずつのデフラグ）

**`Samples/MiniEngine/TextureStreamer.h`**（新規）

```cpp
#pragma once

// 第28章 ケーススタディ：アセットのストリーミング（再配置可能ヒープ + 少しずつのデフラグ）
//   テクスチャは、カメラが近づくと読み込み、離れると捨てる。大きさはばらばら（64KB〜4MB）で、
//   読み込みと破棄の順番も予測できない。何時間も遊ぶと、普通のヒープは断片化する。
//   → ハンドルで参照する再配置可能ヒープ（第16章）に置き、毎フレーム少しずつ詰め直す。
//     空きが足りなければ、一番長く使っていないテクスチャを追い出す（LRU）。

#include "gmem/RelocatableHeap.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mini {

class TextureStreamer
{
public:
    static constexpr std::uint32_t kTextureCount = 512; // ゲームの中のテクスチャの種類

    explicit TextureStreamer(gmem::RelocatableHeap& heap) noexcept : m_heap(heap) {}

    // このフレームで textureId が必要になった。読み込まれていなければ読み込む。
    // 空きがなければ、古いものを追い出してから読み込む。読み込めなければ false（低解像度の代わりを使う）
    bool Request(std::uint32_t textureId, std::uint64_t frame) noexcept;

    // 毎フレームの終わりに呼ぶ。
    //   1. maxIdleFrames フレーム以上使っていないテクスチャを捨てる（カメラから離れた）
    //   2. 最大 maxDefragBytes だけブロックを動かして、捨てた跡の隙間を少しずつ詰める
    void Update(std::uint64_t frame, std::uint64_t maxIdleFrames, std::size_t maxDefragBytes) noexcept;

    // テクスチャのデータ（描画のときに使う。次の Update まで有効）
    [[nodiscard]] const void* Data(std::uint32_t textureId) const noexcept;

    [[nodiscard]] static std::size_t TextureSize(std::uint32_t textureId) noexcept;

    struct Stats
    {
        std::uint64_t loads = 0;
        std::uint64_t evictions = 0;  // 空きが足りずに、使用中に近いものを追い出した回数
        std::uint64_t releases = 0;   // 使わなくなったので捨てた回数
        std::uint64_t failures = 0;
        std::uint64_t bytesMoved = 0;  // 少しずつのデフラグで動かしたバイト数
        std::uint64_t fullDefrags = 0; // 全体を詰め直した回数（少ないほどよい）
        std::uint32_t resident = 0;
    };

    [[nodiscard]] const Stats& GetStats() const noexcept
    {
        return m_stats;
    }

private:
    bool EvictOldest(std::uint64_t frame) noexcept;

    struct Entry
    {
        gmem::HeapHandle handle;
        std::uint64_t lastUsedFrame = 0;
    };

    gmem::RelocatableHeap& m_heap;
    std::array<Entry, kTextureCount> m_entries{};
    Stats m_stats;
};

} // namespace mini
```


**`Samples/MiniEngine/TextureStreamer.cpp`**（新規）

```cpp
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
```


テクスチャは、カメラが近づくと読み込み、離れると捨てます。大きさは 64KB〜4MB とばらばらで、順番も予測できません。普通のヒープでは、何時間も遊ぶうちに断片化し、「空きの合計は 30MB あるのに、4MB のテクスチャが入らない」という状態になります。

そこで、[第16章](chapter16.md)の再配置可能ヒープに置きます。テクスチャはハンドルで参照するので、ヒープの中で動かしても問題ありません。

- 毎フレーム、120 フレーム以上使っていないテクスチャを捨てる（死んだ印を付けるだけ）
- 毎フレーム、最大 512KB だけ動かして、捨てた跡の隙間を少しずつ詰める
- それでも末尾に空きがなければ、一番長く使っていないものを追い出し（LRU）、全体を詰め直す

実行結果では、3600 フレームの間に、読み込みが 861 回、捨てたのが 765 回でした。少しずつ詰め直した量は合計 5.1GB、1 フレームあたり 1.4MB です。上限の 512KB を超えているのは、ブロックの途中では止められず、4MB のテクスチャは一度に動かすからです。1.4MB の `memmove` は約 0.1ms です。

一方、**全体の詰め直しが 24 回**起きました。調べると、すべて、カメラが端から始点へ戻る（1200 フレームごとの）直後のフレームでした。カメラが瞬間移動すると、必要なテクスチャが一度に入れ替わります。古いテクスチャは、まだ 120 フレームの猶予の中なので捨てられず、新しいテクスチャの空きが足りなくなって、全体の詰め直し（約 5〜13ms）が起きていました。最大のフレーム時間 14ms は、これです。

これは、実際のゲームでもよく起きる問題です。カットシーンやファストトラベルでカメラが飛ぶとき、ストリーミングは最悪の状況になります。対策は、次のようなものです。

- 瞬間移動を**前もって知らせる**（ロード画面、暗転）。その間に、古いテクスチャを捨て、全体を詰め直し、新しい場所のテクスチャを読み込んでおく
- 予算に、入れ替わりのための余裕を持たせる
- 瞬間移動の直後は、低い解像度のテクスチャで描き、高い解像度は少しずつ読み込む

アロケータの選択だけでは解決できず、ゲームの側の設計と組み合わせる必要があることが分かります。

### ECS のコンポーネントストレージ（チャンクのプール）

**`Samples/MiniEngine/ComponentArray.h`**（新規）

```cpp
#pragma once

// 第28章 ケーススタディ：ECS のコンポーネントストレージ（チャンクのプール）
//   コンポーネントは型ごとに数が大きく変わり（弾は数千、ボスは 1 つ）、毎フレーム先頭から順にたどる。
//   → 型ごとに「隙間なく詰めた配列」（dense array）に置き、配列は固定の大きさ（16KB）のチャンクに分ける。
//     チャンクは、すべてのコンポーネントの型で共有するプールから借りる。
//     - 配列が伸びても再確保とコピーが起きない（チャンクを足すだけ）。ポインタも動かない
//     - ある型が減って空いたチャンクは、別の型が使える（型ごとの予算を固定しなくてよい）
//     - チャンクの中は隙間なく詰まっているので、順にたどるとキャッシュに優しい

#include "gmem/Assert.h"
#include "gmem/PoolAllocator.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <utility>

namespace mini {

using Entity = std::uint32_t;
inline constexpr std::uint32_t kInvalidIndex = 0xFFFF'FFFF;

template <class T>
class ComponentArray
{
public:
    static constexpr std::size_t kMaxChunks = 1024;

    // chunks：共有するチャンクのプール。sparse：エンティティの番号 → 配列の位置の表（エンティティの最大数の大きさ）
    ComponentArray(gmem::PoolAllocator& chunks, std::span<std::uint32_t> sparse) noexcept
        : m_chunks(chunks), m_sparse(sparse), m_perChunk(chunks.BlockSize() / sizeof(Slot))
    {
        GMEM_ASSERT(m_perChunk > 0, "チャンクがコンポーネントより小さい");
        std::ranges::fill(m_sparse, kInvalidIndex);
    }

    ~ComponentArray()
    {
        while (m_size > 0)
        {
            RemoveLast();
        }
    }

    ComponentArray(const ComponentArray&) = delete;
    ComponentArray& operator=(const ComponentArray&) = delete;

    // エンティティにコンポーネントを付ける。チャンクを借りられなければ nullptr
    template <class... Args>
    T* Add(Entity entity, Args&&... args) noexcept
    {
        GMEM_ASSERT(entity < m_sparse.size() && m_sparse[entity] == kInvalidIndex, "すでに付いているか、範囲外です");
        const std::size_t chunk = m_size / m_perChunk;
        if (chunk >= m_chunkCount)
        {
            void* block = chunk < kMaxChunks ? m_chunks.AllocateBlock() : nullptr;
            if (block == nullptr)
            {
                return nullptr;
            }
            m_chunkTable[m_chunkCount++] = static_cast<Slot*>(block);
        }
        Slot* slot = std::construct_at(SlotAt(m_size), entity, std::forward<Args>(args)...);
        m_sparse[entity] = static_cast<std::uint32_t>(m_size++);
        return &slot->value;
    }

    // エンティティからコンポーネントを外す。末尾のコンポーネントを空いた位置に移して、隙間をなくす
    void Remove(Entity entity) noexcept
    {
        const std::uint32_t index = m_sparse[entity];
        GMEM_ASSERT(index != kInvalidIndex, "付いていないコンポーネントを外そうとしました");
        Slot* hole = SlotAt(index);
        Slot* last = SlotAt(m_size - 1);
        if (hole != last)
        {
            hole->value = std::move(last->value);
            hole->entity = last->entity;
            m_sparse[hole->entity] = index;
        }
        m_sparse[entity] = kInvalidIndex;
        RemoveLast();
    }

    [[nodiscard]] T* Get(Entity entity) noexcept
    {
        const std::uint32_t index = entity < m_sparse.size() ? m_sparse[entity] : kInvalidIndex;
        return index == kInvalidIndex ? nullptr : &SlotAt(index)->value;
    }

    // すべてのコンポーネントについて function(entity, component) を呼ぶ。チャンクごとに、先頭から順にたどる
    template <class Function>
    void ForEach(Function&& function)
    {
        std::size_t remaining = m_size;
        for (std::size_t c = 0; c < m_chunkCount && remaining > 0; ++c)
        {
            const std::size_t count = remaining < m_perChunk ? remaining : m_perChunk;
            Slot* slots = m_chunkTable[c];
            for (std::size_t i = 0; i < count; ++i)
            {
                function(slots[i].entity, slots[i].value);
            }
            remaining -= count;
        }
    }

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] std::size_t ChunkCount() const noexcept
    {
        return m_chunkCount;
    }

private:
    struct Slot
    {
        template <class... Args>
        explicit Slot(Entity e, Args&&... args) : entity(e), value(std::forward<Args>(args)...)
        {
        }

        Entity entity;
        T value;
    };

    Slot* SlotAt(std::size_t index) noexcept
    {
        return &m_chunkTable[index / m_perChunk][index % m_perChunk];
    }

    void RemoveLast() noexcept
    {
        std::destroy_at(SlotAt(m_size - 1));
        --m_size;
        // 末尾のチャンクが空になったら、共有のプールに返す（ほかの型が使えるように）
        if (m_size % m_perChunk == 0 && m_chunkCount > m_size / m_perChunk)
        {
            m_chunks.Deallocate(m_chunkTable[--m_chunkCount]);
        }
    }

    gmem::PoolAllocator& m_chunks;
    std::span<std::uint32_t> m_sparse;
    std::size_t m_perChunk;
    std::size_t m_size = 0;
    std::size_t m_chunkCount = 0;
    std::array<Slot*, kMaxChunks> m_chunkTable{};
};

} // namespace mini
```


ECS（エンティティ・コンポーネント・システム）では、コンポーネントを型ごとに隙間なく詰めた配列（dense array）に置き、システムが先頭から順にたどります。

`std::vector` で配列を持つと、伸びるときに再確保とコピーが起きます。2 倍に伸ばすと、一瞬、古い配列と新しい配列の両方が必要になり、ピークが 3 倍近くになります。そのうえ、要素へのポインタが無効になります。

`ComponentArray` は、配列を 16KB の**チャンク**に分けます。チャンクは、すべてのコンポーネントの型で共有するプールから借ります。

- 配列が伸びても、チャンクを 1 つ足すだけ。再確保もコピーも起きない
- ある型が減って空いたチャンクは、プールに返し、別の型が使える。型ごとの予算を前もって固定しなくてよい
- チャンクの中は隙間なく詰まっているので、順にたどるとキャッシュに優しい。16KB は、L1 キャッシュ（32〜48KB）に収まる大きさ

外すときは、末尾のコンポーネントを空いた位置に移して、隙間をなくします（swap and pop）。エンティティの番号から配列の位置を引く表（sparse）は、エンティティの最大数の大きさの配列で、汎用ヒープから起動時に一度だけ確保します。

実行結果では、20,000 個の Transform（16 バイトに番号の 4 バイトを足して 20 バイト。1 チャンクに 819 個）が 25 チャンク、Velocity が 20 チャンク、約 5,000 個の Health が 3 チャンクで、合計 48 チャンク（0.75MB）でした。

### ゲームのループ

**`Samples/MiniEngine/main.cpp`**（新規）

```cpp
// 第28章 小さなゲームエンジンのメモリの構成
//   起動時にメモリを一括で確保し、サブシステムごとに選んだアロケータで、ゲームのループを回す。
//   ループの中では、グローバルな new を一度も使わないことを確かめる。
//
//   MiniEngine.exe [フレーム数]

#include "ComponentArray.h"
#include "EngineMemory.h"
#include "LevelLoader.h"
#include "ParticleSystem.h"
#include "RenderQueue.h"
#include "TextureStreamer.h"

#include "gmem/GlobalNewHook.h"
#include "gmem/JobSystem.h"
#include "gmem/MemoryTag.h"
#include "gmem/New.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <span>

GMEM_DEFINE_GLOBAL_NEW_HOOKS()

namespace {

using namespace gmem::literals;

struct Transform
{
    float position[3];
    float heading;
};

struct Velocity
{
    float linear[3];
};

struct Health
{
    int value;
};

constexpr std::uint32_t kMaxEntities = 65536;

// AI の経路探索を模した、汎用ヒープからの一時的な確保（大きさがばらばらで、同じフレームで返す）
void RunPathfindingRequests(mini::GeneralHeap& heap, std::uint64_t frame)
{
    gmem::ScopedMemoryTag tag(gmem::MemoryTag::AI);
    void* buffers[16];
    for (std::size_t i = 0; i < std::size(buffers); ++i)
    {
        buffers[i] = heap.Allocate(256 + ((frame * 31 + i * 97) % 8) * 512);
    }
    for (void* buffer : buffers)
    {
        heap.Deallocate(buffer);
    }
}

} // namespace

int main(int argc, char** argv)
{
    const std::uint64_t frameCount = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 1800;

    //--------------------------------------------------------------------------
    // 起動シーケンス
    //--------------------------------------------------------------------------
    mini::EngineMemoryConfig config;
    mini::EngineMemory memory;
    if (!memory.Initialize(config))
    {
        std::fputs("メモリの初期化に失敗しました\n", stderr);
        return 1;
    }
    gmem::JobSystem jobs(config.workerCount); // スレッドを作る（グローバルな new を使ってよいのは起動時だけ）
    mini::GeneralHeap& general = memory.General();

    // 汎用ヒープから、起動時に一度だけ確保する管理用の配列
    const std::size_t maxParticles = mini::ParticleSystem::MaxParticles(memory.ParticleRegion().Size());
    mini::Particle** aliveParticles = nullptr;
    std::uint32_t* sparse = nullptr;
    mini::Entity* entities = nullptr;
    {
        gmem::ScopedMemoryTag tag(gmem::MemoryTag::Rendering);
        aliveParticles = gmem::NewArray<mini::Particle*>(general, maxParticles);
    }
    {
        gmem::ScopedMemoryTag tag(gmem::MemoryTag::Gameplay);
        sparse = gmem::NewArray<std::uint32_t>(general, kMaxEntities * 3);
        entities = gmem::NewArray<mini::Entity>(general, kMaxEntities);
    }

    std::uint64_t globalNewInFrames = 0;
    double totalFrameMs = 0.0;
    double maxFrameMs = 0.0;
    std::size_t lastCommandCount = 0;
    {
        mini::ParticleSystem particles(memory.ParticleRegion(), aliveParticles, maxParticles);
        mini::LevelLoader levels(memory.Level());
        mini::TextureStreamer streamer(memory.Streaming());
        mini::ComponentArray<Transform> transforms(memory.ComponentChunks(), {sparse, kMaxEntities});
        mini::ComponentArray<Velocity> velocities(memory.ComponentChunks(), {sparse + kMaxEntities, kMaxEntities});
        mini::ComponentArray<Health> healths(memory.ComponentChunks(), {sparse + 2 * kMaxEntities, kMaxEntities});

        (void)levels.LoadPersistent(8_MiB);
        (void)levels.Load(1, 20'000);

        // エンティティ：番号を順に使い回す。生きているエンティティの一覧は entities[0, entityCount)
        std::uint32_t entityCount = 0;
        std::uint32_t nextEntity = 0;
        auto spawn = [&](std::uint32_t i) {
            while (transforms.Get(nextEntity) != nullptr) // まだ生きている番号は飛ばす
            {
                nextEntity = (nextEntity + 1) % kMaxEntities;
            }
            const mini::Entity e = nextEntity;
            nextEntity = (nextEntity + 1) % kMaxEntities;
            (void)transforms.Add(e, Transform{{static_cast<float>(i % 100), 0.0f, static_cast<float>(i / 100)}, 0.0f});
            (void)velocities.Add(e, Velocity{{1.0f, 0.0f, 0.5f}});
            if (i % 4 == 0)
            {
                (void)healths.Add(e, Health{100});
            }
            entities[entityCount++] = e;
        };
        auto despawn = [&](std::uint32_t listIndex) {
            const mini::Entity e = entities[listIndex];
            transforms.Remove(e);
            velocities.Remove(e);
            if (healths.Get(e) != nullptr)
            {
                healths.Remove(e);
            }
            entities[listIndex] = entities[--entityCount];
        };
        for (std::uint32_t i = 0; i < 20'000; ++i)
        {
            spawn(i);
        }

        //----------------------------------------------------------------------
        // ゲームのループ
        //----------------------------------------------------------------------
        const std::uint64_t globalNewBefore = gmem::GlobalNewCount();
        for (std::uint64_t frame = 0; frame < frameCount; ++frame)
        {
            const auto start = std::chrono::steady_clock::now();
            gmem::ScopedForbidGlobalNew forbidNew; // ループの中でグローバルな new を使ったらアサートで止める
            memory.BeginFrame();
            const float dt = 1.0f / 60.0f;

            // レベルの切り替え：600 フレームごと（スタックを巻き戻して、次のレベルを積む）
            if (frame % 600 == 599)
            {
                (void)levels.Load(levels.Current()->levelId + 1, 15'000 + (frame / 600 % 3) * 5'000);
            }

            // ゲームプレイ：エンティティの出入り、コンポーネントの更新、汎用ヒープの一時的な確保
            {
                gmem::ScopedMemoryTag tag(gmem::MemoryTag::Gameplay);
                const std::uint32_t churn = 200 + static_cast<std::uint32_t>(frame % 7) * 50;
                for (std::uint32_t i = 0; i < churn && entityCount > 0; ++i)
                {
                    despawn(static_cast<std::uint32_t>((frame * 7919 + i * 104729) % entityCount));
                }
                for (std::uint32_t i = 0; i < churn; ++i)
                {
                    spawn(i);
                }
                velocities.ForEach([&](mini::Entity e, Velocity& v) {
                    Transform* t = transforms.Get(e);
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        t->position[axis] += v.linear[axis] * dt;
                    }
                });
                RunPathfindingRequests(general, frame);
            }

            // パーティクル：3 つのエミッタから出して、ワーカーで動かす
            for (std::uint32_t emitter = 0; emitter < 3; ++emitter)
            {
                const float origin[3] = {static_cast<float>(emitter) * 10.0f, 0.0f, 0.0f};
                particles.Emit(400 + (frame % 5) * 100, origin, static_cast<std::uint32_t>(frame * 3 + emitter));
            }
            particles.Update(dt, jobs);

            // 描画コマンド：カメラを少しずつ動かしながら、見える物を集めて並べる
            const float cameraX = static_cast<float>(frame % 1200) * 0.4f;
            const mini::Camera camera{{cameraX, 10.0f, 100.0f}, 150.0f};
            const auto commands = mini::BuildRenderQueue(levels.Current()->objects, camera, jobs,
                                                         memory.WorkerFrames(), memory.MainFrame());
            lastCommandCount = commands.size();

            // ストリーミング：カメラの近くのテクスチャを要求し、少しずつ詰め直す
            const auto firstTexture = static_cast<std::uint32_t>(cameraX / 2.0f);
            for (std::uint32_t k = 0; k < 48; ++k)
            {
                (void)streamer.Request(firstTexture + k, frame);
            }
            streamer.Update(frame, 120, 512_KiB);

            memory.EndFrame();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            totalFrameMs += ms;
            maxFrameMs = std::max(maxFrameMs, ms);        }
        globalNewInFrames = gmem::GlobalNewCount() - globalNewBefore;

        //----------------------------------------------------------------------
        // 結果
        //----------------------------------------------------------------------
        const auto& s = streamer.GetStats();
        std::printf("フレーム数: %llu、平均 %.3f ms、最大 %.3f ms\n", static_cast<unsigned long long>(frameCount),
                    totalFrameMs / static_cast<double>(frameCount), maxFrameMs);
        std::printf("ループの中のグローバルな new: %llu 回\n", static_cast<unsigned long long>(globalNewInFrames));
        std::printf("パーティクル: 生存 %zu、最大 %zu / %zu、出せなかった数 %llu\n", particles.AliveCount(),
                    particles.PeakAlive(), particles.Capacity(), static_cast<unsigned long long>(particles.DroppedCount()));
        std::printf("描画コマンド: 最後のフレーム %zu 個\n", lastCommandCount);
        std::printf("レベル: ロード %u 回\n", levels.LoadCount());
        std::printf("ストリーミング: 読み込み %llu、破棄 %llu、追い出し %llu、失敗 %llu、常駐 %u、少しずつ動かした量 %.1f MB、全体の詰め直し %llu 回\n",
                    static_cast<unsigned long long>(s.loads), static_cast<unsigned long long>(s.releases),
                    static_cast<unsigned long long>(s.evictions),
                    static_cast<unsigned long long>(s.failures), s.resident,
                    static_cast<double>(s.bytesMoved) / (1024.0 * 1024.0), static_cast<unsigned long long>(s.fullDefrags));
        std::printf("コンポーネント: Transform %zu（%zu チャンク）、Velocity %zu（%zu）、Health %zu（%zu）\n\n",
                    transforms.Size(), transforms.ChunkCount(), velocities.Size(), velocities.ChunkCount(),
                    healths.Size(), healths.ChunkCount());
        memory.DumpReport(stdout);
    }

    //--------------------------------------------------------------------------
    // 終了：作ったのと逆の順番で返す
    //--------------------------------------------------------------------------
    gmem::DeleteArray(general, entities);
    gmem::DeleteArray(general, sparse);
    gmem::DeleteArray(general, aliveParticles);
    const auto leftover = memory.Root().Stats();
    if (gmem::kMemoryTrackingEnabled && leftover.currentAllocations != 0)
    {
        std::printf("リーク: %zu 個のブロックが汎用ヒープに残っています\n", leftover.currentAllocations);
        return 1;
    }
    return globalNewInFrames == 0 ? 0 : 1;
}
```


ループの中では、`ScopedForbidGlobalNew` で、グローバルな `new` を禁止しています。ループの中で誰かが `new` を使うと、Debug と Profile のビルドではアサートに失敗して止まります。さらに、ループの前後で `GlobalNewCount` を比べて、0 回であることを確かめています。

エンティティの出入り（毎フレーム 200〜500 個）、パーティクル（毎フレーム 1,200〜2,400 個）、描画コマンド、レベルの切り替え（600 フレームごと）、テクスチャのストリーミングを、すべて起動時に確保したメモリだけで回しています。

### 実行結果

```powershell
.\Out\bin\x64\Profile\MiniEngine.exe 3600
```

```text
フレーム数: 3600、平均 0.801 ms、最大 13.602 ms
ループの中のグローバルな new: 0 回
パーティクル: 生存 134730、最大 136932 / 262144、出せなかった数 0
描画コマンド: 最後のフレーム 2605 個
レベル: ロード 7 回
ストリーミング: 読み込み 861、破棄 765、追い出し 24、失敗 0、常駐 72、少しずつ動かした量 5105.1 MB、全体の詰め直し 24 回
コンポーネント: Transform 20000（25 チャンク）、Velocity 20000（20）、Health 5048（3）

=== 領域（予算・コミット済み） ===
Region              Budget   Committed
MainFrame          8.00 MB     8.00 MB
WorkerFrames      16.00 MB    16.00 MB
Level             64.00 MB    15.00 MB
Particles          8.00 MB     8.00 MB
Streaming         96.00 MB    96.00 MB
Components        32.00 MB     0.75 MB
General           32.00 MB    32.00 MB

=== アロケータの使用量 ===
Allocator               Peak      Capacity
MainFrame            0.06 MB       4.00 MB
WorkerFrame          0.38 MB       2.00 MB
Level               14.68 MB      64.00 MB
Streaming*          73.56 MB      95.91 MB
Components           0.75 MB      32.00 MB
* Streaming は、ピークではなく今の使用量（死んだブロックを含む）

=== 汎用ヒープ（MemoryNode のツリー） ===
Node                             Current       Peak*      Budget       Use      Live      Allocs
Engine                           3.00 MB     3.03 MB           -         -         3       57603
  General                        3.00 MB     3.03 MB           -         -         3       57603
* 子を含むノードのピークは、子のピークの合計（同時に最大になったとは限らない）

=== タグごと ===
Tag              Current      Allocs
Rendering        2.00 MB           1
AI                   0 B       57600
Gameplay         1.00 MB           2

=== フレームごとの確保回数（直近 128 フレーム） ===
Watch                     Last       Avg       Max      Over
General                     16      16.0        16         0
operator new                 0       0.0         0         0
```

| 構成 | 1 フレームの平均 | 最大 |
|---|---|---|
| Debug | 4.31 ms | 25.2 ms |
| Profile | 0.80 ms | 14.4 ms |
| Release | 0.79 ms | 13.5 ms |

読み取れることをまとめます。

- **ループの中のグローバルな `new` は 0 回**。すべてのデータが、起動時に予約したメモリの中に収まっている
- 汎用ヒープの確保は、1 フレームに 16 回（AI の経路探索を模した一時的な確保）で一定。フレームごとの見張りの「Max」が 16 なので、急に増えたフレームはない
- 汎用ヒープに常駐しているのは、起動時に確保した 3 個のブロック（3MB）だけ。終了時にこれも返し、リークは 0
- 予算に対して、フレームアロケータは大きく余っている（4MB に対して 0.06MB）。実際のゲームの開発では、このような数字を見て予算を配り直す

> **実務の話**　Profile と Release の差がほとんどないのは、本書のアロケータの計測のコスト（第27章）が小さいからです。Profile のビルドで日常的に遊び、この報告を毎回のテストプレイの終わりに保存しておくと、メモリの問題に早く気づけます。

## 28.4 よくある失敗とアンチパターン

最後に、20 年近く現場で見てきた、メモリまわりの失敗を挙げます。

### 1. 「とりあえず汎用ヒープ」

最も多い失敗です。開発の初期は、何でも汎用ヒープに置いても動きます。終盤になって、断片化、確保の回数の多さ、ロックの競合が一度に表に出ます。そのころには、データの持ち主と寿命が複雑に絡み合っていて、アロケータを分けるのが大仕事になります。

**対策**：新しいサブシステムを作るときに、28.2節のフローチャートでデータの寿命を決め、置き場所を決める。コードレビューで、汎用ヒープを使う理由を聞く。

### 2. フレームアロケータのポインタを次のフレームに持ち越す

フレームアロケータで確保したメモリへのポインタを、メンバ変数に保存してしまう失敗です。ダブルバッファなら 2 フレーム後、シングルバッファなら次のフレームで中身が上書きされます。

**対策**：[第10章](chapter10.md)のフレーム番号の確認と、[第26章](chapter26.md)の埋め尽くし（`0xDD`）、ASan のポイズニングで、早く見つける。フレームアロケータから返す型を、持ち越せない型（`FramePtr<T>` のような、フレーム番号を持つラッパ）にする方法もある。

### 3. スタックアロケータで、順番を守らずに解放する

レベルのデータを積んでいる途中で、別のサブシステムが同じスタックに積み、片方だけを巻き戻す失敗です。後から積んだデータが、黙って消えます。

**対策**：1 つのスタックを使うのは 1 つのサブシステムに限る。個別に解放するときは、[第8章](chapter08.md)の `StackAllocator` のように、確保と逆の順番でなければアサートに失敗するようにしておく。

### 4. 予算を超えたら落とす

「予算を超えたら `nullptr` を返すから、アサートで止める」という設計は、開発中のゲームを頻繁に止め、チームの作業を妨げます。

**対策**：予算の超過は警告にとどめ、ゲームは続ける。サブシステムごとに、予算を超えたときに何をあきらめるか（パーティクルを出さない、低解像度のテクスチャを使う）を決めておく。本当にメモリが尽きたときにだけ、情報を残して止める。

### 5. スレッドセーフでないアロケータを、複数のスレッドから使う

ジョブシステムを導入したときに、それまでメインスレッドだけで使っていたアロケータを、ジョブの中から使ってしまう失敗です。たまにしか壊れないので、見つけにくいバグになります。

**対策**：アロケータに「使ってよいスレッド」を覚えさせ、Debug のビルドで確保のたびに確かめる。[第22章](chapter22.md)のように、ワーカーごとのアロケータを渡す設計にして、そもそも共有しない。

### 6. 測らずに最適化する

「ロックフリーのほうが速いはず」「プールのほうが速いはず」と思い込んで、複雑なアロケータを作る失敗です。[第20章](chapter20.md)で見たとおり、バックオフのないロックフリーのプールは、8 スレッドでロックで守ったプールより遅くなりました。

**対策**：本書のベンチマークの基盤（[第6章](chapter06.md)）で、実際のゲームに近い条件で測ってから決める。多くの場合、アロケータの速さよりも、確保の回数を減らすほうが効果が大きい。

### 7. 標準ライブラリのコンテナが、見えないところで確保する

`std::string` の連結、`std::function` へのラムダの代入、`std::vector` の `push_back`、`std::stable_sort`。どれもグローバルな `new` を使うことがあります。

**対策**：[第25章](chapter25.md)の `ScopedForbidGlobalNew` をループ全体にかけて、使った瞬間に気づく。コンテナには[第24章](chapter24.md)のアダプタでアロケータを渡すか、容量を固定したコンテナを使う。

### 8. メモリを返さない「リーク」ではないリーク

解放はしているが、キャッシュや「後で使うかもしれない」配列が、少しずつ大きくなり続ける。厳密にはリークではないので、リークの検出には引っかかりません。

**対策**：[第27章](chapter27.md)のツリーの報告を、テストプレイの開始時と 1 時間後で比べる。レベルを何度も行き来する自動テストで、往復のたびに使用量が元に戻るかを確かめる。

## まとめ

- 起動シーケンスは、予算を集める → 一度だけ予約する → 領域を切り出す → アロケータを作る → 計測を始める、の順。終了は逆の順番
- 毎フレーム使う領域は、起動時にコミットしてページに触れておく。大きいが一部しか使わない領域は、必要に応じてコミットする
- データの置き場所は、寿命 → まとめて捨てられるか → 大きさがそろっているか → 長時間か、の順に決める。汎用ヒープは最後の手段
- `MiniEngine` では、パーティクル（プール）、描画コマンド（ワーカーごとのフレームアロケータ）、レベル（スタック）、テクスチャ（再配置可能ヒープ）、コンポーネント（チャンクのプール）を組み合わせ、ゲームのループの中のグローバルな `new` を 0 回にした
- アロケータの選択だけでは解決できない問題（カメラの瞬間移動でのストリーミングの破綻）もある。ゲームの側の設計と合わせて考える
