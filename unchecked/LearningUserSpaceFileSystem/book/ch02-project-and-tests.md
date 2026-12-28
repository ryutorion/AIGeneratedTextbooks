# 第2章　3環境で動くプロジェクトと最小のテスト

## この章で作るもの

前章のプログラムは、コンパイラを手で呼んで作りました。1ファイルならそれで足りますが、これからファイルは増え、3つのOSでビルドし、変更のたびにテストすることになります。

この章では、次のものを用意します。

- Windows、Linux、macOSで同じように使えるビルド設定
- 130行ほどの自作テスト機構
- OSに依存するコードが紛れ込んだら失敗する検査
- 3環境で自動的にビルドとテストを行う、GitHub Actionsの設定

必要なのはCMake 3.28以上と、次のどれかです。

| 環境 | コンパイラ |
|---|---|
| Windows | Visual Studio 2026（MSVC 14.52以上） |
| Linux | GCC 13以上、またはClang 19以上。加えてNinja |
| macOS | Xcode 16.3以上。加えてNinja |

Windowsの「Visual Studio 18 2026」という生成先を使うには、CMake 4.2以上が必要です。Visual Studioに付属するCMakeは、この条件を満たしています。

## 問題：「C++23でビルドする」と書いたのに

CMakeには、C++のバージョンを指定する決まった書き方があります。

```text
set(CMAKE_CXX_STANDARD 23)
```

これで終わりのはずですが、Windowsで実際に渡されるオプションを調べると、CMakeの版によって違いました。

| CMake | コンパイラに渡されたオプション | `_MSVC_LANG`の値 |
|---|---|---|
| 4.5.0 | `/std:c++23` | 202302 |
| 4.3.1（Visual Studio 2026 18.13に付属） | `/std:c++latest` | 202400 |

`/std:c++latest`は「C++23」ではなく「使える最新の機能すべて」という意味で、C++26の機能まで有効になります。Windowsではビルドできたのに、GCCではエラーになるコードを、気づかずに書いてしまいます。

ここから得られる教訓は2つです。

- 設定ファイルに書いたことではなく、**コンパイラに渡されたこと**を確かめる
- 前提が崩れたら、その場でビルドが止まるようにしておく

## 考え方：前提をコードに書く

2つ目の教訓を先に形にします。本書のすべてのヘッダーが読み込む`config.hpp`に、前提を`static_assert`で書いておきます。

`code/ch02/include/hako/config.hpp`：

```cpp
#pragma once
// 前提が崩れた環境では、実行時に壊れる前にコンパイルを止める。
#include <bit>
#include <climits>

#if defined(_MSVC_LANG)
static_assert(_MSVC_LANG == 202302L, "build with /std:c++23, not /std:c++latest");
#else
static_assert(__cplusplus >= 202100L, "build with -std=c++23"); // GCC 13は202100L
#endif

static_assert(CHAR_BIT == 8);
static_assert(std::endian::native == std::endian::little, "hako supports little-endian only");
```

GCC 13は、`-std=c++23`を指定しても`__cplusplus`が正式な値の`202302L`になりません。規格が完成する前の値`202100L`のままです。そのため、MSVCではちょうどの値を、ほかでは下限を確かめています。

**リトルエンディアン（little endian）**は、数値を下の桁から順にメモリに置く方式です。対象の3環境はすべてこの方式なので、本書はこれを前提にします。理由は第13章で説明します。

## 実装

### 段階1：ビルド設定

全体の設定です。

`code/ch02/CMakeLists.txt`：

```cmake
cmake_minimum_required(VERSION 3.28)
project(hako LANGUAGES CXX)

include(cmake/HakoOptions.cmake)

add_library(hako STATIC
  src/version.cpp
)
target_include_directories(hako PUBLIC include)
hako_set_options(hako)

enable_testing()
add_subdirectory(tests)
```

ライブラリの中身は、まだバージョンを返す関数だけです。

`code/ch02/include/hako/version.hpp`：

```cpp
#pragma once
#include "hako/config.hpp"

#include <string_view>

namespace hako {

std::string_view version();

} // namespace hako
```

