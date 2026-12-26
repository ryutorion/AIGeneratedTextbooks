# 付録B 定数一覧

`binlens`が名前を付けて表示する値の一覧です。`src/Binlens.Core`のコードから作りました。仕様で決められた値のすべてではありません。「ビット」とある表は、値を組み合わせて使います。

## PE

### CPU（第9章）

| 値 | 名前 |
|---|---|
| `0x14C` | x86 |
| `0x8664` | x64 |
| `0xAA64` | Arm64 |
| `0xA641` | Arm64EC |
| `0xA64E` | Arm64X |
| `0x1C4` | Arm（Thumb-2） |
| `0x0` | 不問 |

### COFFの`Characteristics`：ビット（第9章）

| 値 | 名前 |
|---|---|
| `0x1` | RELOCS_STRIPPED |
| `0x2` | EXECUTABLE_IMAGE |
| `0x20` | LARGE_ADDRESS_AWARE |
| `0x100` | 32BIT_MACHINE |
| `0x200` | DEBUG_STRIPPED |
| `0x1000` | SYSTEM |
| `0x2000` | DLL |

### `Subsystem`（第10章）

| 値 | 名前 |
|---|---|
| `0x1` | NATIVE |
| `0x2` | WINDOWS_GUI |
| `0x3` | WINDOWS_CUI |
| `0xA` | EFI_APPLICATION |

### `DllCharacteristics`：ビット（第10章）

| 値 | 名前 |
|---|---|
| `0x20` | HIGH_ENTROPY_VA |
| `0x40` | DYNAMIC_BASE |
| `0x80` | FORCE_INTEGRITY |
| `0x100` | NX_COMPAT |
| `0x200` | NO_ISOLATION |
| `0x400` | NO_SEH |
| `0x800` | NO_BIND |
| `0x1000` | APPCONTAINER |
| `0x4000` | GUARD_CF |
| `0x8000` | TERMINAL_SERVER_AWARE |

### セクションの性質：ビット（第12章）

| 値 | 名前 |
|---|---|
| `0x20` | CODE |
| `0x40` | INITIALIZED_DATA |
| `0x80` | UNINITIALIZED_DATA |
| `0x2000000` | DISCARDABLE |
| `0x10000000` | SHARED |
| `0x20000000` | EXECUTE |
| `0x40000000` | READ |
| `0x80000000` | WRITE |

### ベース再配置の種類（第16章）

| 値 | 名前 |
|---|---|
| `0x0` | ABSOLUTE（詰め物） |
| `0x3` | HIGHLOW |
| `0xA` | DIR64 |

### リソースの種類（第17章）

| 値 | 名前 |
|---|---|
| `0x1` | CURSOR |
| `0x2` | BITMAP |
| `0x3` | ICON |
| `0x4` | MENU |
| `0x5` | DIALOG |
| `0x6` | STRING |
| `0x9` | ACCELERATOR |
| `0xA` | RCDATA |
| `0xB` | MESSAGETABLE |
| `0xC` | GROUP_CURSOR |
| `0xE` | GROUP_ICON |
| `0x10` | VERSION |
| `0x18` | MANIFEST |

### デバッグ情報の種類（第21章）

| 値 | 名前 |
|---|---|
| `0x2` | CODEVIEW |
| `0xC` | VC_FEATURE |
| `0xD` | POGO |
| `0xE` | ILTCG |
| `0x10` | REPRO |
| `0x11` | EMBEDDED_PORTABLE_PDB |
| `0x13` | PDB_CHECKSUM |
| `0x14` | EX_DLLCHARACTERISTICS |

### Load Configの`GuardFlags`：ビット（第22章）

| 値 | 名前 |
|---|---|
| `0x100` | CF_INSTRUMENTED |
| `0x400` | CF_FUNCTION_TABLE_PRESENT |
| `0x800` | SECURITY_COOKIE_UNUSED |
| `0x1000` | PROTECT_DELAYLOAD_IAT |
| `0x2000` | DELAYLOAD_IAT_IN_ITS_OWN_SECTION |
| `0x4000` | CF_EXPORT_SUPPRESSION_INFO_PRESENT |
| `0x10000` | CF_LONGJUMP_TABLE_PRESENT |
| `0x400000` | EH_CONTINUATION_TABLE_PRESENT |

### `wRevision`（第23章）

| 値 | 名前 |
|---|---|
| `0x100` | 1.0 |
| `0x200` | 2.0 |

