# 付録B Windows メモリ API リファレンス

[← 付録A：C++23 機能早見表](appendixA.md) ｜ [目次へ戻る](README.md) ｜ [付録C：アロケータ比較表 →](appendixC.md)

本書のアロケータが OS とやりとりするのは、起動時の予約と、領域のコミットとデコミットだけです。ここでは、本書で使った API と、ゲームのメモリ管理で知っておくとよい API をまとめます。正確な仕様（引数の制約、戻り値、対応する Windows のバージョン）は、必ず Microsoft の公式ドキュメント（付録E）で確かめてください。

## B.1 仮想メモリの基本

| 用語 | 意味 |
|---|---|
| ページ | 仮想メモリを管理する単位。x64 の Windows では 4KB（`GetSystemInfo` の `dwPageSize`） |
| 予約の単位（allocation granularity） | `VirtualAlloc` で予約するアドレスの単位。64KB（`dwAllocationGranularity`） |
| 予約（reserve） | アドレス空間だけを確保する。物理メモリもページファイルも使わない。アクセスするとアクセス違反 |
| コミット（commit） | 予約した範囲に、物理メモリ（またはページファイル）の裏付けを約束する。コミットチャージ（システム全体の約束の量）に数えられる |
| ファーストタッチ | コミットしたページに最初に触れたときに、物理ページが割り当てられる。ページフォールトが起き、ページを 0 で埋めるので数 µs かかる |
| デコミット（decommit） | 物理メモリを返す。予約は残るので、アドレスは使い続けられる |
| 解放（release） | 予約ごと返す |

## B.2 本書で使った API

### `VirtualAlloc`

```cpp
LPVOID VirtualAlloc(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect);
```

| 使い方 | 引数 | 本書での場所 |
|---|---|---|
| 予約 | `VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_NOACCESS)` | `VirtualMemory::Reserve`（第5章） |
| コミット | `VirtualAlloc(base + offset, size, MEM_COMMIT, PAGE_READWRITE)` | `VirtualMemory::Commit` |
| 予約とコミットを同時に | `MEM_RESERVE \| MEM_COMMIT` | 本書では使わない（予約とコミットを分けるのが本書の方針） |

- 予約の `size` は 64KB の倍数に切り上げられる。先頭のアドレスも 64KB の倍数になる
- コミットの範囲はページ単位。すでにコミット済みのページを含んでもよい
- 失敗すると `nullptr`。原因は `GetLastError` で調べる（`ERROR_NOT_ENOUGH_MEMORY`、`ERROR_COMMITMENT_LIMIT` など）

### `VirtualFree`

```cpp
BOOL VirtualFree(LPVOID lpAddress, SIZE_T dwSize, DWORD dwFreeType);
```

| 使い方 | 引数 | 本書での場所 |
|---|---|---|
| デコミット | `VirtualFree(base + offset, size, MEM_DECOMMIT)` | `VirtualMemory::Decommit`、`ArenaRegion::Shrink`、`GuardedPageAllocator::Deallocate`（第26章） |
| 解放 | `VirtualFree(base, 0, MEM_RELEASE)` | `VirtualMemory::Release` |

- `MEM_RELEASE` では、`dwSize` に 0 を、`lpAddress` に予約の先頭を渡す決まり。予約の一部だけを解放することはできない

### `VirtualQuery`

```cpp
SIZE_T VirtualQuery(LPCVOID lpAddress, PMEMORY_BASIC_INFORMATION lpBuffer, SIZE_T dwLength);
```

あるアドレスの状態（`MEM_FREE` / `MEM_RESERVE` / `MEM_COMMIT`）と保護属性を調べます。本書では、テストで「コミットされたか」「デコミットされたか」を確かめるのに使いました（第5章）。

### `GetSystemInfo`

ページサイズ（`dwPageSize`）と予約の単位（`dwAllocationGranularity`）、論理プロセッサの数を得ます。本書の `GetPageSize`（第5章）は、初回に一度だけ呼んで値を覚えます。

### 保護属性

| 値 | 意味 | 本書での使いどころ |
|---|---|---|
| `PAGE_NOACCESS` | 読み書き実行のすべてを禁止 | 予約したままの範囲、ガードページ |
| `PAGE_READWRITE` | 読み書きできる | コミットした範囲 |
| `PAGE_READONLY` | 読むだけ | 本書では使わない（読み込み後に書き換えを禁止したいアセットに使える） |
| `PAGE_GUARD` | 最初のアクセスで一度だけ例外を起こす | 本書では使わない（スタックの伸長などに使われる） |

