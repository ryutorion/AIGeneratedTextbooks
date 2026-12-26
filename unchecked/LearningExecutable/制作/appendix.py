"""付録A（フィールド早見表）、B（定数一覧）、D（用語集）のひな型を、本文とコードから作る。

  使い方: python appendix.py    （本文を生成したあとに実行し、続けて generate.py AA AB AD）
"""
import re, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / '制作/章'
chapters = sorted(((int(m[1]), p) for p in (ROOT / '本文').glob('第*章_*.md') if (m := re.match(r'第(\d+)章', p.name))))
# 章ごとの、表の題名（現れる順）
TITLES = {8: ['DOSヘッダー'], 9: ['COFFファイルヘッダー'], 10: ['オプショナルヘッダー（PE32+）'], 11: ['データディレクトリ'],
    12: ['セクションヘッダー（1件40バイト）'], 14: ['インポートのディスクリプター'], 15: ['エクスポートディレクトリ'],
    17: ['リソースのディレクトリ', 'リソースのディレクトリの項目'], 18: ['TLSディレクトリ'], 19: ['関数表の1件（x64）'],
    20: ['関数表の1件（Arm64）'], 21: ['デバッグディレクトリの1件'], 22: ['Load Config'], 23: ['証明書テーブルの1件'],
    24: ['CLIヘッダー'], 25: ['~ストリームの先頭'], 26: ['ハイブリッドメタデータ'], 27: ['ELFヘッダー'], 28: ['プログラムヘッダー'],
    29: ['セクションヘッダー'], 30: ['シンボル'], 33: ['要求する版（Verneed）'], 37: ['Mach-Oヘッダー', 'ロードコマンドの共通部分'],
    38: ['LC_SEGMENT_64', 'セクション（section_64）'], 39: ['Universal Binaryの先頭', 'Universal Binaryの項目'],
    40: ['LC_LOAD_DYLIB', 'LC_SYMTAB', 'シンボル（nlist_64）'], 42: ['LC_DYLD_INFO_ONLY'],
    43: ['ページごとの開始位置の表'], 45: ['CodeDirectory']}
PARTS = [('PE', 8, 26), ('ELF', 27, 36), ('Mach-O', 37, 45)]

def write(name, text): (OUT / name).write_text(text, encoding='utf-8', newline='\n')

# 付録A
HEAD = '| オフセット | サイズ | 名前 | 意味 |'
text = ('# 付録A フィールド早見表\n\n本文の「仕様を読む」にある表を、形式ごとに集めました。オフセットは、それぞれの構造の先頭からの距離です。'
        '意味を詳しく知りたいときは、かっこの中の章を見てください。\n\nPEのオプショナルヘッダーとLoad Config、ELFの各構造は、特に断りがなければ64ビット版です。\n')
for title, first, last in PARTS:
    text += f'\n## {title}\n'
    for n, path in chapters:
        if not first <= n <= last: continue
        lines, fence, i, found = path.read_text(encoding='utf-8').split('\n'), False, 0, 0
        while i < len(lines):
            if lines[i].startswith('```'): fence = not fence
            elif not fence and lines[i] == HEAD:
                rows = []
                while i < len(lines) and lines[i].startswith('|'): rows.append(lines[i]); i += 1
                text += f'\n### {TITLES[n][found]}（第{n}章）\n\n' + '\n'.join(rows) + '\n'
                found += 1
                continue
            i += 1
write('AA.md', text)

