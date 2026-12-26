# 第2章 開発環境の構築

[← 前章：なぜゲームには独自アロケータが必要なのか](chapter01.md) ｜ [目次へ戻る](README.md) ｜ [次章：メモリの基礎知識 →](chapter03.md)

本章では、本書を通して使う開発環境を作ります。章の終わりには、空に近いライブラリ・単体テスト・ベンチマークの3つのプロジェクトがビルドでき、テストとベンチマークが実行できる状態になります。

アロケータの開発では、正しさ（テスト）と速さ（ベンチマーク）の両方を常に確かめる必要があります。速いけれど壊れているアロケータにも、正しいけれど遅いアロケータにも価値はありません。最初にこの2つを簡単に回せる環境を作っておくことが、後の章の作業を大きく楽にします。

## 2.1 Visual Studio 2026 のインストールとワークロード

Visual Studio Installer で「**C++ によるデスクトップ開発**」ワークロードを選びます。右側の「インストールの詳細」で、次のコンポーネントが選ばれていることを確認してください。

| コンポーネント | 用途 |
|---|---|
| MSVC v145 - VS 2026 C++ x64/x86 ビルドツール（最新） | コンパイラ本体（プラットフォームツールセット `v145`） |
| Windows 11 SDK（最新） | Windows API のヘッダとライブラリ |
| vcpkg パッケージ マネージャー | GoogleTest と Google Benchmark の導入 |
| C++ AddressSanitizer | メモリ破壊の検出（[第23章](chapter23.md)、[第26章](chapter26.md)で使う） |
| Google Test 用テスト アダプター | テストエクスプローラーで GoogleTest を実行する |

Git も必要です。Visual Studio に同梱されている Git を使っても、別途インストールした Git for Windows を使ってもかまいません。

## 2.2 リポジトリの作成とソリューション構成（`.slnx`）

### リポジトリの作成

作業用のフォルダを作り、Git リポジトリを初期化します。本書では `Allocators` というフォルダ名を使います。

```bash
git init -b main
```

ビルドの出力や Visual Studio の作業ファイルをリポジトリに入れないように、`.gitignore` を作ります。

**`.gitignore`**（全文）

```text
# Visual Studio
.vs/
*.user
*.aps

# ビルド出力
Out/

# vcpkg（マニフェストモードのインストール先）
vcpkg_installed/
```


`.gitattributes` では改行コードを指定します。Visual Studio のプロジェクトファイルは CRLF にそろえておくと、Visual Studio で保存したときに差分が出ません。

**`.gitattributes`**（全文）

```text
* text=auto
*.slnx    text eol=crlf
*.vcxproj text eol=crlf
*.props   text eol=crlf
*.targets text eol=crlf
```


### ソリューション構成

本書では、1つのソリューションに3つのプロジェクトを置きます。

| プロジェクト | 種類 | 内容 |
|---|---|---|
| `Allocators` | 静的ライブラリ（`.lib`） | アロケータの本体。名前空間は `gmem` |
| `Tests` | コンソールアプリ | GoogleTest による単体テスト |
| `Benchmarks` | コンソールアプリ | Google Benchmark によるベンチマーク |

ライブラリを静的ライブラリにしたのは、アロケータの関数が呼び出し側に**インライン展開されやすく**するためです。アロケータは1フレームに何万回も呼ばれるので、関数呼び出しのコストも無視できません。速さが大切な関数はヘッダに書き、それ以外を `.cpp` に書きます。

Visual Studio 2026 では、ソリューションファイルに新しい XML 形式の `.slnx` を使えます。従来の `.sln` と比べて短く、人が読んで編集できるので、差分のレビューもしやすくなります。

**`Allocators.slnx`**（新規）

```xml
<Solution>
  <Configurations>
    <BuildType Name="Debug" />
    <BuildType Name="Profile" />
    <BuildType Name="Release" />
    <Platform Name="x64" />
  </Configurations>
  <Folder Name="/Build/">
    <File Path="Build/Common.props" />
    <File Path="Directory.Build.props" />
    <File Path="Directory.Build.targets" />
    <File Path="vcpkg-configuration.json" />
    <File Path="vcpkg.json" />
  </Folder>
  <Project Path="Allocators/Allocators.vcxproj" />
  <Project Path="Benchmarks/Benchmarks.vcxproj" />
  <Project Path="Tests/Tests.vcxproj" />
</Solution>
```