## B.3 本書で使った、そのほかの API

| API | 用途 | 本書での場所 |
|---|---|---|
| `InitializeSRWLock` / `AcquireSRWLockExclusive` / `ReleaseSRWLockExclusive` | 軽量なロック（SRW ロック）。`std::mutex` より小さく速い | `SrwLock`（第18章） |
| `_mm_pause` | スピンの待ちの中で、CPU にスピン中であることを伝える | `SpinLock`（第17章）、`Backoff`（第20章） |
| `__rdtsc` | タイムスタンプカウンタの読み出し。1 回の確保の時間（レイテンシ）の計測 | `BM_TraceLatency`（第13章） |
| `GetSystemCpuSetInformation` / `SetProcessDefaultCpuSets` / `SetThreadSelectedCpuSets` | ハイブリッドな CPU で、ベンチマークを P コアに固定する | `Benchmarks/main.cpp`（第13章） |
| `_aligned_malloc` / `_aligned_free` | アライメント付きの CRT の確保 | `MallocAllocator`（比較用）、グローバルな `new` の置き換え（第25章） |

## B.4 知っておくとよい API

本書では使いませんでしたが、ゲームのメモリ管理で役に立つ API です。

| API | 用途 |
|---|---|
| `VirtualAlloc2` / `MapViewOfFile3` | 予約の置き換え（placeholder）。リングバッファを 2 つの仮想アドレスに重ねて写す（ミラーリング）ときなどに使う |
| `VirtualProtect` | コミットしたページの保護属性を変える。解放したブロックを `PAGE_NOACCESS` にして、中身を残したまま解放後のアクセスを検出する（第26章の別解） |
| `VirtualLock` / `VirtualUnlock` | ページを物理メモリに固定し、ページアウトさせない |
| `PrefetchVirtualMemory` | 指定した範囲を、まとめて物理メモリに読み込む（ファイルを写したメモリで効果が大きい） |
| `OfferVirtualMemory` / `ReclaimVirtualMemory` / `DiscardVirtualMemory` | 中身を捨ててもよいページを OS に知らせる。メモリが足りないときに OS が回収できる（キャッシュ向き） |
| `GetLargePageMinimum` と `MEM_LARGE_PAGES` | ラージページ（2MB）。TLB のミスが減る。`SeLockMemoryPrivilege` の特権が必要で、物理メモリが連続して空いていないと失敗する |
| `GlobalMemoryStatusEx` | システム全体の物理メモリと、コミットの上限の量 |
| `GetProcessMemoryInfo`（`psapi.h`） | プロセスのワーキングセット、コミットの量（`PagefileUsage`、`PrivateUsage`）。第27章の報告と、OS から見た量を突き合わせるのに使う |
| `SetProcessWorkingSetSizeEx` | ワーキングセットの最小と最大を指定する |
| `HeapCreate` / `HeapAlloc` | Windows のヒープ。CRT の `malloc` もこの上に作られている。本書のアロケータとの比較の基準になる |

## B.5 よくある落とし穴

- **コミットチャージ**：コミットは、物理メモリに触れていなくても、システム全体のコミットの上限（物理メモリ + ページファイル）を消費する。起動時に大きな領域を全部コミットすると、ほかのアプリケーションが動いている PC では失敗することがある。本書の `CommitPolicy::OnDemand` は、このためにある
- **予約しすぎ**：予約は物理メモリを使わないが、ページテーブルのための管理情報はわずかに使う。数 TB の予約は避ける
- **ファーストタッチのコスト**：コミットしただけでは物理ページは割り当てられない。毎フレーム使う領域は、起動時に触れておく（`prefault`、第5章）
- **64KB の単位**：小さな予約を何度も行うと、64KB の単位に切り上げられたアドレス空間が無駄になる。本書のように、一度に大きく予約して切り分ける
- **デコミットのコスト**：`VirtualFree(MEM_DECOMMIT)` は、ページテーブルを書き換え、TLB を無効にするので、1 回数 µs かかる。毎フレーム何度も行わない（第26章の `GuardedPageAllocator` は 1 回 4.8µs）
