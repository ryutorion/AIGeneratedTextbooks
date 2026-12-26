# 付録A フィールド早見表

本文の「仕様を読む」にある表を、形式ごとに集めました。オフセットは、それぞれの構造の先頭からの距離です。意味を詳しく知りたいときは、かっこの中の章を見てください。

PEのオプショナルヘッダーとLoad Config、ELFの各構造は、特に断りがなければ64ビット版です。

## PE

### DOSヘッダー（第8章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 2 | `e_magic` | 印。必ず`0x5A4D`（`MZ`）。**Windowsのローダーが読む** |
| 0x02 | 2 | `e_cblp` | DOS用。最後のページのバイト数 |
| 0x04 | 2 | `e_cp` | DOS用。ファイルのページ数 |
| 0x08 | 2 | `e_cparhdr` | DOS用。ヘッダーの大きさ（16バイト単位） |
| 0x10 | 2 | `e_sp` | DOS用。スタックの初期値 |
| 0x18 | 2 | `e_lfarlc` | DOS用。再配置表の位置 |
| 0x3C | 4 | `e_lfanew` | PEシグネチャのファイルオフセット。**Windowsのローダーが読む** |

### COFFファイルヘッダー（第9章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 2 | `Machine` | 対象のCPU。**ローダーが読む**。合わなければ起動しない |
| 0x02 | 2 | `NumberOfSections` | セクションの個数（第12章）。**ローダーが読む** |
| 0x04 | 4 | `TimeDateStamp` | 作成日時。ただし日時とは限らない（後述） |
| 0x08 | 4 | `PointerToSymbolTable` | 古いシンボル表の位置。実行ファイルでは0 |
| 0x0C | 4 | `NumberOfSymbols` | 同じく個数。実行ファイルでは0 |
| 0x10 | 2 | `SizeOfOptionalHeader` | 次に続くヘッダーのサイズ。**ローダーが読む** |
| 0x12 | 2 | `Characteristics` | 性質を表すビットの集まり。**ローダーが読む** |

### オプショナルヘッダー（PE32+）（第10章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 2 | `Magic` | 書式の区別。**ローダーが読む** |
| 0x02 | 1 | `MajorLinkerVersion` | リンカーの版 |
| 0x03 | 1 | `MinorLinkerVersion` | 同上 |
| 0x04 | 4 | `SizeOfCode` | コードの合計サイズ |
| 0x08 | 4 | `SizeOfInitializedData` | 初期値のあるデータの合計 |
| 0x0C | 4 | `SizeOfUninitializedData` | 初期値のないデータの合計 |
| 0x10 | 4 | `AddressOfEntryPoint` | 最初に実行する場所のRVA。DLLでは0でもよい。**ローダーが読む** |
| 0x14 | 4 | `BaseOfCode` | コードの先頭のRVA |
| 0x18 | 8 | `ImageBase` | 置きたい場所のVA。**ローダーが読む** |
| 0x20 | 4 | `SectionAlignment` | メモリでのセクションの区切り。ふつう4096。**ローダーが読む** |
| 0x24 | 4 | `FileAlignment` | ファイルでのセクションの区切り。ふつう512。**ローダーが読む** |
| 0x28 | 2 | `MajorOperatingSystemVersion` | 必要なOSの版 |
| 0x2A | 2 | `MinorOperatingSystemVersion` | 同上 |
| 0x2C | 2 | `MajorImageVersion` | このファイルの版（自由に使える） |
| 0x2E | 2 | `MinorImageVersion` | 同上 |
| 0x30 | 2 | `MajorSubsystemVersion` | 必要なサブシステムの版。**ローダーが読む** |
| 0x32 | 2 | `MinorSubsystemVersion` | 同上 |
| 0x34 | 4 | `Win32VersionValue` | 予約。0 |
| 0x38 | 4 | `SizeOfImage` | メモリに置いたときの全体のサイズ。**ローダーが読む** |
| 0x3C | 4 | `SizeOfHeaders` | ヘッダー全体のサイズ（`FileAlignment`の倍数）。**ローダーが読む** |
| 0x40 | 4 | `CheckSum` | ファイル全体の検査値。ドライバーなどで検査される |
| 0x44 | 2 | `Subsystem` | 画面の種類。2がGUI、3がコンソール |
| 0x46 | 2 | `DllCharacteristics` | 安全機能などのビット。**ローダーが読む** |
| 0x48 | 8 | `SizeOfStackReserve` | スタックに予約するサイズ |
| 0x50 | 8 | `SizeOfStackCommit` | そのうち最初に確保するサイズ |
| 0x58 | 8 | `SizeOfHeapReserve` | ヒープに予約するサイズ |
| 0x60 | 8 | `SizeOfHeapCommit` | そのうち最初に確保するサイズ |
| 0x68 | 4 | `LoaderFlags` | 予約。0 |
| 0x6C | 4 | `NumberOfRvaAndSizes` | このあとに続くデータディレクトリの個数（第11章） |