`Configurations` で、構成（`Debug` / `Profile` / `Release`）とプラットフォーム（`x64`）を宣言しています。構成の違いは2.5節で説明します。本書は 64 ビットのみを対象にするので、`x86` は作りません。

`Build` フォルダには、ビルド設定のファイルをまとめて表示しています。これはソリューションエクスプローラーでの見た目のためだけのもので、ビルドには影響しません。

## 2.3 vcpkg マニフェストモードによる GoogleTest・Google Benchmark の導入

### マニフェストファイルの作成

vcpkg のマニフェストモードでは、プロジェクトが使うライブラリを `vcpkg.json` に書いておくと、ビルドのときに自動でダウンロード・ビルド・インストールされます。ライブラリのバージョンがリポジトリに記録されるので、どの PC でも同じ環境が再現できます。

Visual Studio の「ツール」→「コマンドライン」→「開発者用 PowerShell」を開き、リポジトリのルートで次のコマンドを実行します。

```powershell
vcpkg new --application
```

```powershell
vcpkg add port gtest benchmark
```

1つ目のコマンドで `vcpkg.json` と `vcpkg-configuration.json` が作られ、2つ目のコマンドで依存ライブラリが追加されます。

**`vcpkg.json`**（新規）

```json
{
  "dependencies": [
    "gtest",
    "benchmark"
  ]
}
```


**`vcpkg-configuration.json`**（新規）

```json
{
  "default-registry": {
    "kind": "git",
    "baseline": "1460b31b08c42cc2e9ac2c79f45ec8707e2675e2",
    "repository": "https://github.com/microsoft/vcpkg"
  }
}
```


`baseline` は、vcpkg のポート（ライブラリのビルド方法）一覧のどの時点を使うかを表す Git のコミット ID です。これを固定することで、ライブラリのバージョンが勝手に変わらなくなります。値はコマンドを実行した時点の最新になるので、読者の環境では本書と違う値になります。そのままでかまいません。

### MSBuild から vcpkg を使う設定

vcpkg を MSBuild（Visual Studio のビルドシステム）から使う方法は2つあります。

1. `vcpkg integrate install` を実行して、PC のユーザー全体に設定する
2. プロジェクト側で vcpkg の設定ファイルを読み込む

本書では2の方法を使います。リポジトリを clone するだけでビルドでき、PC ごとの設定が要らないからです。

MSBuild は、プロジェクトファイルのあるフォルダから親フォルダへさかのぼって `Directory.Build.props` と `Directory.Build.targets` を探し、見つかれば自動で読み込みます。`.props` はプロジェクトの設定より**前**に、`.targets` は**後**に読み込まれます。リポジトリのルートに置けば、すべてのプロジェクトに同じ設定が入ります。

**`Directory.Build.props`**（新規）

```xml
<?xml version="1.0" encoding="utf-8"?>
<!--
  すべてのプロジェクトで、プロジェクトファイルより先に読み込まれる設定。
  vcpkg のマニフェストモードと AddressSanitizer の切り替えを行う。
-->
<Project>
  <PropertyGroup Label="vcpkg">
    <!-- 環境変数 VCPKG_ROOT があればそれを、なければ Visual Studio 同梱の vcpkg を使う -->
    <VcpkgRoot Condition="'$(VcpkgRoot)' == '' and '$(VCPKG_ROOT)' != ''">$(VCPKG_ROOT)</VcpkgRoot>
    <VcpkgRoot Condition="'$(VcpkgRoot)' == ''">$(VsInstallRoot)\VC\vcpkg</VcpkgRoot>
    <VcpkgRoot>$([MSBuild]::EnsureTrailingSlash('$(VcpkgRoot)'))</VcpkgRoot>
    <!-- vcpkg.json に従ってライブラリをインストールする -->
    <VcpkgEnableManifest>true</VcpkgEnableManifest>
    <!-- 「vcpkg integrate install」によるユーザー全体の設定と二重に読み込まないようにする -->
    <VCPkgLocalAppDataDisabled>true</VCPkgLocalAppDataDisabled>
  </PropertyGroup>

  <PropertyGroup Label="AddressSanitizer">
    <!-- msbuild /p:GmemAsan=true で AddressSanitizer を有効にする -->
    <EnableASAN Condition="'$(GmemAsan)' == 'true'">true</EnableASAN>
  </PropertyGroup>

  <Import Project="$(VcpkgRoot)scripts\buildsystems\msbuild\vcpkg.props"
          Condition="Exists('$(VcpkgRoot)scripts\buildsystems\msbuild\vcpkg.props')" />
</Project>
```


