# 付録C アロケータ比較表（計算量・断片化・スレッド安全性・用途）

[← 付録B：Windows メモリ API リファレンス](appendixB.md) ｜ [目次へ戻る](README.md) ｜ [付録D：用語集 →](appendixD.md)

本書で実装したアロケータを、1 つの表にまとめます。速さの数字は、[第29章](chapter29.md)で P コアに固定して測ったもの（Release、確保と解放の組 1 回あたり）です。

## C.1 基本のアロケータ（シングルスレッド）

| アロケータ | クラス | 確保 | 解放 | 個別の解放 | 内部断片化 | 外部断片化 | 速さ（64 B） | 主な用途 | 章 |
|---|---|---|---|---|---|---|---|---|---|
| リニア | `LinearAllocator` | O(1) | 一括のみ | × | アライメントの詰め物のみ | なし | 1.4 ns | 1 フレームや 1 処理の一時データ | 7 |
| スタック | `StackAllocator` | O(1) | O(1)（LIFO） | LIFO のみ | フッタ 24 B | なし | 4.0 ns | レベルのデータ、入れ子の一時データ | 8 |
| ダブルエンドスタック | `DoubleEndedStackAllocator` | O(1) | O(1)（両端で LIFO） | LIFO のみ | フッタ | なし | 3.8〜4.4 ns | 長寿命と短寿命を 1 つの領域で | 9 |
| フレーム（N バッファ） | `FrameAllocator` | O(1) | 一括（N フレーム後） | × | 詰め物のみ | なし | 2.7 ns | 前のフレームのデータを参照する一時データ | 10 |
| プール | `PoolAllocator`、`TypedPool` | O(1) | O(1) | ○ | ブロックへの切り上げ | なし | 2.3 ns | 同じ大きさのオブジェクト | 11 |
| ハンドルプール | `HandlePool` | O(1) | O(1) | ○ | 世代の分 | なし | ― | 解放後のアクセスを検出したいオブジェクト | 11 |
| フリーリスト | `FreeListAllocator` | O(空きの数) | O(1)（結合あり） | ○ | ヘッダとフッタ 24 B | First-Fit は大きい | 9.3 ns | 汎用（教材として。実用は TLSF） | 12 |
| TLSF | `TlsfAllocator` | O(1) | O(1)（結合あり） | ○ | ヘッダとフッタ、切り上げ | 小さい | 13.4 ns | 汎用ヒープ | 13 |
| バディ | `BuddyAllocator`、`BuddyHeap` | O(log n) | O(log n)（結合あり） | ○ | 2 のべき乗への切り上げ（平均 25%） | 中 | 11.9 ns（LIFO） | GPU のメモリなどオフセットの管理、大きなブロック | 14 |
| サイズクラス | `SizeClassAllocator` | O(1) | O(1) | ○ | クラスへの切り上げ（平均 2.5%） | スラブの単位 | 4.2 ns | 小さなオブジェクトの大量の確保 | 15 |
| 再配置可能ヒープ | `RelocatableHeap` | O(1) | O(1)（印のみ） | ○ | ヘッダ 16 B | ほぼ 0（デフラグ） | ― | テクスチャなど、ハンドルで参照できる大きなデータ | 16 |
| `malloc`（基準） | `MallocAllocator` | ― | ― | ○ | ― | ― | 22.4 ns | 比較の基準 | 6 |

## C.2 マルチスレッドのアロケータ

処理量は、8 スレッドで同時に確保と解放をしたときの全スレッドの合計（百万回 / 秒）です。