### データディレクトリ（第11章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `VirtualAddress` | 位置。ふつうはRVA |
| 0x04 | 4 | `Size` | サイズ |

### セクションヘッダー（1件40バイト）（第12章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 8 | `Name` | 名前。8バイト固定。ちょうど8文字なら終端の0はない |
| 0x08 | 4 | `VirtualSize` | メモリ上のサイズ。**ローダーが読む** |
| 0x0C | 4 | `VirtualAddress` | メモリ上の位置（RVA）。**ローダーが読む** |
| 0x10 | 4 | `SizeOfRawData` | ファイル上のサイズ。`FileAlignment`の倍数。**ローダーが読む** |
| 0x14 | 4 | `PointerToRawData` | ファイル上の位置。`FileAlignment`の倍数。**ローダーが読む** |
| 0x18 | 4 | `PointerToRelocations` | `.obj`用の再配置。実行ファイルでは0 |
| 0x1C | 4 | `PointerToLinenumbers` | 古い行番号情報。0 |
| 0x20 | 2 | `NumberOfRelocations` | `.obj`用。0 |
| 0x22 | 2 | `NumberOfLinenumbers` | 0 |
| 0x24 | 4 | `Characteristics` | 中身の種類と権限のビット。**ローダーが読む** |

### インポートのディスクリプター（第14章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `OriginalFirstThunk` | 名前表のRVA。**ローダーが読む** |
| 0x04 | 4 | `TimeDateStamp` | 古い最適化（バインド）用。ふつう0 |
| 0x08 | 4 | `ForwarderChain` | 同上 |
| 0x0C | 4 | `Name` | DLL名のRVA。**ローダーが読む** |
| 0x10 | 4 | `FirstThunk` | アドレス表のRVA。**ローダーが読み書きする** |

### エクスポートディレクトリ（第15章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `ExportFlags` | 予約。0 |
| 0x04 | 4 | `TimeDateStamp` | 日時、または再現可能ビルドの値 |
| 0x08 | 2 | `MajorVersion` | 版（自由に使える） |
| 0x0A | 2 | `MinorVersion` | 同上 |
| 0x0C | 4 | `Name` | DLL自身の名前のRVA |
| 0x10 | 4 | `OrdinalBase` | 最初の序数。**ローダーが読む** |
| 0x14 | 4 | `AddressTableEntries` | アドレス表の個数。**ローダーが読む** |
| 0x18 | 4 | `NumberOfNamePointers` | 名前表と序数表の個数。**ローダーが読む** |
| 0x1C | 4 | `ExportAddressTable` | アドレス表のRVA。**ローダーが読む** |
| 0x20 | 4 | `NamePointer` | 名前表のRVA。**ローダーが読む** |
| 0x24 | 4 | `OrdinalTable` | 序数表のRVA。**ローダーが読む** |

### リソースのディレクトリ（第17章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Characteristics` | 予約。0 |
| 0x04 | 4 | `TimeDateStamp` | 作成日時。ふつう0 |
| 0x08 | 2 | `MajorVersion` | 版（自由に使える） |
| 0x0A | 2 | `MinorVersion` | 同上 |
| 0x0C | 2 | `NumberOfNamedEntries` | 名前つきの項目の数 |
| 0x0E | 2 | `NumberOfIdEntries` | 番号つきの項目の数 |