**`Directory.Build.targets`**（新規）

```xml
<?xml version="1.0" encoding="utf-8"?>
<!-- すべてのプロジェクトで、プロジェクトファイルの最後に読み込まれる設定 -->
<Project>
  <Import Project="$(VcpkgRoot)scripts\buildsystems\msbuild\vcpkg.targets"
          Condition="Exists('$(VcpkgRoot)scripts\buildsystems\msbuild\vcpkg.targets')" />
</Project>
```


ポイントは次のとおりです。

- `VcpkgRoot` には、環境変数 `VCPKG_ROOT` があればそれを使い、なければ Visual Studio に同梱の vcpkg（`$(VsInstallRoot)\VC\vcpkg`）を使います。`VsInstallRoot` は MSBuild が自動で定義するプロパティです。
- `VcpkgEnableManifest` を `true` にすると、ビルドの前に `vcpkg.json` に従ってライブラリがインストールされます。インストール先はルートの `vcpkg_installed` フォルダです（`.gitignore` で除外済み）。
- `VCPkgLocalAppDataDisabled` は、読者が過去に `vcpkg integrate install` を実行していた場合に、設定が二重に読み込まれるのを防ぎます。
- `GmemAsan` は本書独自のプロパティで、AddressSanitizer を有効にするスイッチです（2.5節）。

vcpkg の MSBuild 連携は、インストール先の `.lib` を**すべて自動でリンク**し、`.dll` を出力フォルダへ自動でコピーします。そのため、プロジェクトファイルに GoogleTest のライブラリ名を書く必要はありません。

## 2.4 共通プロパティシートと C++23 の設定

コンパイラの設定は、3つのプロジェクトでほぼ同じです。各プロジェクトに同じ設定を書くと、変更のたびに3か所を直すことになります。そこで、共通の設定を**プロパティシート**（`.props` ファイル）にまとめ、各プロジェクトから読み込みます。

**`Build/Common.props`**（新規）

```xml
<?xml version="1.0" encoding="utf-8"?>
<!--
  全プロジェクト共通のコンパイラ・リンカ設定（プロパティシート）。
  各 .vcxproj の PropertySheets から読み込む。
-->
<Project>
  <PropertyGroup>
    <GmemRoot>$([MSBuild]::NormalizeDirectory('$(MSBuildThisFileDirectory)..'))</GmemRoot>
    <OutDir>$(GmemRoot)Out\bin\$(Platform)\$(Configuration)\</OutDir>
    <IntDir>$(GmemRoot)Out\obj\$(ProjectName)\$(Platform)\$(Configuration)\</IntDir>
  </PropertyGroup>

  <!-- AddressSanitizer はインクリメンタルリンクと相性が悪い -->
  <PropertyGroup Condition="'$(EnableASAN)' == 'true'">
    <LinkIncremental>false</LinkIncremental>
  </PropertyGroup>

  <!-- すべての構成に共通する設定 -->
  <ItemDefinitionGroup>
    <ClCompile>
      <LanguageStandard>stdcpp23</LanguageStandard>
      <ConformanceMode>true</ConformanceMode>
      <WarningLevel>Level4</WarningLevel>
      <TreatWarningAsError>true</TreatWarningAsError>
      <!-- <...> で読み込むヘッダ（GoogleTest など）は外部ヘッダとして警告を出さない -->
      <TreatAngleIncludeAsExternal>true</TreatAngleIncludeAsExternal>
      <ExternalWarningLevel>TurnOffAllWarnings</ExternalWarningLevel>
      <MultiProcessorCompilation>true</MultiProcessorCompilation>
      <AdditionalOptions>/utf-8 /Zc:__cplusplus /Zc:preprocessor %(AdditionalOptions)</AdditionalOptions>
      <AdditionalIncludeDirectories>$(GmemRoot)Allocators\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <PreprocessorDefinitions>NOMINMAX;WIN32_LEAN_AND_MEAN;%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <BasicRuntimeChecks Condition="'$(EnableASAN)' == 'true'">Default</BasicRuntimeChecks>
    </ClCompile>
    <Link>
      <GenerateDebugInformation>true</GenerateDebugInformation>
    </Link>
  </ItemDefinitionGroup>

  <!-- Debug: 最適化なし。アサートとデバッグ機能をすべて有効にする -->
  <ItemDefinitionGroup Condition="'$(Configuration)' == 'Debug'">
    <ClCompile>
      <Optimization>Disabled</Optimization>
      <PreprocessorDefinitions>_DEBUG;GMEM_CONFIG_DEBUG=1;%(PreprocessorDefinitions)</PreprocessorDefinitions>
    </ClCompile>
  </ItemDefinitionGroup>

  <!-- Profile: 最適化あり。アサートと計測機能は残す -->
  <ItemDefinitionGroup Condition="'$(Configuration)' == 'Profile'">
    <ClCompile>
      <Optimization>MaxSpeed</Optimization>
      <IntrinsicFunctions>true</IntrinsicFunctions>
      <FunctionLevelLinking>true</FunctionLevelLinking>
      <PreprocessorDefinitions>NDEBUG;GMEM_CONFIG_PROFILE=1;%(PreprocessorDefinitions)</PreprocessorDefinitions>
    </ClCompile>
    <Link>
      <EnableCOMDATFolding>true</EnableCOMDATFolding>
      <OptimizeReferences>true</OptimizeReferences>
    </Link>
  </ItemDefinitionGroup>

  <!-- Release: 最適化あり。アサートとデバッグ機能をすべて外す（ベンチマークはこの構成で測る） -->
  <ItemDefinitionGroup Condition="'$(Configuration)' == 'Release'">
    <ClCompile>
      <Optimization>MaxSpeed</Optimization>
      <IntrinsicFunctions>true</IntrinsicFunctions>
      <FunctionLevelLinking>true</FunctionLevelLinking>
      <PreprocessorDefinitions>NDEBUG;GMEM_CONFIG_RELEASE=1;%(PreprocessorDefinitions)</PreprocessorDefinitions>
    </ClCompile>
    <Link>
      <EnableCOMDATFolding>true</EnableCOMDATFolding>
      <OptimizeReferences>true</OptimizeReferences>
    </Link>
  </ItemDefinitionGroup>
</Project>
```