| アロケータ | クラス | 方式 | 8 スレッドの処理量 | 8 スレッドの p99.9 | 主な用途 | 章 |
|---|---|---|---|---|---|---|
| ロックで包む | `ThreadSafeAllocator<A, Lock>` | 1 つのロック（`NullLock` / `MutexLock` / `SrwLock` / `SpinLockPolicy`） | 13.3（TLSF + SRW） | 96 µs | 競合の少ない共有、ロード中 | 18 |
| シャーディング | `ShardedAllocator` | ロック付きのヒープを複数に分け、スレッドごとに主に使うものを決める | 169.1（TLSF） | 2.3 µs | 汎用ヒープを複数のスレッドで | 18 |
| アトミックなリニア | `AtomicLinearAllocator` | `fetch_add` で切り出す。`LocalBuffer` でまとめて借りる | 36.7（単体）<br>927.4（ローカルのバッファ） | ― | ジョブの一時データ | 19 |
| ロックフリープール | `LockFreePool` | Treiber スタック、タグで ABA を防ぐ、指数バックオフ | 73.0 | 192 ns | 同じ大きさのものを複数のスレッドで | 20 |
| スレッドキャッシュ付きプール | `ThreadCachedPool` | スレッドごとのマガジン（64 個）と、共有のデポ | 533.1 | 334 ns | 同じ大きさのものを頻繁に、複数のスレッドで | 21 |
| ワーカーごとのフレーム | `PerWorkerFrameAllocator`、`WorkerScratch` | ワーカーごとに別のアロケータ。共有しない | ― | ― | ジョブシステムの一時データ | 22 |
| `malloc`（基準） | ― | Windows のヒープ | 78.4（大きさばらばら）<br>116.2（同じ大きさ） | 1.4 µs | 比較の基準 | 18 |

## C.3 ラッパと道具

| クラス | 役割 | コスト | 章 |
|---|---|---|---|
| `IAllocator`、`AllocatorAdapter<A>` | 実行時にアロケータを差し替える（仮想関数） | 仮想呼び出し 1 回 | 4 |
| `MemoryArena`、`ArenaRegion` | 起動時の一括予約と、名前付きの領域への分割、予算、必要に応じたコミット | 起動時のみ | 5 |
| `LinearScope`、`StackScope` | スコープを抜けるときにマーカーまで巻き戻す | ほぼ 0 | 7、8 |
| `MemoryResourceAdapter`、`StlAllocator` | 標準ライブラリのコンテナに本書のアロケータを渡す | 仮想呼び出し（PMR）、またはなし | 24 |
| `New` / `Delete` / `NewArray` / `UniquePtr` | 確保と構築、破棄と解放をまとめる | ほぼ 0 | 25 |
| `ScopeStack` | リニアアロケータの上で、デストラクタを逆順に呼ぶ | デストラクタのある型だけ記録 1 つ | 25 |
| `ScopedForbidGlobalNew` | グローバルな `new` の使用を検出する | `new` 1 回ごとにカウンタ 1 つ | 25 |
| `DebugAllocator<A>`、`MaybeDebugAllocator<A>` | ガードバイト、埋め尽くし、確保した場所、リーク、二重解放の検出 | 約 2〜3 倍（Release では 0） | 26 |
| `GuardedPageAllocator` | ガードページとデコミットで、範囲外と解放後のアクセスをその場で止める | 1 回 約 5 µs | 26 |
| `TrackedAllocator<A>`、`MemoryNode` | 使用量、ピーク、タグ、予算の集計 | +6 ns（SingleThread）、+26 ns（MultiThread）、Release では 0 | 27 |
| `MemoryMap` | ヒープのブロックの並びを文字や画像にする | 開発用 | 27 |
| `FrameAllocationMonitor` | フレームごとの確保の回数を見張る | 1 フレームに 1 回 | 27 |

## C.4 用途から引く

| やりたいこと | 第一の候補 | 次の候補 |
|---|---|---|
| 1 フレームの一時データ | `FrameAllocator` | `LinearAllocator` を毎フレーム `Reset` |
| ジョブの中の一時データ | `PerWorkerFrameAllocator` | `AtomicLinearAllocator` + `LocalBuffer` |
| 関数の中の一時データ | `LinearScope` | `ScopeStack`（デストラクタが必要なとき） |
| レベルのデータ | `StackAllocator` | `DoubleEndedStackAllocator` |
| 同じ大きさのオブジェクト | `PoolAllocator` / `TypedPool` | `HandlePool`（ハンドルで参照するとき） |
| 同じ大きさのオブジェクトを複数のスレッドで | `ThreadCachedPool` | `LockFreePool` |
| 小さなオブジェクトをたくさん | `SizeClassAllocator` | `TlsfAllocator` |
| 汎用ヒープ | `TlsfAllocator` | `ShardedAllocator<TlsfAllocator>`（複数のスレッド） |
| テクスチャなどの大きなデータ | `RelocatableHeap` | `BuddyHeap` |
| GPU のメモリ（オフセットだけ） | `BuddyAllocator` | ―（TLSF はブロックの中に管理情報を書くので、CPU から触れないメモリには使えない） |
| バグを探す | `DebugAllocator<A>` | `GuardedPageAllocator` |
