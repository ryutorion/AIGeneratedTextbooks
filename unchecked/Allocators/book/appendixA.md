# 付録A C++23 機能早見表（本書で使ったもの）

[← 第29章：総合ベンチマークと比較評価](chapter29.md) ｜ [目次へ戻る](README.md) ｜ [付録B：Windows メモリ API リファレンス →](appendixB.md)

本書のコードで使った C++ の機能を、アロケータを書くときの使いどころとともにまとめます。本書の環境（Visual Studio 2026、MSVC v145、`/std:c++23preview`）で、すべてコンパイルと動作を確かめています。

## A.1 C++23 の機能

| 機能 | ヘッダ | 本書での使いどころ | 初出 |
|---|---|---|---|
| `std::expected<T, E>` / `std::unexpected` | `<expected>` | 例外を使わない失敗の報告。`MemoryResult<T>`（`VirtualMemory::Reserve`、`MemoryArena::CreateRegion` など） | 第4章、第5章 |
| `std::unreachable()` | `<utility>` | `GMEM_UNREACHABLE`。到達しない分岐をコンパイラに伝え、余分なコードを消す | 第4章 |
| `[[assume(expr)]]` | ― | `GMEM_ASSUME`。アサートが無効なビルドで、条件を最適化のヒントにする | 第4章 |
| `std::start_lifetime_as<T>` | `<memory>` | バイト列の上に、コンストラクタを呼ばずにオブジェクトの寿命を始める（学習用のテスト） | 第3章 |
| `std::allocator_traits::allocate_at_least` / `std::allocation_result` | `<memory>` | 確保した実際の大きさ（サイズクラスへの切り上げ分）をコンテナに伝える。`StlAllocator` | 第24章 |
| `std::stacktrace` | `<stacktrace>` | 確保した場所のコールスタックの記録（1 回約 7µs かかるので条件付きで） | 第26章 |
| `std::print` / `std::println` | `<print>` | テストやサンプルの結果の表示（本書では、出力先を選べる `std::fprintf` と `std::format` を主に使った） | ― |
| ラムダの `static operator()` などの細かな改善 | ― | 本書では使っていない | ― |

## A.2 C++20 の機能（本書の土台）

本書のコードの多くは、C++20 で入った機能の上に成り立っています。

| 機能 | ヘッダ | 本書での使いどころ | 初出 |
|---|---|---|---|
| コンセプト（`concept`、`requires`） | `<concepts>` | `Allocator`、`OwningAllocator`、`ResettableAllocator`、`BlockVisitableHeap` | 第4章 |
| `std::source_location` | `<source_location>` | アサートの位置、`DebugAllocator` の確保した場所（既定の引数で受け取る） | 第4章、第26章 |
| `std::span` | `<span>` | 領域の一覧、コンポーネントの表など、所有しない配列の受け渡し | 第5章 |
| `consteval` | ― | サイズのリテラル（`64_KiB`）をコンパイル時に必ず計算する | 第4章 |
| 指示付き初期化（`.name = ...`） | ― | `RegionDesc`、`ArenaDesc` の設定を読みやすく書く | 第5章 |
| `std::bit_width`、`std::countr_zero`、`std::has_single_bit` | `<bit>` | TLSF の索引の計算、ビットマップの探索、2 のべき乗の判定 | 第13章、第14章 |
| `std::construct_at` / `std::destroy_at` | `<memory>` | 確保したメモリの上でのオブジェクトの構築と破棄 | 第3章、第25章 |
| `std::atomic<T>::wait` / `notify_one` / `notify_all` | `<atomic>` | スピンロックの長い待ち、ジョブの完了待ち（OS に眠らせてもらう） | 第17章、第22章 |
| `std::jthread`、`std::stop_token` | `<thread>`、`<stop_token>` | テストのスレッド、ジョブシステムのワーカー。デストラクタで停止を求めて合流する | 第19章、第22章 |
| `std::barrier` | `<barrier>` | テストとベンチマークで、スレッドの開始とフレームの区切りをそろえる | 第19章、第20章 |
| `std::format` | `<format>` | メモリの報告（`DumpMemoryTree` など）の整形 | 第27章 |
| `[[likely]]` / `[[unlikely]]` | ― | 確保の速い経路と遅い経路を、コンパイラに伝える | 第4章ほか |
| `std::hardware_destructive_interference_size` | `<new>` | `kCacheLineSize`。フォールスシェアリングを避ける配置 | 第3章、第17章 |
| `std::pmr::memory_resource` | `<memory_resource>` | `MemoryResourceAdapter`。PMR のコンテナに本書のアロケータを渡す | 第24章 |
| `= default` の比較演算子 | ― | `HeapHandle`、`PoolHandle` の比較 | 第11章、第16章 |
| `std::ranges::fill`、`std::ranges::count` | `<algorithm>` | 配列の初期化、集計 | 第27章、第28章 |

## A.3 C++17 以前の機能で、アロケータに欠かせないもの

| 機能 | 本書での使いどころ |
|---|---|
| `std::launder` | 配置 new で作ったオブジェクトを、アドレスから触り直すとき（ヘッダ、フッタ、空きリストのノード） |
| `alignas` / `alignof` | アライメントの指定と取得。`alignas(kCacheLineSize)` でカウンタをキャッシュラインに分ける |
| アライメント付きの `operator new`（`std::align_val_t`） | グローバルな `new` の置き換え（`GMEM_DEFINE_GLOBAL_NEW_HOOKS`） |
| `if constexpr` | 構成による機能の切り替え（`TrackedAllocator` のトラッキングの有無）、アロケータの能力による分岐 |
| `std::exchange` | ムーブコンストラクタとムーブ代入で、元のオブジェクトを空にする |
| `std::optional` | 後から構築するアロケータ（ムーブできない型）、作る順番と壊す順番の制御 |
| `std::conditional_t` | `MaybeDebugAllocator<A>`。構成によって型ごと差し替える |
| `std::atomic` と `memory_order` | ロックフリーのプール、アトミックなリニアアロケータ、統計のカウンタ |

## A.4 使わなかった機能と、その理由

| 機能 | 使わなかった理由 |
|---|---|
| C++ モジュール（`import`） | 本書の前提（ヘッダとソースで構成する）。ビルドシステムやツールの対応にまだばらつきがあるため |
| 例外 | ゲームのコードでは無効にすることが多い。失敗は `nullptr` と `std::expected` で返す |
| `std::shared_ptr` | 参照カウントのアトミックな操作と、制御ブロックの確保が隠れている。所有者がはっきりしているデータには不要 |
| `std::function` | ラムダを入れると、大きさによってはグローバルな `new` を使う。ジョブシステムでは、関数ポインタと `void*` の組で型を消した |
| deducing this（明示的なオブジェクト引数） | 本書のクラス設計では必要にならなかった |
| `std::flat_map`、`std::mdspan` | アロケータの実装には登場しなかった（ゲームのコードでは、どちらも有用） |