主な設定を説明します。

| 設定 | コンパイラオプション | 理由 |
|---|---|---|
| `LanguageStandard` = `stdcpp23` | `/std:c++23preview` | C++23 を有効にする |
| `ConformanceMode` | `/permissive-` | 標準に厳密に従う。MSVC 独自の緩い解釈を禁止する |
| `WarningLevel` = `Level4` | `/W4` | 警告を多めに出す |
| `TreatWarningAsError` | `/WX` | 警告をエラーにする。警告を放置させない |
| `TreatAngleIncludeAsExternal` / `ExternalWarningLevel` | `/external:anglebrackets /external:W0` | `<...>` で読み込むヘッダ（GoogleTest など）の警告は出さない |
| `AdditionalOptions` | `/utf-8` | ソースコードを UTF-8 として読む。日本語のコメントで文字化けしない |
|  | `/Zc:__cplusplus` | `__cplusplus` マクロに正しい値を入れる |
|  | `/Zc:preprocessor` | 標準に準拠したプリプロセッサを使う。`__VA_OPT__` などが使える |
| `PreprocessorDefinitions` | `NOMINMAX` | `<Windows.h>` が `min` / `max` マクロを定義して `std::min` を壊すのを防ぐ |
|  | `WIN32_LEAN_AND_MEAN` | `<Windows.h>` が読み込むヘッダを減らす |

`/W4 /WX` と `/external:anglebrackets` の組み合わせのため、本書では次のルールで `#include` を書き分けます。

- 自分のヘッダ（`gmem/...`）は `"..."` で読み込む → 警告の対象になる
- 標準ライブラリと外部ライブラリは `<...>` で読み込む → 警告の対象外になる