### リソースのディレクトリの項目（第17章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `NameOrId` | 最上位ビットが1なら名前の位置、0なら番号 |
| 0x04 | 4 | `OffsetToData` | 最上位ビットが1なら次の段の位置、0ならデータの位置 |

### TLSディレクトリ（第18章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 8 | `StartAddressOfRawData` | 初期値のひな型の先頭（VA） |
| 0x08 | 8 | `EndAddressOfRawData` | ひな型の終わり（VA） |
| 0x10 | 8 | `AddressOfIndex` | このDLLに割り当てられた番号を書き込む場所（VA） |
| 0x18 | 8 | `AddressOfCallBacks` | コールバックの一覧（VA）。0で終わる |
| 0x20 | 4 | `SizeOfZeroFill` | ひな型のあとに続く、0の領域のサイズ |
| 0x24 | 4 | `Characteristics` | アラインメントの指定 |

### 関数表の1件（x64）（第19章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `BeginAddress` | 関数の開始（RVA） |
| 0x04 | 4 | `EndAddress` | 関数の終わり（RVA） |
| 0x08 | 4 | `UnwindInfoAddress` | 情報の場所（RVA） |

### 関数表の1件（Arm64）（第20章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `BeginAddress` | 関数の開始（RVA） |
| 0x04 | 4 | `UnwindData` | 下位2ビットが0なら`.xdata`のRVA。それ以外なら圧縮形式 |

### デバッグディレクトリの1件（第21章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Characteristics` | 予約。0 |
| 0x04 | 4 | `TimeDateStamp` | 日時、または再現可能ビルドの値 |
| 0x08 | 2 | `MajorVersion` | データの版 |
| 0x0A | 2 | `MinorVersion` | 同上 |
| 0x0C | 4 | `Type` | 情報の種類 |
| 0x10 | 4 | `SizeOfData` | データのサイズ |
| 0x14 | 4 | `AddressOfRawData` | メモリ上の位置（RVA）。メモリに置かれないなら0 |
| 0x18 | 4 | `PointerToRawData` | ファイル上の位置（**ファイルオフセット**） |

### Load Config（第22章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Size` | この構造体のサイズ |
| 0x04 | 4 | `TimeDateStamp` | 日時。ふつう0 |
| 0x58 | 8 | `SecurityCookie` | スタックの破壊を検出する値の場所（VA） |
| 0x70 | 8 | `GuardCFCheckFunctionPointer` | 検査用の関数を指すポインターの場所（VA） |
| 0x80 | 8 | `GuardCFFunctionTable` | 関数の表（VA） |
| 0x88 | 8 | `GuardCFFunctionCount` | 関数の個数 |
| 0x90 | 4 | `GuardFlags` | CFGの設定。最上位4ビットは表の1件の追加バイト数 |
| 0xC0 | 8 | `DynamicValueRelocTable` | 動的再配置の場所（古い方式） |
| 0xC8 | 8 | `CHPEMetadataPointer` | Arm64ECなどの情報（第26章） |
| 0xE0 | 4 | `DynamicValueRelocTableOffset` | 動的再配置の場所（新しい方式。第26章） |
| 0x108 | 8 | `GuardEHContinuationTable` | 例外処理後に戻ってよい場所の表 |

### 証明書テーブルの1件（第23章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `dwLength` | この8バイトも含めたサイズ |
| 0x04 | 2 | `wRevision` | 版。ふつう`0x0200` |
| 0x06 | 2 | `wCertificateType` | 種類。Authenticodeでは2 |