### `wCertificateType`（第23章）

| 値 | 名前 |
|---|---|
| `0x1` | X.509 |
| `0x2` | PKCS #7 SignedData |

### CLIヘッダーの`Flags`：ビット（第24章）

| 値 | 名前 |
|---|---|
| `0x1` | ILONLY |
| `0x2` | 32BITREQUIRED |
| `0x8` | STRONGNAMESIGNED |
| `0x10` | NATIVE_ENTRYPOINT |
| `0x20000` | 32BITPREFERRED |

## ELF

### CPU（第27章）

| 値 | 名前 |
|---|---|
| `0x3` | x86 |
| `0x3E` | x64 |
| `0xB7` | AArch64 |
| `0xF3` | RISC-V |

### ファイルの種類（`e_type`）（第27章）

| 値 | 名前 |
|---|---|
| `0x1` | ET_REL |
| `0x2` | ET_EXEC |
| `0x3` | ET_DYN |
| `0x4` | ET_CORE |

### `EI_CLASS`（第27章）

| 値 | 名前 |
|---|---|
| `0x1` | 32ビット |
| `0x2` | 64ビット |

### `EI_DATA`（第27章）

| 値 | 名前 |
|---|---|
| `0x1` | リトルエンディアン |
| `0x2` | ビッグエンディアン |

### `EI_OSABI`（第27章）

| 値 | 名前 |
|---|---|
| `0x0` | System V |
| `0x3` | GNU/Linux |

### セグメントの種類（`p_type`）（第28章）

| 値 | 名前 |
|---|---|
| `0x0` | PT_NULL |
| `0x1` | PT_LOAD |
| `0x2` | PT_DYNAMIC |
| `0x3` | PT_INTERP |
| `0x4` | PT_NOTE |
| `0x6` | PT_PHDR |
| `0x7` | PT_TLS |
| `0x6474E550` | PT_GNU_EH_FRAME |
| `0x6474E551` | PT_GNU_STACK |
| `0x6474E552` | PT_GNU_RELRO |
| `0x6474E553` | PT_GNU_PROPERTY |

### セグメントの権限（`p_flags`）：ビット（第28章）

| 値 | 名前 |
|---|---|
| `0x4` | R |
| `0x2` | W |
| `0x1` | X |

### セクションの種類（`sh_type`）（第29章）

| 値 | 名前 |
|---|---|
| `0x0` | NULL |
| `0x1` | PROGBITS |
| `0x2` | SYMTAB |
| `0x3` | STRTAB |
| `0x4` | RELA |
| `0x5` | HASH |
| `0x6` | DYNAMIC |
| `0x7` | NOTE |
| `0x8` | NOBITS |
| `0x9` | REL |
| `0xB` | DYNSYM |
| `0xE` | INIT_ARRAY |
| `0xF` | FINI_ARRAY |
| `0x11` | GROUP |
| `0x12` | SYMTAB_SHNDX |
| `0x13` | RELR |
| `0x6FFFFFF6` | GNU_HASH |
| `0x6FFFFFFD` | GNU_VERDEF |
| `0x6FFFFFFE` | GNU_VERNEED |
| `0x6FFFFFFF` | GNU_VERSYM |

### セクションの性質：ビット（第29章）

| 値 | 名前 |
|---|---|
| `0x1` | WRITE |
| `0x2` | ALLOC |
| `0x4` | EXECINSTR |
| `0x10` | MERGE |
| `0x20` | STRINGS |
| `0x40` | INFO_LINK |
| `0x400` | TLS |

### シンボルの結び付き（第30章）

| 値 | 名前 |
|---|---|
| `0x0` | LOCAL |
| `0x1` | GLOBAL |
| `0x2` | WEAK |
| `0xA` | GNU_UNIQUE |

### シンボルの種類（第30章）

| 値 | 名前 |
|---|---|
| `0x0` | NOTYPE |
| `0x1` | OBJECT |
| `0x2` | FUNC |
| `0x3` | SECTION |
| `0x4` | FILE |
| `0x6` | TLS |
| `0xA` | GNU_IFUNC |

### 動的セクションの種類（`d_tag`）（第31章）