出力先は `Out\bin\x64\<構成>\`、中間ファイルは `Out\obj\<プロジェクト名>\...` にまとめました。すべてのプロジェクトの `.exe` と `.dll` が同じフォルダに出力されるので、実行するときに迷いません。

## 2.5 Debug / Profile / Release 構成と AddressSanitizer

### 3つの構成

ゲーム開発では、Debug と Release の間に、もう1つ構成を置くのが一般的です。本書では次の3つを使います。

| 構成 | 最適化 | アサート | デバッグ機能 | 用途 |
|---|---|---|---|---|
| Debug | なし | 有効 | すべて有効 | 実装とデバッグ |
| Profile | あり | 有効 | 統計・計測のみ | 開発中のゲームの通常のビルド。速さとチェックの両立 |
| Release | あり | 無効 | すべて無効 | 製品。ベンチマークもこの構成で測る |

各構成で `GMEM_CONFIG_DEBUG`、`GMEM_CONFIG_PROFILE`、`GMEM_CONFIG_RELEASE` のどれか1つを `1` に定義しています。ライブラリのコードはこのマクロを見て、アサートやデバッグ機能を入れるかどうかを決めます。具体的な使い方は[第4章](chapter04.md)で作ります。

`Profile` 構成は `UseDebugLibraries` が `false` なので、vcpkg からは Release 版のライブラリがリンクされます。

### AddressSanitizer

AddressSanitizer（ASan）は、バッファオーバーランや解放済みメモリへのアクセスを実行時に検出する機能です。アロケータのバグを見つけるのに非常に役立ちます。ただし実行が2倍程度遅くなるので、普段は無効にしておき、必要なときだけ有効にします。

コマンドラインでは `/p:GmemAsan=true` を付けてビルドします。

```powershell
msbuild Allocators.slnx -p:Configuration=Debug -p:Platform=x64 -p:GmemAsan=true
```

Visual Studio 上で使うときは、プロジェクトのプロパティの「C/C++」→「全般」→「AddressSanitizer を有効にする」を「はい」にしてもかまいません。

`Common.props` では、ASan が有効なときにランタイムチェック（`/RTC`）とインクリメンタルリンクを無効にしています。どちらも ASan と同時に使えないためです。

注意点として、ASan を有効にしたプログラムを Visual Studio の外で実行するには、ASan のランタイム DLL（`clang_rt.asan_dynamic-x86_64.dll`）が見つかる必要があります。開発者用 PowerShell から実行すれば、パスが通っているので問題ありません。

## 2.6 3つのプロジェクトを作る

### ライブラリプロジェクト `Allocators`

Visual Studio の「新しいプロジェクトの作成」で「スタティック ライブラリ」を選んで作ることもできますが、生成されるファイルには本書で使わない設定（プリコンパイル済みヘッダ、x86 構成など）が多く含まれます。本書では、必要な設定だけを書いたプロジェクトファイルを直接作ります。

**`Allocators/Allocators.vcxproj`**（新規）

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
    <ProjectGuid>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</ProjectGuid>
    <RootNamespace>Allocators</RootNamespace>
    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>StaticLibrary</ConfigurationType>
    <PlatformToolset>v145</PlatformToolset>
    <CharacterSet>Unicode</CharacterSet>
    <UseDebugLibraries Condition="'$(Configuration)' == 'Debug'">true</UseDebugLibraries>
    <UseDebugLibraries Condition="'$(Configuration)' != 'Debug'">false</UseDebugLibraries>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <ImportGroup Label="PropertySheets">
    <Import Project="$(UserRootDir)\Microsoft.Cpp.$(Platform).user.props" Condition="exists('$(UserRootDir)\Microsoft.Cpp.$(Platform).user.props')" Label="LocalAppDataPlatform" />
    <Import Project="..\Build\Common.props" />
  </ImportGroup>
  <ItemGroup>
    <ClInclude Include="include\gmem\Version.h" />
  </ItemGroup>
  <ItemGroup>
    <ClCompile Include="src\Version.cpp" />
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
```


プロジェクトファイルは、上から次の順番で書く決まりになっています。

1. `ProjectConfigurations`：構成とプラットフォームの組み合わせ
2. `Globals`：プロジェクトの GUID など
3. `Microsoft.Cpp.Default.props` の読み込み（この中で `Directory.Build.props` も読み込まれる）
4. `Configuration`：ライブラリか実行ファイルか、ツールセット、デバッグ版ランタイムを使うか
5. `Microsoft.Cpp.props` の読み込み
6. `PropertySheets`：ここで `Common.props` を読み込む
7. ソースファイルの一覧
8. `Microsoft.Cpp.targets` の読み込み（この中で `Directory.Build.targets` も読み込まれる）

`Common.props` を `Microsoft.Cpp.props` の**後**で読み込むのが大切です。先に読み込むと、`Microsoft.Cpp.props` の既定値で設定が上書きされてしまいます。

