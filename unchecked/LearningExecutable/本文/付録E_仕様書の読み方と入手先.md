# 付録E 仕様書の読み方と入手先

## 仕様書を読む順番

仕様書は、最初から最後まで通して読むものではありません。次の順に進めると、迷いにくくなります。

1. **目次で全体の形をつかむ**。ヘッダー、表、付加情報のどこに当たるかを見ます。
2. **最初の構造だけを読む**。オフセット、サイズ、名前の表を探します。
3. **実物を開き、1つの構造を手で読む**。表と合わなければ、読む位置か版が違います。
4. **知らない言葉は、索引や検索で補う**。すべてを覚える必要はありません。
5. **書かれていないことに印を付ける**。仕様の外の動作は、観察や実装で確かめます。

## 根拠の強さ

同じ「正しそうな説明」でも、根拠の強さは違います。

| 強さ | 種類 | 例 |
|---|---|---|
| 1 | 公式の仕様書 | Microsoft LearnのPE形式、gABI、psABI |
| 2 | 公式のヘッダーファイル | `winnt.h`、`mach-o/loader.h`、`elf.h` |
| 3 | 公式の実装 | glibc、dyld、.NETランタイム |
| 4 | 広く使われる別の実装 | LLVM、binutils |
| 5 | 自分の観察 | サンプルのダンプ |
| 6 | 解説記事 | ブログ、書籍（本書も含む） |

本書では、5だけに基づく内容を「観察」、確かめられなかった内容を「要確認」と書き分けました。

## 仕様の言葉づかい

- **shall / must**：必ず守る決まりです。破られたファイルは不正です。
- **should**：強い勧めです。破られていても、読めるようにしておきます。
- **may**：してもよい、という意味です。両方の場合に備えます。
- **reserved**：将来のための空きです。0を期待しつつ、0でなくても落ちないようにします。
- **ignored**：読む側は見ません。値を根拠に判断してはいけません。

## 入手先

### PE

| 資料 | 場所 |
|---|---|
| PE Format | https://learn.microsoft.com/windows/win32/debug/pe-format |
| `winnt.h` | Windows SDKに含まれる。Visual Studioで型の名前から開ける |
| x64の例外処理 | https://learn.microsoft.com/cpp/build/exception-handling-x64 |
| Arm64の例外処理 | https://learn.microsoft.com/cpp/build/arm64-exception-handling |
| .NETメタデータ（ECMA-335） | https://ecma-international.org/publications-and-standards/standards/ecma-335/ |
| .NETのPEの拡張 | https://github.com/dotnet/runtime/blob/main/docs/design/specs/PE-COFF.md |

### ELF

| 資料 | 場所 |
|---|---|
| System V gABI | https://gabi.xinuos.com/ |
| x86-64 psABI | https://gitlab.com/x86-psABIs/x86-64-ABI |
| Arm64のELF | https://github.com/ARM-software/abi-aa/blob/main/aaelf64/aaelf64.rst |
| GNUの拡張（版の情報） | https://refspecs.linuxfoundation.org/LSB_5.0.0/LSB-Core-generic/LSB-Core-generic/symversion.html |
| `elf(5)` | https://man7.org/linux/man-pages/man5/elf.5.html |

gABIは、すべてのCPUに共通の部分です。CPUごとの部分は、psABI（processor supplement）と呼ばれる別の文書にあります。再配置の種類の意味は、後者で調べます。

### Mach-O

| 資料 | 場所 |
|---|---|
| `loader.h` | https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/loader.h |
| `nlist.h` | https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/nlist.h |
| `fat.h` | https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/fat.h |
| `fixup-chains.h` | https://github.com/apple-oss-distributions/dyld/blob/main/include/mach-o/fixup-chains.h |
| 署名の構造 | https://github.com/apple-oss-distributions/xnu/blob/main/osfmk/kern/cs_blobs.h |

Mach-Oには、現在の形式全体をまとめた仕様書がありません。ヘッダーファイルのコメントが、最も確かな資料です。

## 仕様と実物が合わないとき

1. **読む位置を疑う**。1バイトずれていないか、前の構造のサイズが正しいかを確かめます。
2. **版を疑う**。サイズや版のフィールドで、項目が増減していないかを見ます。
3. **拡張を疑う**。GNUやLLVM、OSごとの拡張は、共通の仕様書に載っていません。
4. **別の道具で確かめる**。`dumpbin`、`readelf`、`llvm-readobj`の答えを比べます。
5. **それでも合わなければ、観察として記録する**。推測で埋めず、「仕様では確認できない」と書いておきます。