### CLIヘッダー（第24章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cb` | このヘッダーのサイズ。72 |
| 0x04 | 2 | `MajorRuntimeVersion` | ランタイムの版。2 |
| 0x06 | 2 | `MinorRuntimeVersion` | 同上。5 |
| 0x08 | 4 | `MetaData` | メタデータのRVA |
| 0x0C | 4 | `MetaData.Size` | そのサイズ |
| 0x10 | 4 | `Flags` | 1は、中間言語だけを含むことを示す |
| 0x14 | 4 | `EntryPointToken` | 最初に実行するメソッドのトークン |
| 0x18 | 4 | `Resources` | 埋め込みリソースのRVA |
| 0x20 | 4 | `StrongNameSignature` | 厳密名の署名のRVA |

### ~ストリームの先頭（第25章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Reserved` | 0 |
| 0x04 | 1 | `MajorVersion` | 表の書式の版。2 |
| 0x05 | 1 | `MinorVersion` | 同上。0 |
| 0x06 | 1 | `HeapSizes` | ヒープの添字の幅を決めるビット |
| 0x08 | 8 | `Valid` | 存在する表のビット |
| 0x10 | 8 | `Sorted` | 並べ替え済みの表のビット |

### ハイブリッドメタデータ（第26章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Version` | 版 |
| 0x04 | 4 | `CodeMap` | コード範囲の表（RVA） |
| 0x08 | 4 | `CodeMapCount` | その個数 |

## ELF

### ELFヘッダー（第27章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `EI_MAG` | 印 |
| 0x04 | 1 | `EI_CLASS` | 1が32ビット、2が64ビット |
| 0x05 | 1 | `EI_DATA` | 1がリトルエンディアン、2がビッグエンディアン |
| 0x06 | 1 | `EI_VERSION` | 版。1 |
| 0x07 | 1 | `EI_OSABI` | OS固有の拡張。0は一般的なSystem V |
| 0x08 | 1 | `EI_ABIVERSION` | 上の版 |
| 0x09 | 7 | `EI_PAD` | 予約。0 |
| 0x10 | 2 | `e_type` | ファイルの種類 |
| 0x12 | 2 | `e_machine` | CPU。x64は62、AArch64は183 |
| 0x14 | 4 | `e_version` | 版。1 |
| 0x18 | 8 | `e_entry` | 最初に実行する場所（**仮想アドレス**） |
| 0x20 | 8 | `e_phoff` | プログラムヘッダーの位置（ファイルオフセット） |
| 0x28 | 8 | `e_shoff` | セクションヘッダーの位置（ファイルオフセット） |
| 0x30 | 4 | `e_flags` | CPU固有のフラグ |
| 0x34 | 2 | `e_ehsize` | このヘッダーのサイズ |
| 0x36 | 2 | `e_phentsize` | プログラムヘッダー1件のサイズ |
| 0x38 | 2 | `e_phnum` | プログラムヘッダーの個数 |
| 0x3A | 2 | `e_shentsize` | セクションヘッダー1件のサイズ |
| 0x3C | 2 | `e_shnum` | セクションヘッダーの個数 |
| 0x3E | 2 | `e_shstrndx` | セクション名の入ったセクションの番号 |

### プログラムヘッダー（第28章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `p_type` | 種類 |
| 0x04 | 4 | `p_flags` | 権限。1が実行、2が書き込み、4が読み取り |
| 0x08 | 8 | `p_offset` | ファイル上の位置 |
| 0x10 | 8 | `p_vaddr` | 仮想アドレス |
| 0x18 | 8 | `p_paddr` | 物理アドレス。通常のOSでは使わない |
| 0x20 | 8 | `p_filesz` | ファイル上のサイズ |
| 0x28 | 8 | `p_memsz` | メモリ上のサイズ。ファイル上のサイズ以上 |
| 0x30 | 8 | `p_align` | アラインメント |

### セクションヘッダー（第29章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `sh_name` | 名前の位置（`e_shstrndx`のセクションの先頭から） |
| 0x04 | 4 | `sh_type` | 種類 |
| 0x08 | 8 | `sh_flags` | 1が書き込み、2がメモリに載る、4が実行 |
| 0x10 | 8 | `sh_addr` | 仮想アドレス。メモリに載らなければ0 |
| 0x18 | 8 | `sh_offset` | ファイル上の位置 |
| 0x20 | 8 | `sh_size` | サイズ |
| 0x28 | 4 | `sh_link` | 関連するセクションの番号 |
| 0x2C | 4 | `sh_info` | 種類ごとの追加情報 |
| 0x30 | 8 | `sh_addralign` | アラインメント |
| 0x38 | 8 | `sh_entsize` | 表の場合、1件のサイズ |