`code/ch02/src/version.cpp`：

```cpp
#include "hako/version.hpp"

namespace hako {

std::string_view version() {
    return "0.1.0";
}

} // namespace hako
```

コンパイルオプションは、別のファイルにまとめます。

`code/ch02/cmake/HakoOptions.cmake`：

```cmake
# すべてのターゲットに共通のコンパイル設定。
option(HAKO_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
set(HAKO_SANITIZE "" CACHE STRING "Sanitizers to enable, e.g. address,undefined")

set(CMAKE_CXX_SCAN_FOR_MODULES OFF) # C++モジュールは使わない
find_package(Threads REQUIRED)

function(hako_set_options target)
  target_link_libraries(${target} PUBLIC Threads::Threads)
  if(MSVC)
    # CMAKE_CXX_STANDARDに任せると、CMakeの版によって/std:c++latestが渡される。
    target_compile_options(${target} PUBLIC /std:c++23)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /EHsc)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    if(HAKO_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
    if(HAKO_SANITIZE)
      target_compile_options(${target} PRIVATE /fsanitize=${HAKO_SANITIZE})
      target_link_options(${target} PRIVATE /INCREMENTAL:NO)
    endif()
  else()
    set_target_properties(${target} PROPERTIES
      CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(HAKO_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
    if(HAKO_SANITIZE)
      target_compile_options(${target} PRIVATE
        -fsanitize=${HAKO_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
      target_link_options(${target} PRIVATE -fsanitize=${HAKO_SANITIZE})
    endif()
  endif()
endfunction()

# テストを登録する。MSVCのAddressSanitizerはDLLを使うので、cl.exeの場所をPATHに足す。
function(hako_add_test name)
  add_test(NAME ${name} COMMAND ${ARGN})
  set_tests_properties(${name} PROPERTIES TIMEOUT 120)
  if(MSVC AND HAKO_SANITIZE)
    cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH compiler_dir)
    set_tests_properties(${name} PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${compiler_dir}")
  endif()
endfunction()
```

要点を拾います。

- **MSVCには`/std:c++23`を直接渡す。** これで、どの版のCMakeでも同じ結果になります
- **`/utf-8`**は、ソースコードと実行時の文字列をUTF-8として扱う指定です。日本語版Windowsでは、付けないとコメントの日本語が誤って解釈されることがあります
- **`/permissive-`**は、MSVC独自の緩い解釈をやめさせ、ほかのコンパイラとの差を減らします
- **サニタイザー（sanitizer）**は、範囲外アクセスやデータ競合を実行時に見つける仕組みです。`HAKO_SANITIZE`で切り替えます
- **`_CRT_SECURE_NO_WARNINGS`**は、標準の`std::fopen`にMSVCが出す警告を止めます。次章で使います

### 段階2：プリセット

**CMakeのプリセット（CMake Presets）**は、設定の組に名前を付けて保存する仕組みです。長いコマンドを覚える代わりに、`msvc-release`のような名前で呼び出せます。Visual Studioの「フォルダーを開く」でも、このファイルが使われます。

`code/ch02/CMakePresets.json`：

