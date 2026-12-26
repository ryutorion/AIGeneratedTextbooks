# 第0章 本書の読み方

[目次へ戻る](README.md) ｜ [次章：なぜゲームには独自アロケータが必要なのか →](chapter01.md)

ゲームエンジンを作っていると、早い段階でメモリの問題にぶつかります。最初は `new` と `delete` で十分に動きます。しかし、コンテンツが増えて 60fps を守れなくなった頃、プロファイラーの上位に `malloc` が並びます。長時間プレイのテストではメモリ不足でクラッシュし、原因がどこにあるのか誰にも分からない――。本書は、こうした問題を設計の段階で防ぐための「アロケータ」を、ゼロから実装しながら学ぶ教科書です。

## 0.1 対象読者と前提知識

本書は次のような読者を想定しています。

- C++ でゲームやリアルタイムアプリケーションを書いた経験がある
- ポインタ、クラス、テンプレート、RAII を説明なしで読める
- `std::vector` や `std::unique_ptr` を日常的に使っている
- Visual Studio でプロジェクトをビルドしてデバッグできる

C++20 / C++23 の新しい機能（concept、`std::expected`、`<bit>` など）は、初めて使う場面で説明します。アセンブリや OS の内部構造の知識は必要ありません。仮想メモリやキャッシュの仕組みは[第3章](chapter03.md)でまとめて説明します。

## 0.2 本書で作るもの：アロケータライブラリの全体像

本書を通して、ゲームエンジンにそのまま組み込めるアロケータライブラリ **gmem**（Game MEMory）を作ります。完成時の構成は次のとおりです。

```mermaid
flowchart TD
    OS["OS（VirtualAlloc）"] -->|起動時に1回だけ予約| VM["VirtualMemory<br/>予約したアドレス空間"]
    VM -->|領域を切り出す| Arena["MemoryArena<br/>サブシステムごとの領域と予算"]
    Arena --> A1["Linear / Stack / Frame"]
    Arena --> A2["Pool / SizeClass"]
    Arena --> A3["FreeList / TLSF / Buddy"]
    A1 --> Top["スレッドセーフ化 / STL 連携 / デバッグ / 統計"]
    A2 --> Top
    A3 --> Top
```

すべてのアロケータは、起動時に OS から一度だけ確保したメモリを分け合って使います。ゲームの実行中に OS や `malloc` にメモリを求めることはありません。これが本書全体を通した設計の大原則です。理由は[第1章](chapter01.md)で説明します。

各部で作るものは次のとおりです。

| 部 | 章 | 作るもの |
|---|---|---|
| 第1部 基礎と土台 | 2〜6 | 開発環境、共通インターフェース、`VirtualMemory`、`MemoryArena`、テストとベンチマークの基盤 |
| 第2部 シングルスレッド | 7〜16 | リニア、スタック、フレーム、プール、フリーリスト、TLSF、バディ、サイズクラス、再配置可能ヒープ |
| 第3部 マルチスレッド | 17〜23 | ロックラッパ、アトミックリニア、ロックフリープール、スレッドローカルキャッシュ |
| 第4部 統合と実践 | 24〜29 | `std::pmr` 連携、デバッグ機能、メモリトラッキング、エンジンへの組み込み |

## 0.3 ソースコードの掲載ルールと命名規則

### 掲載ルール

本書では、コードをすべて実際のリポジトリのファイルとして載せます。見出しには必ずリポジトリのルートからのパスを書きます。

**新しいファイル**は全文を載せます。

**`Allocators/include/gmem/Example.h`**（新規）

```cpp
#pragma once

namespace gmem {
int Answer();
}
```

**既存ファイルの変更**は差分（`diff` 形式）で、変更箇所の前後の行も含めて載せます。行頭の `-` は削除した行、`+` は追加した行、空白は変更していない行です。`@@ -3,4 +3,5 @@` は、変更前の3行目から4行分が、変更後の3行目から5行分になったことを表します。

**`Allocators/include/gmem/Example.h`**（変更）

```diff
@@ -1,5 +1,6 @@
 #pragma once
 
 namespace gmem {
 int Answer();
+int Question();
 }
```

変更が大きく、差分では読みにくい場合は「（全文）」と書いて変更後の全文を載せます。

### 命名規則

| 対象 | 規則 | 例 |
|---|---|---|
| 名前空間 | 小文字 | `gmem`、`gmem::detail` |
| 型（クラス、構造体、enum、concept） | PascalCase | `MemoryArena`、`Allocator` |
| 関数・メンバ関数 | PascalCase | `Allocate()`、`AlignUp()` |
| ローカル変数・引数 | camelCase | `alignedSize` |
| メンバ変数 | `m_` + camelCase | `m_base`、`m_committedSize` |
| 定数（`constexpr`） | `k` + PascalCase | `kDefaultAlignment` |
| マクロ | `GMEM_` + 大文字 | `GMEM_ASSERT` |
| ファイル名 | PascalCase、1クラス1ファイル | `MemoryArena.h`、`MemoryArena.cpp` |

関数名を PascalCase にしているのは、多くのゲームエンジン（Unreal Engine など）の慣習に合わせたためです。標準ライブラリの `snake_case` と見分けやすいという利点もあります。

## 0.4 リポジトリ構成と章ごとのコミット

第1部を書き終えた時点で、リポジトリは次の構成になります。

```text
Allocators/                     ← リポジトリのルート
├── Allocators.slnx             ← Visual Studio ソリューション
├── Directory.Build.props       ← vcpkg の設定（全プロジェクト共通）
├── Directory.Build.targets
├── vcpkg.json                  ← 依存ライブラリ（GoogleTest / Google Benchmark）
├── vcpkg-configuration.json
├── Build/
│   └── Common.props            ← コンパイラ設定（全プロジェクト共通）
├── Allocators/                 ← ライブラリ本体（静的ライブラリ）
│   ├── Allocators.vcxproj
│   ├── include/gmem/           ← 公開ヘッダ
│   └── src/                    ← 実装ファイル
├── Tests/                      ← 単体テスト（GoogleTest）
├── Benchmarks/                 ← ベンチマーク（Google Benchmark）
└── book/                       ← 本書の原稿
```

リポジトリは章ごとに1コミットで作ります。ある章の終わりの状態を見たいときは、`git log` でその章のコミットを探してチェックアウトしてください。

```bash
git log --oneline
```

```bash
git switch --detach <コミットID>
```

最新の状態に戻るときは `git switch main` を実行します。

本章のコミットでは、目次と本章の原稿、リポジトリの説明（`README.md`）だけを追加します。

**`README.md`**（新規）

```markdown
# gmem — ゲームエンジンのためのメモリアロケータ

C++23 で書いたゲーム向けアロケータライブラリと、その作り方を解説する教科書です。

- 教科書: [book/README.md](book/README.md)
- 開発環境: Visual Studio 2026 / C++23 / GoogleTest / Google Benchmark
```

それでは次章から、ゲームに独自のアロケータが必要な理由を見ていきます。