### シンボル（第30章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `st_name` | 名前の位置（文字列表の先頭から） |
| 0x04 | 1 | `st_info` | 上位4ビットが結合、下位4ビットが種類 |
| 0x05 | 1 | `st_other` | 下位2ビットが可視性 |
| 0x06 | 2 | `st_shndx` | 定義されているセクションの番号。0なら未定義 |
| 0x08 | 8 | `st_value` | 値。実行ファイルや`.so`ではアドレス、`.o`ではセクションの先頭からの距離 |
| 0x10 | 8 | `st_size` | サイズ。不明なら0 |

### 要求する版（Verneed）（第33章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 2 | `vn_version` | 書式の版。1 |
| 0x02 | 2 | `vn_cnt` | 続く版の個数 |
| 0x04 | 4 | `vn_file` | ライブラリ名の位置 |
| 0x08 | 4 | `vn_aux` | 最初の版までの距離（**この項目から**） |
| 0x0C | 4 | `vn_next` | 次のライブラリまでの距離（この項目から）。0なら終わり |

## Mach-O

### Mach-Oヘッダー（第37章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `magic` | 印。64ビットは`0xFEEDFACF` |
| 0x04 | 4 | `cputype` | CPU。arm64は`0x0100000C` |
| 0x08 | 4 | `cpusubtype` | CPUの詳しい種類 |
| 0x0C | 4 | `filetype` | ファイルの種類 |
| 0x10 | 4 | `ncmds` | ロードコマンドの個数 |
| 0x14 | 4 | `sizeofcmds` | ロードコマンド全体のサイズ |
| 0x18 | 4 | `flags` | 性質のビット |
| 0x1C | 4 | `reserved` | 予約 |

### ロードコマンドの共通部分（第37章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cmd` | 種類 |
| 0x04 | 4 | `cmdsize` | このコマンド全体のサイズ。64ビット版では8の倍数 |

### LC_SEGMENT_64（第38章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cmd` | `0x19` |
| 0x04 | 4 | `cmdsize` | 含まれるセクションも合わせたサイズ |
| 0x08 | 16 | `segname` | 名前。16バイト固定 |
| 0x18 | 8 | `vmaddr` | 仮想アドレス |
| 0x20 | 8 | `vmsize` | メモリ上のサイズ |
| 0x28 | 8 | `fileoff` | ファイル上の位置 |
| 0x30 | 8 | `filesize` | ファイル上のサイズ |
| 0x38 | 4 | `maxprot` | 変更できる権限の上限 |
| 0x3C | 4 | `initprot` | 最初の権限 |
| 0x40 | 4 | `nsects` | セクションの個数 |
| 0x44 | 4 | `flags` | 性質のビット |

### セクション（section_64）（第38章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 16 | `sectname` | 名前。16バイト固定 |
| 0x10 | 16 | `segname` | 属するセグメントの名前 |
| 0x20 | 8 | `addr` | 仮想アドレス |
| 0x28 | 8 | `size` | サイズ |
| 0x30 | 4 | `offset` | ファイル上の位置 |
| 0x34 | 4 | `align` | アラインメント（2の何乗か） |
| 0x38 | 4 | `reloff` | `.o`用の再配置の位置 |
| 0x3C | 4 | `nreloc` | その個数 |
| 0x40 | 4 | `flags` | 下位8ビットが種類 |
| 0x44 | 4 | `reserved1` | 種類ごとの追加情報 |
| 0x48 | 4 | `reserved2` | 同上 |
| 0x4C | 4 | `reserved3` | 予約 |

### Universal Binaryの先頭（第39章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `magic` | `0xCAFEBABE`、または`0xCAFEBABF` |
| 0x04 | 4 | `nfat_arch` | 中身の個数 |