```json
{
  "version": 6,
  "cmakeMinimumRequired": { "major": 3, "minor": 28, "patch": 0 },
  "configurePresets": [
    { "name": "base", "hidden": true, "binaryDir": "${sourceDir}/out/${presetName}" },
    {
      "name": "msvc",
      "inherits": "base",
      "generator": "Visual Studio 18 2026",
      "architecture": "x64",
      "condition": { "type": "equals", "lhs": "${hostSystemName}", "rhs": "Windows" }
    },
    {
      "name": "msvc-asan",
      "inherits": "msvc",
      "cacheVariables": { "HAKO_SANITIZE": "address" }
    },
    {
      "name": "unix",
      "hidden": true,
      "inherits": "base",
      "generator": "Ninja Multi-Config",
      "condition": { "type": "notEquals", "lhs": "${hostSystemName}", "rhs": "Windows" }
    },
    { "name": "gcc", "inherits": "unix", "cacheVariables": { "CMAKE_CXX_COMPILER": "g++" } },
    { "name": "clang", "inherits": "unix", "cacheVariables": { "CMAKE_CXX_COMPILER": "clang++" } },
    { "name": "clang-asan", "inherits": "clang", "cacheVariables": { "HAKO_SANITIZE": "address,undefined" } },
    { "name": "clang-tsan", "inherits": "clang", "cacheVariables": { "HAKO_SANITIZE": "thread" } }
  ],
  "buildPresets": [
    { "name": "msvc-debug", "configurePreset": "msvc", "configuration": "Debug" },
    { "name": "msvc-release", "configurePreset": "msvc", "configuration": "Release" },
    { "name": "msvc-asan", "configurePreset": "msvc-asan", "configuration": "RelWithDebInfo" },
    { "name": "gcc-debug", "configurePreset": "gcc", "configuration": "Debug" },
    { "name": "gcc-release", "configurePreset": "gcc", "configuration": "Release" },
    { "name": "clang-debug", "configurePreset": "clang", "configuration": "Debug" },
    { "name": "clang-release", "configurePreset": "clang", "configuration": "Release" },
    { "name": "clang-asan", "configurePreset": "clang-asan", "configuration": "RelWithDebInfo" },
    { "name": "clang-tsan", "configurePreset": "clang-tsan", "configuration": "RelWithDebInfo" }
  ],
  "testPresets": [
    { "name": "show", "hidden": true, "output": { "outputOnFailure": true } },
    { "name": "msvc-debug", "inherits": "show", "configurePreset": "msvc", "configuration": "Debug" },
    { "name": "msvc-release", "inherits": "show", "configurePreset": "msvc", "configuration": "Release" },
    { "name": "msvc-asan", "inherits": "show", "configurePreset": "msvc-asan", "configuration": "RelWithDebInfo" },
    { "name": "gcc-debug", "inherits": "show", "configurePreset": "gcc", "configuration": "Debug" },
    { "name": "gcc-release", "inherits": "show", "configurePreset": "gcc", "configuration": "Release" },
    { "name": "clang-debug", "inherits": "show", "configurePreset": "clang", "configuration": "Debug" },
    { "name": "clang-release", "inherits": "show", "configurePreset": "clang", "configuration": "Release" },
    { "name": "clang-asan", "inherits": "show", "configurePreset": "clang-asan", "configuration": "RelWithDebInfo" },
    { "name": "clang-tsan", "inherits": "show", "configurePreset": "clang-tsan", "configuration": "RelWithDebInfo" }
  ]
}
```

`base`、`unix`、`show`は、`hidden`が付いた共通部品です。残りが実際に使うもので、次の3つの使い道に分かれます。

| 名前 | 使い道 |
|---|---|
| `*-debug`、`*-release` | 普段のビルドと、性能の測定 |
| `*-asan` | メモリの誤用を見つける。MSVCとClang |
| `*-tsan` | データ競合を見つける。Clangだけ |

MSVCではThreadSanitizerが使えないので、データ競合の検査はLinuxかmacOSで行います。

### 段階3：テスト機構

外部ライブラリを使わないので、テストの仕組みも作ります。ほしい機能は多くありません。テストを名前付きで登録できること、失敗した式と場所が分かること、1件でも失敗したら終了コードが0以外になること。これだけです。

`code/ch02/tests/test.hpp`：

