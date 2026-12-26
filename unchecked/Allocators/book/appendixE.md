# 付録E 参考文献・参考資料

[← 付録D：用語集](appendixD.md) ｜ [目次へ戻る](README.md)

本書を書くうえで参考にした、またはさらに学ぶのに役立つ資料です。ウェブの資料は、URL が変わることがあるので、題名で検索してください。

## E.1 アロケータの理論とアルゴリズム

- Donald E. Knuth, *The Art of Computer Programming, Volume 1: Fundamental Algorithms*, 3rd ed., Addison-Wesley, 1997.
  2.5 節「Dynamic Storage Allocation」で、境界タグ（第12章）とバディシステム（第14章）を解説している。アロケータの古典
- Paul R. Wilson, Mark S. Johnstone, Michael Neely, David Boles, "Dynamic Storage Allocation: A Survey and Critical Review", *International Workshop on Memory Management* (IWMM), 1995.
  First-Fit、Best-Fit などの探し方と断片化についての、今も読まれる総説（第12章、第29章）
- Miguel Masmano, Ismael Ripoll, Alfons Crespo, Jorge Real, "TLSF: a New Dynamic Memory Allocator for Real-Time Systems", *Euromicro Conference on Real-Time Systems* (ECRTS), 2004.
  第13章の TLSF の原論文
- Jeff Bonwick, "The Slab Allocator: An Object-Caching Kernel Memory Allocator", *USENIX Summer Technical Conference*, 1994.
  サイズクラス（スラブ）アロケータの原点（第15章）

## E.2 マルチスレッドのアロケータ

- Emery D. Berger, Kathryn S. McKinley, Robert D. Blumofe, Paul R. Wilson, "Hoard: A Scalable Memory Allocator for Multithreaded Applications", *ASPLOS*, 2000.
  スレッドごとのヒープと、フォールスシェアリングの問題（第18章、第21章）
- Jason Evans, "A Scalable Concurrent malloc(3) Implementation for FreeBSD", *BSDCan*, 2006.
  jemalloc の設計。アリーナを複数に分ける考え方（第18章のシャーディング）
- Daan Leijen, Benjamin Zorn, Leonardo de Moura, "Mimalloc: Free List Sharding in Action", *Microsoft Research Technical Report* MSR-TR-2019-18, 2019.
  ページごとのフリーリストと、スレッドをまたぐ解放の扱い（第21章）
- TCMalloc（Google）の設計ドキュメント。スレッドキャッシュ（現在は CPU ごとのキャッシュ）と中央のフリーリストの構成（第21章）
- R. Kent Treiber, "Systems Programming: Coping with Parallelism", IBM Research Report RJ 5118, 1986.
  ロックフリーのスタック（Treiber スタック）の出典（第20章）
- Maurice Herlihy, Nir Shavit, Victor Luchangco, Michael Spear, *The Art of Multiprocessor Programming*, 2nd ed., Morgan Kaufmann, 2020.
  ロックフリーのデータ構造、ABA 問題、バックオフ（第17章、第20章）
- Anthony Williams, *C++ Concurrency in Action*, 2nd ed., Manning, 2019.
  C++ のメモリモデルとアトミックな操作（第17章）

## E.3 ゲームエンジンとメモリ

- Jason Gregory, *Game Engine Architecture*, 3rd ed., CRC Press, 2018.
  ゲームエンジンのメモリ管理（スタック、プール、ダブルバッファ、断片化）の章は、本書の多くの章の出発点
- Christian Gyrling, "Parallelizing the Naughty Dog Engine Using Fibers", *Game Developers Conference* (GDC), 2015.
  フレームとジョブに結びついたメモリの管理（第10章、第22章）
- Robert Nystrom, *Game Programming Patterns*, Genever Benning, 2014.
  「Object Pool」「Data Locality」の章（第11章、第28章）
- Richard Fabian, *Data-Oriented Design*, 2018.
  データの配置とキャッシュ、コンポーネントの配列（第28章）
- Stefan Reinalter, Molecular Musings のブログの「Memory allocation strategies」「Memory system」の連載。
  ゲーム向けのアロケータを、ポリシーで組み立てる設計（第18章、第26章）
- skypjack, 「ECS back and forth」の連載（EnTT の作者のブログ）。
  スパースセット（dense と sparse の配列）によるコンポーネントの格納（第28章）

## E.4 メモリとハードウェア

- Ulrich Drepper, "What Every Programmer Should Know About Memory", 2007.
  キャッシュ、TLB、NUMA、メモリの帯域（第3章）
- Intel, *Intel 64 and IA-32 Architectures Optimization Reference Manual*.
  キャッシュライン、`PAUSE` 命令、ハイブリッドな CPU（P コアと E コア）
- Pavel Yosifovich, Alex Ionescu, Mark E. Russinovich, David A. Solomon, *Windows Internals, Part 1*, 7th ed., Microsoft Press, 2017.
  Windows の仮想メモリ（予約、コミット、ワーキングセット、ページヒープ）の内部（第5章、付録B）

## E.5 C++ の標準と提案

- ISO/IEC 14882:2024, *Programming languages — C++*（C++23）
- P0323, "std::expected"（第4章、第5章）
- P0401, "Providing size feedback in the Allocator interface"（`allocate_at_least`、第24章）
- P0627, "Function to mark unreachable code"（`std::unreachable`、第4章）
- P0881, "A Proposal to add stacktrace library"（`std::stacktrace`、第26章）
- P1774, "Portable assumptions"（`[[assume]]`、第4章）
- P2590, "Explicit lifetime management"（`std::start_lifetime_as`、第3章）
- Andrei Alexandrescu, "std::allocator Is to Allocation what std::vector Is to Vexation", *CppCon*, 2015.
  ポリシーで組み立てるアロケータの設計（第18章、第24章）
- Pablo Halpern, John Lakos ほか、PMR（`std::pmr`）の提案と講演（第24章）

## E.6 ツールとライブラリ

- Microsoft Learn, "Memory Management"（Windows の仮想メモリの API。`VirtualAlloc`、`VirtualFree`、`VirtualQuery`）（付録B）
- Microsoft Learn, "AddressSanitizer"（MSVC の `/fsanitize=address` と、手動のポイズニングの API）（第2章、第26章）
- Konstantin Serebryany, Derek Bruening, Alexander Potapenko, Dmitry Vyukov, "AddressSanitizer: A Fast Address Sanity Checker", *USENIX Annual Technical Conference*, 2012.
  シャドウメモリによる検出の仕組み（第26章）
- GoogleTest（https://github.com/google/googletest）。本書の単体テスト（第6章）
- Google Benchmark（https://github.com/google/benchmark）。本書のベンチマーク（第6章）
- vcpkg（https://github.com/microsoft/vcpkg）。ライブラリの導入（第2章）