### Universal Binaryの項目（第39章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cputype` | CPU |
| 0x04 | 4 | `cpusubtype` | CPUの詳しい種類 |
| 0x08 | 4 | `offset` | 中身の位置（ファイルオフセット） |
| 0x0C | 4 | `size` | 中身のサイズ |
| 0x10 | 4 | `align` | アラインメント（2の何乗か） |

### LC_LOAD_DYLIB（第40章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cmd` | 種類 |
| 0x04 | 4 | `cmdsize` | 名前も含めたサイズ |
| 0x08 | 4 | `name.offset` | 名前の位置（コマンドの先頭から） |
| 0x0C | 4 | `timestamp` | 日時 |
| 0x10 | 4 | `current_version` | リンクしたときの版 |
| 0x14 | 4 | `compatibility_version` | 互換性のある最も古い版 |

### LC_SYMTAB（第40章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x08 | 4 | `symoff` | シンボル表の位置 |
| 0x0C | 4 | `nsyms` | 個数 |
| 0x10 | 4 | `stroff` | 文字列表の位置 |
| 0x14 | 4 | `strsize` | 文字列表のサイズ |

### シンボル（nlist_64）（第40章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `n_strx` | 名前の位置（文字列表の先頭から） |
| 0x04 | 1 | `n_type` | 種類 |
| 0x05 | 1 | `n_sect` | セクションの番号。1から数える |
| 0x06 | 2 | `n_desc` | 追加情報。未定義なら、上位8ビットがライブラリの番号 |
| 0x08 | 8 | `n_value` | 値（仮想アドレス） |

### LC_DYLD_INFO_ONLY（第42章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x08 | 4 | `rebase_off` | リベースの命令列の位置 |
| 0x0C | 4 | `rebase_size` | そのサイズ |
| 0x10 | 4 | `bind_off` | 起動時のバインド |
| 0x14 | 4 | `bind_size` | そのサイズ |
| 0x18 | 4 | `weak_bind_off` | 弱いシンボルのバインド（C++など） |
| 0x1C | 4 | `weak_bind_size` | そのサイズ |
| 0x20 | 4 | `lazy_bind_off` | 最初に呼ばれたときのバインド |
| 0x24 | 4 | `lazy_bind_size` | そのサイズ |
| 0x28 | 4 | `export_off` | エクスポート（第44章） |
| 0x2C | 4 | `export_size` | そのサイズ |

### ページごとの開始位置の表（第43章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `size` | この表のサイズ |
| 0x04 | 2 | `page_size` | ページのサイズ。`0x4000` |
| 0x06 | 2 | `pointer_format` | ポインターの形式 |
| 0x08 | 8 | `segment_offset` | セグメントの位置（ヘッダーからの距離） |
| 0x10 | 4 | `max_valid_pointer` | 32ビット用 |
| 0x14 | 2 | `page_count` | ページの個数 |
| 0x16 | 2×n | `page_start` | ページごとの鎖の始まり。`0xFFFF`なら鎖なし |

### CodeDirectory（第45章）

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `magic` | `0xFADE0C02` |
| 0x04 | 4 | `length` | サイズ |
| 0x08 | 4 | `version` | 書式の版 |
| 0x0C | 4 | `flags` | 2がアドホック、`0x20000`がリンカーによる署名 |
| 0x10 | 4 | `hashOffset` | ページのハッシュの位置（CodeDirectoryから） |
| 0x14 | 4 | `identOffset` | 識別子の位置（同上） |
| 0x18 | 4 | `nSpecialSlots` | 特別なハッシュの個数 |
| 0x1C | 4 | `nCodeSlots` | ページの個数 |
| 0x20 | 4 | `codeLimit` | 署名の対象の終わり |
| 0x24 | 1 | `hashSize` | ハッシュ1つのサイズ |
| 0x25 | 1 | `hashType` | ハッシュの方式。2がSHA-256 |
| 0x26 | 1 | `platform` | プラットフォーム |
| 0x27 | 1 | `pageSize` | ページのサイズ（2の何乗か） |
| 0x28 | 4 | `spare2` | 予約 |