```cpp
#pragma once
// 最小のテスト機構。HAKO_TESTで登録し、CHECK系で確かめる。
#include <format>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace hako::test {

struct Case {
    std::string_view name;
    void (*run)();
};

std::vector<Case>& cases();
bool report(bool ok, std::string_view expression, std::string_view detail, const char* file,
            int line);

struct Registrar {
    Registrar(std::string_view name, void (*run)()) { cases().push_back({name, run}); }
};

template <class T>
std::string show(const T& value) {
    if constexpr (std::is_default_constructible_v<std::formatter<T>>) {
        return std::format("{}", value);
    } else {
        return "?";
    }
}

template <class A, class B>
bool report_equal(const A& a, const B& b, std::string_view expression, const char* file, int line) {
    const bool ok = a == b;
    return report(ok, expression, ok ? "" : show(a) + " vs " + show(b), file, line);
}

} // namespace hako::test

#define HAKO_CONCAT_(a, b) a##b
#define HAKO_CONCAT(a, b) HAKO_CONCAT_(a, b)

#define HAKO_TEST(name)                                                                            \
    static void HAKO_CONCAT(hako_test_, __LINE__)();                                               \
    static const ::hako::test::Registrar HAKO_CONCAT(hako_registrar_, __LINE__){                   \
        name, &HAKO_CONCAT(hako_test_, __LINE__)};                                                 \
    static void HAKO_CONCAT(hako_test_, __LINE__)()

// 失敗を記録して続ける
#define CHECK(expression)                                                                          \
    static_cast<void>(                                                                             \
        ::hako::test::report(static_cast<bool>(expression), #expression, "", __FILE__, __LINE__))
#define CHECK_EQ(a, b)                                                                             \
    static_cast<void>(::hako::test::report_equal((a), (b), #a " == " #b, __FILE__, __LINE__))

// 失敗したら、そのテストを打ち切る
#define REQUIRE(expression)                                                                        \
    do {                                                                                           \
        if (!::hako::test::report(static_cast<bool>(expression), #expression, "", __FILE__,        \
                                  __LINE__))                                                       \
            return;                                                                                \
    } while (false)
```

`HAKO_TEST`は、関数の宣言、登録用オブジェクトの定義、関数の本体の始まり、の3つに展開されます。登録用オブジェクトは`main`より前に作られるので、テストを書くだけで一覧に載ります。

`CHECK`は失敗しても続け、`REQUIRE`はそのテストを打ち切ります。「ファイルが開けた」のように、成り立たないと先へ進めない条件には`REQUIRE`を使います。

実行する側です。

`code/ch02/tests/main.cpp`：

```cpp
#include "test.hpp"

#include <cstdio>

namespace hako::test {

namespace {
int failures = 0;
}

std::vector<Case>& cases() {
    static std::vector<Case> all; // 登録は他のファイルの初期化中に始まるので、関数の中に置く
    return all;
}

bool report(bool ok, std::string_view expression, std::string_view detail, const char* file,
            int line) {
    if (!ok) {
        ++failures;
        std::puts(std::format("  {}({}): FAILED: {} {}", file, line, expression, detail).c_str());
    }
    return ok;
}

} // namespace hako::test

int main(int argc, char** argv) {
    using namespace hako::test;
    const std::string_view filter = argc > 1 ? argv[1] : "";
    int ran = 0;
    int failed = 0;
    for (const Case& c : cases()) {
        if (!c.name.contains(filter)) {
            continue;
        }
        const int before = failures;
        c.run();
        ++ran;
        failed += failures != before;
        std::puts(std::format("[{}] {}", failures == before ? " ok " : "FAIL", c.name).c_str());
    }
    std::puts(std::format("{} run, {} failed", ran, failed).c_str());
    if (ran == 0) {
        return 2; // 名前の打ち間違いを成功と見なさない
    }
    return failed == 0 ? 0 : 1;
}
```

`cases()`が関数の中に`static`変数を置いているのは、初期化の順序のためです。別々の`.cpp`にあるグローバル変数は、どれが先に初期化されるか決まっていません。関数の中に置けば、最初に呼ばれたときに必ず作られます。

表示を英語にしているのは、Windowsのコンソールの文字コードがUTF-8とは限らず、日本語が化けることがあるためです。

### 段階4：テスト機構をテストする

テスト機構が壊れていて、いつも「成功」と報告していたら、どうなるでしょうか。以後のテストはすべて無意味になります。そこで、必ず失敗するテストを用意します。

`code/ch02/tests/selftest_failing.cpp`：

```cpp
// テスト機構が失敗を見逃さないことを確かめるための、必ず失敗するテスト。
#include "test.hpp"

HAKO_TEST("this test fails on purpose") {
    CHECK_EQ(1 + 1, 3);
}
```