# 付録B
LABEL = {'MachineName': 'CPU', 'TypeName': 'ファイルの種類（`e_type`）', 'DynamicTag': '動的セクションの種類（`d_tag`）',
    'Flags1': '`DT_FLAGS_1`', 'X64Relocation': '再配置の種類（x64）', 'Arm64Relocation': '再配置の種類（AArch64）',
    'SectionType': 'セクションの種類（`sh_type`）', 'SectionFlags': 'セクションの性質', 'SegmentType': 'セグメントの種類（`p_type`）',
    'SegmentFlags': 'セグメントの権限（`p_flags`）', 'SymbolBinding': 'シンボルの結び付き', 'SymbolType': 'シンボルの種類',
    'PointerFormatName': 'chained fixupsのポインターの形式', 'BlobName': '署名の中身の印', 'CommandName': 'ロードコマンド',
    'CpuName': 'CPU（`cputype`）', 'FileTypeName': 'ファイルの種類（`filetype`）', 'HeaderFlags': 'ヘッダーの`flags`',
    'ProtectionName': '権限（`maxprot`、`initprot`）', 'SectionTypeName': 'セクションの種類（`flags`の下位8ビット）',
    'CliFlags': 'CLIヘッダーの`Flags`', 'CoffFlags': 'COFFの`Characteristics`', 'DebugType': 'デバッグ情報の種類',
    'GuardFlagNames': 'Load Configの`GuardFlags`', 'SubsystemName': '`Subsystem`', 'DllFlags': '`DllCharacteristics`',
    'RelocationType': 'ベース再配置の種類', 'ResourceType': 'リソースの種類'}
text = ('# 付録B 定数一覧\n\n`binlens`が名前を付けて表示する値の一覧です。`src/Binlens.Core`のコードから作りました。'
        '仕様で決められた値のすべてではありません。「ビット」とある表は、値を組み合わせて使います。\n')
def number(s, source):
    s = s.strip().replace('_', '')
    if re.fullmatch(r'0x[0-9A-Fa-f]+|\d+', s): return int(s, 0)
    m = re.search(rf'\b{s}\s*=\s*(0x[0-9A-Fa-f]+|\d+)', source)
    return int(m[1], 0)
for title, folder in (('PE', 'Pe'), ('ELF', 'Elf'), ('Mach-O', 'MachO')):
    text += f'\n## {title}\n'
    found = []
    everything = '\n'.join(p.read_text(encoding='utf-8') for p in (ROOT / 'src/Binlens.Core' / folder).glob('*.cs'))
    for path in (ROOT / 'src/Binlens.Core' / folder).glob('*.cs'):
        source = path.read_text(encoding='utf-8')
        chapter = int(re.match(r'\ufeff?// 第(\d+)章', source)[1])
        for m in re.finditer(r'(?:string> (\w+) = |"([^"]*)", )(?:Core\.)?Names\.(Of|Flags)\(', source):
            depth, end = 1, m.end()
            while depth: depth += {'(': 1, ')': -1}.get(source[end], 0); end += 1
            pairs = re.findall(r'\((\w+), "([^"]*)"\)', source[m.end():end])
            label = LABEL[m[1]] if m[1] else '`' + re.sub(r'^\[\{?i\}?\] |^\$?', '', m[2]) + '`'
            found.append((chapter, label, m[3] == 'Flags', [(number(v, everything), name) for v, name in pairs]))
    for chapter, label, flags, pairs in sorted(found, key=lambda x: x[0]):
        text += f'\n### {label}{"：ビット" if flags else ""}（第{chapter}章）\n\n| 値 | 名前 |\n|---|---|\n'
        text += ''.join(f'| `0x{v:X}` | {name} |\n' for v, name in pairs)
write('AB.md', text)

# 付録D
bodies = [(n, p.read_text(encoding='utf-8')) for n, p in chapters]
rows, missing = [], []
for line in (OUT.parent / '用語.txt').read_text(encoding='utf-8').splitlines():
    if not line.strip(): continue
    term, english, meaning, *fixed = line.split('\t')
    where = int(fixed[0]) if fixed else next((n for n, b in bodies if f'**{term}' in b), None)
    if where is None:
        missing.append(term); where = next((n for n, b in bodies if term in b), 0)
    rows.append((term, english, meaning, where))
text = ('# 付録D 用語集\n\n章の列は、その言葉を最初に説明した章です。\n\n| 用語 | 英語 | 意味 | 章 |\n|---|---|---|---|\n'
        + ''.join(f'| {t} | {e} | {m} | {w} |\n' for t, e, m, w in rows))
write('AD.md', text)
print(len(rows), '語', '太字の初出がない語:', missing)