公開ヘッダは `Allocators/include/gmem/` に置き、利用側からは `#include "gmem/Version.h"` のように読み込みます。`Common.props` で `Allocators\include` をインクルードパスに追加しているので、どのプロジェクトからも同じ書き方で読み込めます。

ビルドを確認するために、バージョン番号を返すだけの関数を作ります。

**`Allocators/include/gmem/Version.h`**（新規）

```cpp
#pragma once

#include <string_view>

namespace gmem {

inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 1;

// ライブラリのバージョンを "0.1" のような文字列で返す。
// ビルド構成の確認用（Tests と Benchmarks からライブラリをリンクできることを確かめる）。
std::string_view GetVersionString() noexcept;

} // namespace gmem
```


**`Allocators/src/Version.cpp`**（新規）

```cpp
#include "gmem/Version.h"

namespace gmem {

std::string_view GetVersionString() noexcept
{
    return "0.1";
}

} // namespace gmem
```


### テストプロジェクト `Tests`

**`Tests/Tests.vcxproj`**（新規）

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
    <ProjectGuid>{6B86EC43-14D2-4767-8638-37F9E0C3177A}</ProjectGuid>
    <RootNamespace>Tests</RootNamespace>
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
    <Import Project="..\Build\Common.props" />
  </ImportGroup>
  <ItemDefinitionGroup>
    <Link>
      <SubSystem>Console</SubSystem>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClCompile Include="main.cpp" />
    <ClCompile Include="VersionTests.cpp" />
  </ItemGroup>
  <ItemGroup>
    <ProjectReference Include="..\Allocators\Allocators.vcxproj">
      <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
    </ProjectReference>
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
```


`ProjectReference` で `Allocators` を参照しています。これで、`Tests` をビルドする前に `Allocators` がビルドされ、`Allocators.lib` が自動でリンクされます。

GoogleTest には `main` 関数を含む `gtest_main` ライブラリがありますが、本書では `main` を自分で書きます。後の章で、テストの前にアサートの動作を設定するなど、初期化処理を追加するためです。

**`Tests/main.cpp`**（新規）

```cpp
#include <gtest/gtest.h>

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
```


最初のテストです。`GetVersionString()` が定数と一致することを確かめます。

**`Tests/VersionTests.cpp`**（新規）

```cpp
#include "gmem/Version.h"

#include <gtest/gtest.h>

#include <format>

TEST(VersionTest, MatchesVersionConstants)
{
    const auto expected = std::format("{}.{}", gmem::kVersionMajor, gmem::kVersionMinor);
    EXPECT_EQ(gmem::GetVersionString(), expected);
}
```


### ベンチマークプロジェクト `Benchmarks`

**`Benchmarks/Benchmarks.vcxproj`**（新規）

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
    <ProjectGuid>{0FA4E291-B567-4707-8D10-D8AFBF1B2F27}</ProjectGuid>
    <RootNamespace>Benchmarks</RootNamespace>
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
    <Import Project="..\Build\Common.props" />
  </ImportGroup>
  <ItemDefinitionGroup>
    <Link>
      <SubSystem>Console</SubSystem>
      <!-- Google Benchmark が使う Windows のライブラリ -->
      <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClCompile Include="main.cpp" />
    <ClCompile Include="BaselineBenchmarks.cpp" />
  </ItemGroup>
  <ItemGroup>
    <ProjectReference Include="..\Allocators\Allocators.vcxproj">
      <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
    </ProjectReference>
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
```


Google Benchmark は Windows の `Shlwapi.lib` を使うので、リンクする依存ファイルに追加しています。

`main` 関数は、Google Benchmark の `BENCHMARK_MAIN()` マクロが展開する内容とほぼ同じものを自分で書きます。これも後の章で拡張します。

**`Benchmarks/main.cpp`**（新規）

```cpp
#include <benchmark/benchmark.h>

int main(int argc, char** argv)
{
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv))
    {
        return 1;
    }
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
```


最初のベンチマークとして、比較の基準になる `malloc` / `free` の速さを測ります。

**`Benchmarks/BaselineBenchmarks.cpp`**（新規）

```cpp
#include <benchmark/benchmark.h>

#include <cstdlib>

// 比較の基準（ベースライン）として、malloc / free の速さを測る。
static void BM_MallocFree(benchmark::State& state)
{
    const auto size = static_cast<std::size_t>(state.range(0));
    for (auto _ : state)
    {
        void* p = std::malloc(size);
        benchmark::DoNotOptimize(p);
        std::free(p);
    }
}
BENCHMARK(BM_MallocFree)->RangeMultiplier(4)->Range(16, 4096);
```