| 値 | 名前 |
|---|---|
| `0x0` | DT_NULL |
| `0x1` | DT_NEEDED |
| `0x2` | DT_PLTRELSZ |
| `0x3` | DT_PLTGOT |
| `0x4` | DT_HASH |
| `0x5` | DT_STRTAB |
| `0x6` | DT_SYMTAB |
| `0x7` | DT_RELA |
| `0x8` | DT_RELASZ |
| `0x9` | DT_RELAENT |
| `0xA` | DT_STRSZ |
| `0xB` | DT_SYMENT |
| `0xC` | DT_INIT |
| `0xD` | DT_FINI |
| `0xE` | DT_SONAME |
| `0xF` | DT_RPATH |
| `0x11` | DT_REL |
| `0x12` | DT_RELSZ |
| `0x13` | DT_RELENT |
| `0x14` | DT_PLTREL |
| `0x15` | DT_DEBUG |
| `0x16` | DT_TEXTREL |
| `0x17` | DT_JMPREL |
| `0x18` | DT_BIND_NOW |
| `0x19` | DT_INIT_ARRAY |
| `0x1A` | DT_FINI_ARRAY |
| `0x1B` | DT_INIT_ARRAYSZ |
| `0x1C` | DT_FINI_ARRAYSZ |
| `0x1D` | DT_RUNPATH |
| `0x1E` | DT_FLAGS |
| `0x23` | DT_RELRSZ |
| `0x24` | DT_RELR |
| `0x25` | DT_RELRENT |
| `0x6FFFFEF5` | DT_GNU_HASH |
| `0x6FFFFFF0` | DT_VERSYM |
| `0x6FFFFFF9` | DT_RELACOUNT |
| `0x6FFFFFFA` | DT_RELCOUNT |
| `0x6FFFFFFB` | DT_FLAGS_1 |
| `0x6FFFFFFC` | DT_VERDEF |
| `0x6FFFFFFD` | DT_VERDEFNUM |
| `0x6FFFFFFE` | DT_VERNEED |
| `0x6FFFFFFF` | DT_VERNEEDNUM |

### `DT_FLAGS_1`：ビット（第31章）

| 値 | 名前 |
|---|---|
| `0x1` | NOW |
| `0x8000000` | PIE |

### `vd_flags`：ビット（第33章）

| 値 | 名前 |
|---|---|
| `0x1` | BASE |
| `0x2` | WEAK |

### 再配置の種類（x64）（第34章）

| 値 | 名前 |
|---|---|
| `0x1` | R_X86_64_64 |
| `0x2` | R_X86_64_PC32 |
| `0x4` | R_X86_64_PLT32 |
| `0x5` | R_X86_64_COPY |
| `0x6` | R_X86_64_GLOB_DAT |
| `0x7` | R_X86_64_JUMP_SLOT |
| `0x8` | R_X86_64_RELATIVE |
| `0xA` | R_X86_64_32 |
| `0x10` | R_X86_64_DTPMOD64 |
| `0x12` | R_X86_64_TPOFF64 |
| `0x25` | R_X86_64_IRELATIVE |
| `0x2A` | R_X86_64_REX_GOTPCRELX |

### 再配置の種類（AArch64）（第34章）

| 値 | 名前 |
|---|---|
| `0x101` | R_AARCH64_ABS64 |
| `0x102` | R_AARCH64_ABS32 |
| `0x105` | R_AARCH64_PREL32 |
| `0x113` | R_AARCH64_ADR_PREL_PG_HI21 |
| `0x115` | R_AARCH64_ADD_ABS_LO12_NC |
| `0x11B` | R_AARCH64_CALL26 |
| `0x11E` | R_AARCH64_LDST64_ABS_LO12_NC |
| `0x137` | R_AARCH64_ADR_GOT_PAGE |
| `0x138` | R_AARCH64_LD64_GOT_LO12_NC |
| `0x401` | R_AARCH64_GLOB_DAT |
| `0x402` | R_AARCH64_JUMP_SLOT |
| `0x403` | R_AARCH64_RELATIVE |
| `0x406` | R_AARCH64_TLS_TPREL |

## Mach-O

### ロードコマンド（第37章）