これを`WILL_FAIL`、つまり「失敗したら合格」として登録します。

`code/ch02/tests/CMakeLists.txt`：

```cmake
add_executable(hako-tests
  main.cpp
  version_test.cpp
)
target_link_libraries(hako-tests PRIVATE hako)
hako_set_options(hako-tests)
hako_add_test(unit hako-tests)

# テスト機構そのもののテスト：失敗と「0件実行」が、失敗として報告されること
add_executable(hako-selftest main.cpp selftest_failing.cpp)
target_link_libraries(hako-selftest PRIVATE hako)
hako_set_options(hako-selftest)
hako_add_test(selftest_reports_failure hako-selftest)
hako_add_test(selftest_rejects_empty_run hako-selftest no-such-test)
set_tests_properties(selftest_reports_failure selftest_rejects_empty_run PROPERTIES WILL_FAIL TRUE)

set(check_script "${PROJECT_SOURCE_DIR}/cmake/check_portability.cmake")
hako_add_test(portability
  "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}" -P "${check_script}")
hako_add_test(portability_detects_violation
  "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/portability_bad" -P "${check_script}")
set_tests_properties(portability_detects_violation PROPERTIES WILL_FAIL TRUE)
```

`selftest_rejects_empty_run`も同じ考え方です。存在しないテスト名を渡したとき、「0件実行、失敗0件」を成功と報告しないことを確かめます。名前を打ち間違えたまま、テストしたつもりになる事故を防げます。

### 段階5：OS依存の検査

本書では、OS別のコードを`platform/`だけに置き、それは第51章まで登場しません。約束は、機械に確かめさせないと守れないものです。

`code/ch02/cmake/check_portability.cmake`：

```cmake
# OS依存のコードがplatform/の外にないことを確かめる。
# 使い方: cmake -DROOT=<調べるディレクトリ> -P check_portability.cmake
if(NOT ROOT)
  message(FATAL_ERROR "ROOT is not set")
endif()

string(CONCAT forbidden
  "#[ \t]*include[ \t]*<(windows\\.h|winsock2\\.h|io\\.h|direct\\.h|unistd\\.h|fcntl\\.h|"
  "pthread\\.h|dirent\\.h|sys/[^>]*|mach/[^>]*|linux/[^>]*)>"
  "|_WIN32|_WIN64|__linux__|__APPLE__|__unix__")

set(sources "")
foreach(dir include src tests bench examples tools)
  file(GLOB_RECURSE found RELATIVE "${ROOT}"
    "${ROOT}/${dir}/*.hpp" "${ROOT}/${dir}/*.cpp" "${ROOT}/${dir}/*.h")
  list(APPEND sources ${found})
endforeach()

set(checked 0)
set(errors 0)
foreach(path IN LISTS sources)
  if(path MATCHES "(^|/)(platform|fixtures)/")
    continue()
  endif()
  math(EXPR checked "${checked} + 1")
  file(STRINGS "${ROOT}/${path}" lines REGEX "${forbidden}")
  foreach(line IN LISTS lines)
    message(NOTICE "${path}: ${line}")
    math(EXPR errors "${errors} + 1")
  endforeach()
endforeach()

if(checked EQUAL 0)
  message(FATAL_ERROR "no source files under ${ROOT}")
endif()
if(errors GREATER 0)
  message(FATAL_ERROR "${errors} platform-dependent line(s) outside platform/")
endif()
message(STATUS "portability check passed: ${checked} files")
```

CMakeには、スクリプトとして単独で動かす`-P`という使い方があります。これなら3環境で追加の道具がいりません。

この検査にも、わざと違反させたファイルを用意しました。

`code/ch02/tests/fixtures/portability_bad/src/bad.cpp`：

```cpp
#include <windows.h>
```

`portability_detects_violation`は、この違反が見つかることを確かめるテストです。

## 動かして確かめる

`code/ch02`で、次の3つを順に実行します。

```powershell
cmake --preset msvc
```