`for (auto _ : state)` のループの中が計測の対象です。Google Benchmark は、結果が安定するまでループの回数を自動で調整します。`benchmark::DoNotOptimize(p)` は、`p` が使われているとコンパイラに思わせて、`malloc` と `free` の組が最適化で消されるのを防ぎます。詳しくは[第6章](chapter06.md)で説明します。

`->RangeMultiplier(4)->Range(16, 4096)` は、`state.range(0)` に 16, 64, 256, 1024, 4096 を順に渡して実行する指定です。

## 2.7 ビルドとテスト・ベンチマークの実行

### Visual Studio で実行する

1. `Allocators.slnx` を Visual Studio 2026 で開く
2. ツールバーで構成を `Debug`、プラットフォームを `x64` にする
3. 「ビルド」→「ソリューションのビルド」を選ぶ

初回のビルドでは、vcpkg が GoogleTest と Google Benchmark をダウンロードしてビルドするので、数分かかります。2回目以降はインストール済みのものが使われます。

テストは「テスト」→「テスト エクスプローラー」から実行できます。「Google Test 用テスト アダプター」が `Tests.exe` を見つけて、テストの一覧を表示します。

ベンチマークは、ソリューションエクスプローラーで `Benchmarks` を右クリックし、「スタートアップ プロジェクトに設定」してから「デバッグなしで開始」（Ctrl+F5）で実行します。

### コマンドラインで実行する

開発者用 PowerShell から、次のようにビルドできます。

```powershell
msbuild Allocators.slnx -m -p:Configuration=Debug -p:Platform=x64
```

テストを実行します。

```powershell
.\Out\bin\x64\Debug\Tests.exe
```

```text
[==========] Running 1 test from 1 test suite.
[----------] Global test environment set-up.
[----------] 1 test from VersionTest
[ RUN      ] VersionTest.MatchesVersionConstants
[       OK ] VersionTest.MatchesVersionConstants (0 ms)
[----------] 1 test from VersionTest (0 ms total)

[----------] Global test environment tear-down
[==========] 1 test from 1 test suite ran. (1 ms total)
[  PASSED  ] 1 test.
```

ベンチマークは必ず **Release 構成**で測ります。Debug 構成では最適化が無効なので、測った値に意味がありません。

```powershell
msbuild Allocators.slnx -m -p:Configuration=Release -p:Platform=x64
```

```powershell
.\Out\bin\x64\Release\Benchmarks.exe
```

筆者の環境（24 論理コア、3.2GHz）での結果の例です。

```text
Run on (24 X 3187 MHz CPU s)
CPU Caches:
  L1 Data 48 KiB (x12)
  L1 Instruction 32 KiB (x12)
  L2 Unified 1280 KiB (x12)
  L3 Unified 30720 KiB (x1)
-------------------------------------------------------------
Benchmark                   Time             CPU   Iterations
-------------------------------------------------------------
BM_MallocFree/16         23.3 ns         22.0 ns     32000000
BM_MallocFree/64         23.3 ns         22.5 ns     32000000
BM_MallocFree/256        22.9 ns         22.5 ns     32000000
BM_MallocFree/1024       23.4 ns         22.9 ns     32000000
BM_MallocFree/4096       23.5 ns         23.0 ns     29866667
```

`malloc` と `free` の組は、約 23ns でした。この値は、同じサイズの確保と解放を繰り返すという、汎用アロケータにとって最も有利な条件での値です。実際のゲームでは、さまざまなサイズの確保と解放が入り混じるので、もっと遅くなります。第7章以降では、この値を基準にして各アロケータの速さを比べていきます。

## まとめ

- Visual Studio 2026 の `.slnx` ソリューションに、ライブラリ・テスト・ベンチマークの3プロジェクトを作った
- vcpkg のマニフェストモードで GoogleTest と Google Benchmark を導入した。`Directory.Build.props/.targets` を使ったので、PC ごとの設定は要らない
- 共通の設定を `Build/Common.props` にまとめ、C++23、`/W4 /WX`、`/permissive-`、`/utf-8` を有効にした
- Debug / Profile / Release の3構成を作り、AddressSanitizer をスイッチ1つで有効にできるようにした

次章では、アロケータを作るために必要なメモリの基礎知識を整理します。
