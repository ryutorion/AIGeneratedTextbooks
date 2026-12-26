#pragma once

// gmem ライブラリ全体の設定。すべてのヘッダはまずこのファイルを読み込む。

//------------------------------------------------------------------------------
// 対応プラットフォーム
//------------------------------------------------------------------------------

#if !defined(_WIN64)
#error "gmem は x64 の Windows だけを対象にしています"
#endif

#if !defined(_MSVC_LANG) || _MSVC_LANG < 202302L
#error "gmem には C++23（/std:c++23preview 以降）が必要です"
#endif

//------------------------------------------------------------------------------
// ビルド構成（Build/Common.props で定義する。定義されていなければ _DEBUG から決める）
//------------------------------------------------------------------------------

#if !defined(GMEM_CONFIG_DEBUG) && !defined(GMEM_CONFIG_PROFILE) && !defined(GMEM_CONFIG_RELEASE)
#if defined(_DEBUG)
#define GMEM_CONFIG_DEBUG 1
#else
#define GMEM_CONFIG_RELEASE 1
#endif
#endif

#if !defined(GMEM_CONFIG_DEBUG)
#define GMEM_CONFIG_DEBUG 0
#endif
#if !defined(GMEM_CONFIG_PROFILE)
#define GMEM_CONFIG_PROFILE 0
#endif
#if !defined(GMEM_CONFIG_RELEASE)
#define GMEM_CONFIG_RELEASE 0
#endif

#if (GMEM_CONFIG_DEBUG + GMEM_CONFIG_PROFILE + GMEM_CONFIG_RELEASE) != 1
#error "GMEM_CONFIG_DEBUG / GMEM_CONFIG_PROFILE / GMEM_CONFIG_RELEASE のどれか1つだけを 1 にしてください"
#endif

//------------------------------------------------------------------------------
// 機能のスイッチ（コンパイラオプションで上書きできる）
//------------------------------------------------------------------------------

// アサート：Debug と Profile で有効
#if !defined(GMEM_ENABLE_ASSERTS)
#define GMEM_ENABLE_ASSERTS (GMEM_CONFIG_DEBUG || GMEM_CONFIG_PROFILE)
#endif

// デバッグ用の埋め尽くし：確保したメモリと解放したメモリを決まった値で埋める。Debug だけで有効
#if !defined(GMEM_ENABLE_DEBUG_FILL)
#define GMEM_ENABLE_DEBUG_FILL GMEM_CONFIG_DEBUG
#endif

// デバッグ用のアロケータ（第26章の MaybeDebugAllocator）：Debug だけで有効
#if !defined(GMEM_ENABLE_DEBUG_ALLOCATOR)
#define GMEM_ENABLE_DEBUG_ALLOCATOR GMEM_CONFIG_DEBUG
#endif

// メモリトラッキング（第27章の TrackedAllocator）：Debug と Profile で有効
#if !defined(GMEM_ENABLE_MEMORY_TRACKING)
#define GMEM_ENABLE_MEMORY_TRACKING (GMEM_CONFIG_DEBUG || GMEM_CONFIG_PROFILE)
#endif

//------------------------------------------------------------------------------
// コンパイラ固有の機能
//------------------------------------------------------------------------------

#define GMEM_FORCEINLINE __forceinline
#define GMEM_NOINLINE __declspec(noinline)
#define GMEM_DEBUG_BREAK() __debugbreak()