| 値 | 名前 |
|---|---|
| `0x2` | LC_SYMTAB |
| `0xB` | LC_DYSYMTAB |
| `0xC` | LC_LOAD_DYLIB |
| `0xD` | LC_ID_DYLIB |
| `0xE` | LC_LOAD_DYLINKER |
| `0x19` | LC_SEGMENT_64 |
| `0x1B` | LC_UUID |
| `0x1D` | LC_CODE_SIGNATURE |
| `0x22` | LC_DYLD_INFO |
| `0x26` | LC_FUNCTION_STARTS |
| `0x29` | LC_DATA_IN_CODE |
| `0x2A` | LC_SOURCE_VERSION |
| `0x32` | LC_BUILD_VERSION |
| `0x80000018` | LC_LOAD_WEAK_DYLIB |
| `0x8000001C` | LC_RPATH |
| `0x8000001F` | LC_REEXPORT_DYLIB |
| `0x80000022` | LC_DYLD_INFO_ONLY |
| `0x80000028` | LC_MAIN |
| `0x80000033` | LC_DYLD_EXPORTS_TRIE |
| `0x80000034` | LC_DYLD_CHAINED_FIXUPS |

### CPU（`cputype`）（第37章）

| 値 | 名前 |
|---|---|
| `0x100000C` | ARM64 |
| `0x1000007` | X86_64 |

### ファイルの種類（`filetype`）（第37章）

| 値 | 名前 |
|---|---|
| `0x1` | MH_OBJECT |
| `0x2` | MH_EXECUTE |
| `0x6` | MH_DYLIB |
| `0x7` | MH_DYLINKER |
| `0x8` | MH_BUNDLE |
| `0xA` | MH_DSYM |

### ヘッダーの`flags`：ビット（第37章）

| 値 | 名前 |
|---|---|
| `0x1` | NOUNDEFS |
| `0x4` | DYLDLINK |
| `0x80` | TWOLEVEL |
| `0x2000` | SUBSECTIONS_VIA_SYMBOLS |
| `0x8000` | WEAK_DEFINES |
| `0x10000` | BINDS_TO_WEAK |
| `0x100000` | NO_REEXPORTED_DYLIBS |
| `0x200000` | PIE |
| `0x800000` | HAS_TLV_DESCRIPTORS |

### 権限（`maxprot`、`initprot`）：ビット（第38章）

| 値 | 名前 |
|---|---|
| `0x1` | R |
| `0x2` | W |
| `0x4` | X |

### セクションの種類（`flags`の下位8ビット）（第38章）

| 値 | 名前 |
|---|---|
| `0x0` | S_REGULAR |
| `0x1` | S_ZEROFILL |
| `0x2` | S_CSTRING_LITERALS |
| `0x6` | S_NON_LAZY_SYMBOL_POINTERS |
| `0x7` | S_LAZY_SYMBOL_POINTERS |
| `0x8` | S_SYMBOL_STUBS |
| `0x9` | S_MOD_INIT_FUNC_POINTERS |
| `0x12` | S_THREAD_LOCAL_ZEROFILL |
| `0x13` | S_THREAD_LOCAL_VARIABLES |

### chained fixupsのポインターの形式（第43章）

| 値 | 名前 |
|---|---|
| `0x1` | ARM64E |
| `0x2` | 64 |
| `0x6` | 64_OFFSET |
| `0x9` | ARM64E_USERLAND |
| `0xC` | ARM64E_USERLAND24 |

### `imports_format`（第43章）

| 値 | 名前 |
|---|---|
| `0x1` | IMPORT |
| `0x2` | IMPORT_ADDEND |
| `0x3` | IMPORT_ADDEND64 |

### 署名の中身の印（第45章）

| 値 | 名前 |
|---|---|
| `0xFADE0CC0` | SuperBlob |
| `0xFADE0C02` | CodeDirectory |
| `0xFADE0C01` | Requirements |
| `0xFADE7171` | Entitlements |
| `0xFADE7172` | Entitlements（DER） |
| `0xFADE0B01` | CMS署名 |

### `type`（第45章）

| 値 | 名前 |
|---|---|
| `0x0` | CodeDirectory |
| `0x2` | Requirements |
| `0x5` | Entitlements |
| `0x7` | Entitlements（DER） |
| `0x1000` | 別のハッシュ方式のCodeDirectory |
| `0x10000` | CMS署名 |

### `flags`：ビット（第45章）

| 値 | 名前 |
|---|---|
| `0x2` | ADHOC |
| `0x10000` | RUNTIME |
| `0x20000` | LINKER_SIGNED |

### `hashType`（第45章）

| 値 | 名前 |
|---|---|
| `0x1` | SHA-1 |
| `0x2` | SHA-256 |
| `0x3` | SHA-256（20バイトに短縮） |
| `0x4` | SHA-384 |