```powershell
cmake --build --preset msvc-release
```

```powershell
ctest --preset msvc-release
```

Linuxでは`msvc`を`gcc`か`clang`に、macOSでは`clang`に読み替えてください。macOSの`clang++`はApple Clangです。

テストの結果は次のようになります。時間は環境によって変わります。

```text
Test project .../code/ch02/out/msvc
    Start 1: unit
1/5 Test #1: unit .............................   Passed    0.01 sec
    Start 2: selftest_reports_failure
2/5 Test #2: selftest_reports_failure .........   Passed    0.01 sec
    Start 3: selftest_rejects_empty_run
3/5 Test #3: selftest_rejects_empty_run .......   Passed    0.01 sec
    Start 4: portability
4/5 Test #4: portability ......................   Passed    0.02 sec
    Start 5: portability_detects_violation
5/5 Test #5: portability_detects_violation ....   Passed    0.02 sec

100% tests passed out of 5

Total Test time (real) =   0.07 sec
```

Visual Studioを使う場合は、「フォルダーを開く」で`code/ch02`を開き、構成の一覧からプリセットを選びます。

自作の機構が失敗をどう表示するかも見ておきましょう。

```powershell
.\out\msvc\tests\Release\hako-selftest.exe
```

```text
  code\ch02\tests\selftest_failing.cpp(5): FAILED: 1 + 1 == 3 2 vs 3
[FAIL] this test fails on purpose
1 run, 1 failed
```

式、期待と違った値、ファイルと行番号がそろっています。

### CI

リポジトリの直下に、GitHub Actionsの設定[.github/workflows/ci.yml](../.github/workflows/ci.yml)を置きました。変更を送るたびに、各章のコードを3つのOSでビルドし、テストします。手元に1種類のOSしかなくても、残りの2つで壊れていないかを確かめられます。

この設定は、執筆時点ではまだ実行していません。検証の状況は[VERIFICATION.md](../docs/VERIFICATION.md)に記録しています。

## 設計を振り返る

**なぜGoogleTestやCatch2を使わないのか。** 実際の製品なら、使うほうがよいでしょう。失敗の表示も、テストの選択も、並列実行も充実しています。本書が自作するのは、外部のものを何も入れずに全章をビルドできるようにするためと、必要な機能が少ないためです。テストの数が増えて共通の準備処理やパラメーター化がほしくなったら、既製品に移る時期です。

**なぜプリセットの生成先がWindowsだけ違うのか。** WindowsでもNinjaは使えます。ただしその場合、コンパイラの場所を設定した専用のコマンドプロンプトから起動しなければなりません。Visual Studioを生成先にすれば、普通のPowerShellから使えます。ビルドの速さを優先するなら、Ninjaが勝ちます。

残っている制約もあります。

- テスト機構は、複数のスレッドから`CHECK`を呼ぶことを考えていません。スレッドが登場する第34章で直します
- 移植性の検査は文字列を探すだけです。例えば、マクロを経由したOS分岐は見逃します

## 演習

1. **確認**：`config.hpp`で、自分の環境に当たるほうの値（MSVCなら`202302L`、ほかは`202100L`）を`202400L`に変えてビルドし、エラーの出方を確かめてください。確かめたら元に戻します。
2. **改造**：`CHECK_EQ`に合わせて、`a < b`を確かめて両方の値を表示する`CHECK_LT`を加えてください。
3. **設計**：現在の実行プログラムは、テストが例外を投げると、残りのテストを実行せずに終わります。続けるようにすべきでしょうか。利点と欠点を挙げてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [CMake文書：cmake-presets(7)](https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html)
- [Microsoft Learn：CMake Presetsを使った構成とビルド](https://learn.microsoft.com/en-us/cpp/build/cmake-presets-vs)
- [C++ Team Blog：MSVC Build Tools 14.52](https://devblogs.microsoft.com/cppblog/msvc-build-tools-version-14-52-now-generally-available/)
- [Microsoft Learn：AddressSanitizer](https://learn.microsoft.com/en-us/cpp/sanitizers/asan)
