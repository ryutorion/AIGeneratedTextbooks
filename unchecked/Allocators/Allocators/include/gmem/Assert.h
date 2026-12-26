#pragma once

#include "gmem/Config.h"

#include <cstdlib>
#include <source_location>
#include <utility>

namespace gmem {

// アサートに失敗したときの情報
struct AssertInfo
{
    const char* expression; // 失敗した条件式（文字列）
    const char* message;    // 追加のメッセージ（なければ nullptr）
    std::source_location location;
};

// アサートに失敗した後の動作
enum class AssertAction
{
    Break,    // デバッガで停止する（停止した後は続行できる）
    Abort,    // プログラムを異常終了させる
    Continue, // 何もせずに続行する（テストで使う）
};

// アサートに失敗したときに呼ばれる関数
using AssertHandler = AssertAction (*)(const AssertInfo& info);

// 標準のハンドラ：標準エラー出力にメッセージを書き、
// デバッガが接続されていれば Break、いなければ Abort を返す。
AssertAction DefaultAssertHandler(const AssertInfo& info);

// ハンドラを差し替え、以前のハンドラを返す。nullptr を渡すと標準のハンドラに戻る。
AssertHandler SetAssertHandler(AssertHandler handler) noexcept;
[[nodiscard]] AssertHandler GetAssertHandler() noexcept;

namespace detail {

// アサートの失敗を処理する。デバッガで停止すべきなら true を返す。
// 失敗はまれなので、呼び出し側のコードを小さく保つためにインライン展開させない。
GMEM_NOINLINE bool HandleAssertFailure(const char* expression, const char* message,
                                       std::source_location location);

// GMEM_ASSERT(expr) と GMEM_ASSERT(expr, "message") の両方を受け付けるための関数
constexpr const char* AssertMessage() noexcept
{
    return nullptr;
}
constexpr const char* AssertMessage(const char* message) noexcept
{
    return message;
}

} // namespace detail
} // namespace gmem

//------------------------------------------------------------------------------
// GMEM_ASSERT(expr)            条件が偽ならアサートに失敗する
// GMEM_ASSERT(expr, "message") メッセージ付き
//
// アサートが無効なビルドでは、式は評価されない（sizeof の中に置くだけ）。
// それでも式の中の変数は「使われた」ことになるので、未使用変数の警告は出ない。
//------------------------------------------------------------------------------

#if GMEM_ENABLE_ASSERTS

#define GMEM_ASSERT(expr, ...)                                                                 \
    do                                                                                         \
    {                                                                                          \
        if (!(expr)) [[unlikely]]                                                              \
        {                                                                                      \
            if (::gmem::detail::HandleAssertFailure(#expr,                                     \
                                                    ::gmem::detail::AssertMessage(__VA_ARGS__), \
                                                    std::source_location::current()))          \
            {                                                                                  \
                GMEM_DEBUG_BREAK();                                                            \
            }                                                                                  \
        }                                                                                      \
    } while (false)

#else

#define GMEM_ASSERT(expr, ...) \
    do                         \
    {                          \
        (void)sizeof(expr);    \
    } while (false)

#endif

//------------------------------------------------------------------------------
// GMEM_ASSUME(expr)
//   アサートが有効なビルドでは GMEM_ASSERT として確かめ、
//   無効なビルドでは [[assume]] としてコンパイラの最適化のヒントにする。
//   式が偽になると未定義動作なので、確実に成り立つ条件にだけ使う。
//
// GMEM_UNREACHABLE()
//   到達しないはずの場所に置く。
//------------------------------------------------------------------------------

#if GMEM_ENABLE_ASSERTS
#define GMEM_ASSUME(expr) GMEM_ASSERT(expr)
#define GMEM_UNREACHABLE()                                         \
    do                                                             \
    {                                                              \
        GMEM_ASSERT(false, "到達しないはずのコードに到達しました"); \
        std::abort();                                              \
    } while (false)
#else
#define GMEM_ASSUME(expr) [[assume(expr)]]
#define GMEM_UNREACHABLE() std::unreachable()
#endif
