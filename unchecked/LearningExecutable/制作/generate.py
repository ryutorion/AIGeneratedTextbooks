"""本文のひな型（制作/章/*.md）から本文/*.mdを作る。

  使い方: python generate.py [章番号や名前 ...]

ひな型の中の {{…}} を、実物から作った内容に置き換える。
  {{code :: src/…}}            その章の時点でのファイル全体
  {{diff :: src/…}}            前章からの変更点
  {{part 開始 終了 :: src/…}}   開始を含む行から終了を含む行まで
  {{dump [name=伏せた名前] :: ファイル 位置 長さ}}
  {{run [条件] :: コマンド…}}    その章の時点のbinlensの出力
  {{tool [条件] :: コマンド…}}   dumpbin、readelfなどの出力
  {{patch [条件] :: ファイル | 位置 | 16進 | コマンド（ファイル名は@）}}
  {{table [under=…] [partial] :: コマンド … 改行のあと「名前 | 意味」の行}}
  {{tests}}                    その章の時点でのテスト結果
条件は head=N、skip=N、grep=正規表現、after=N（grepの後ろに続ける行数）。
"""
import difflib, glob, os, re, shlex, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import snapshot

ROOT = Path(__file__).resolve().parent.parent
WORK = Path(os.environ['BINLENS_WORK'])    # samples/ があり、書き込んでよい場所
BUILDS = Path(os.environ['BINLENS_BUILDS'])  # 章ごとにビルドしたもの
VS = r'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools'
TOOLS = {'dumpbin': next(iter(glob.glob(VS + r'\MSVC\14.52*\bin\Hostx64\x64\dumpbin.exe')), 'dumpbin')}
for name in ('llvm-readobj', 'llvm-objdump', 'llvm-nm'):
    TOOLS[name] = VS + rf'\Llvm\x64\bin\{name}.exe'

class Bad(Exception): pass

def options(text):
    result = {}
    for item in shlex.split(text):
        key, _, value = item.partition('=')
        result[key] = value or True
    return result

def execute(command, cwd):
    env = dict(os.environ, WSL_UTF8='1', LC_ALL='C', WSLENV='LC_ALL')
    p = subprocess.run(command, cwd=cwd, capture_output=True, env=env)
    out = (p.stdout + p.stderr)
    for enc in ('utf-8', 'cp932'):
        try: return out.decode(enc).replace('\r\n', '\n')
        except UnicodeDecodeError: pass
    raise Bad(f'文字コードが不明: {command}')

def binlens(n, args, cwd):
    exe = BUILDS / f'{n:02}' / 'Binlens.Cli/bin/Debug/net10.0/binlens.exe'
    if not exe.exists(): raise Bad(f'第{n}章のビルドがありません')
    return execute([str(exe), *shlex.split(args)], cwd)

def select(text, opt):
    """出力から必要な行だけを選ぶ。(本文, 省略したか)"""
    text = re.sub('[\x00-\x08\x0b-\x1f\x7f-\x9f\ufffd]', '.', text)  # 制御文字は本文に入れない
    lines = [l.rstrip() for l in text.strip('\n').split('\n')]
    total = lines
    if 'grep' in opt:
        after, keep = int(opt.get('after', 0)), set()
        for i, l in enumerate(lines):
            if re.search(opt['grep'], l): keep.update(range(i, min(len(lines), i + after + 1)))
        if not keep: raise Bad(f"grep={opt['grep']} に一致する行がない")
        lines = [lines[i] for i in sorted(keep)]
    lines = lines[int(opt.get('skip', 0)):]
    if 'head' in opt: lines = lines[:int(opt['head'])]
    if len(lines) > 90: raise Bad(f'出力が{len(lines)}行もある')
    if not any(lines): raise Bad('出力が空')
    return '\n'.join(lines), len(lines) < len(total)

def console(command, text, opt):
    body, cut = select(text, opt)
    return f'```text\n> {command}\n{body}\n```' + ('\n\n（出力は抜粋）' if cut else '')

def language(path):
    return {'.cs': 'csharp', '.csproj': 'xml', '.xaml': 'xml', '.props': 'xml', '.slnx': 'xml', '.ps1': 'powershell',
        '.cpp': 'cpp', '.c': 'c', '.sh': 'sh', '.rc': 'text', '.map': 'text', '.tbd': 'yaml'}[Path(path).suffix]

def source(path, n):
    if path.startswith('src/'):
        text = snapshot.load(path, n)
        if text is None: raise Bad(f'{path}は第{n}章にまだない')
        return text
    return (ROOT / path).read_text('utf-8-sig')

def nodes(text):
    """binlensの木の出力を (深さ, 位置, 長さ, 名前) にする。"""
    for line in text.split('\n'):
        m = re.match(r'^([0-9A-F]{8}) +([0-9A-F]+)  ( *)(.*?)(?: = .*)?$', line) or re.match(r'^( {15})()  ( *)(\S.*?)(?: = .*)?$', line)
        if m: yield len(m[3]) // 2, int(m[1].strip() or '0', 16), int(m[2] or '0', 16), m[4]

def table(n, opt, command, rows, cwd):
    items = list(nodes(binlens(n, command, cwd)))
    under = opt.get('under')
    start = next((i for i, x in enumerate(items) if under is None or x[3].startswith(under)), None)
    if start is None: raise Bad(f'{under} が見つからない')
    depth, base, _, _ = items[start]
    children = []
    for d, at, size, name in items[start + 1:]:
        if d <= depth: break
        if d == depth + 1: children.append((at - base, size, name))
    out, used = ['| オフセット | サイズ | 名前 | 意味 |', '|---|---|---|---|'], 0
    for row in rows:
        name, _, meaning = (x.strip() for x in row.partition('|'))
        found = next((c for c in children[used:] if c[2] == name), None)
        if found is None: raise Bad(f'表の {name} が出力にない: {children}')
        index = children.index(found, used)
        if index != used and 'partial' not in opt: raise Bad(f'{children[used][2]} が表から抜けている')
        used = index + 1
        out.append(f'| 0x{found[0]:02X} | {found[1]} | `{name}` | {meaning} |')
    if used != len(children) and 'partial' not in opt: raise Bad(f'{children[used][2]} 以降が表から抜けている')
    return '\n'.join(out)

def render(n, verb, opt, arg, rest, cwd):
    if isinstance(opt, dict): n = int(opt.pop('at', n))  # at=N: 第N章時点のツールを使う
    if verb == 'code':
        return f'**`{arg}`**\n\n```{language(arg)}\n{source(arg, n).strip()}\n```'
    if verb == 'diff':
        old = (snapshot.load(arg, n - 1) or '').splitlines()
        new = source(arg, n).splitlines()
        lines = [l for l in difflib.unified_diff(old, new, lineterm='', n=2)][2:]
        if not lines: raise Bad(f'{arg} に変更がない')
        return f'**`{arg}`**（変更点。`+`の行を足し、`-`の行を消す）\n\n```diff\n' + '\n'.join(lines) + '\n```'
    if verb == 'part':
        begin, end = opt
        lines = source(arg, n).splitlines()
        a = next((i for i, l in enumerate(lines) if begin in l), None)
        if a is None: raise Bad(f'{arg} に {begin} がない')
        b = next((i for i in range(a, len(lines)) if end in lines[i] and i > a), None)
        if b is None: raise Bad(f'{arg} に {end} がない')
        body = lines[a:b + 1]
        pad = min(len(l) - len(l.lstrip()) for l in body if l.strip())
        return f'`{arg}`より\n\n```{language(arg)}\n' + '\n'.join(l[pad:] for l in body) + '\n```'
    if verb == 'dump':
        file, at, length = arg.split()
        text = binlens(max(n, 3), f'dump {arg}', cwd)
        shown = opt.get('name') or f'`{file}`'  # 総合演習では、読むまでファイル名を伏せる
        return f'{shown}の{at}から\n\n```text\n{text.rstrip()}\n```'
    if verb == 'run':
        return console(f'binlens {arg}', binlens(n, arg, cwd), opt)
    if verb == 'tool':
        parts = shlex.split(arg)
        real = [TOOLS.get(parts[0], parts[0]), *parts[1:]]
        return console(arg, execute(real, cwd), opt)
    if verb == 'patch':
        file, at, data, command = (x.strip() for x in arg.split('|'))
        raw, new = bytearray((WORK / file).read_bytes()), bytes.fromhex(data)
        offset = int(at, 16)
        before = raw[offset:offset + len(new)]
        if before == new: raise Bad('書き換えても変わらない')
        raw[offset:offset + len(new)] = new
        (cwd / 'patched.bin').write_bytes(raw)
        shown = command.replace('@', 'patched.bin')
        if shown.split()[0] in TOOLS or shown.startswith('wsl'):
            parts = shlex.split(shown)
            text = execute([TOOLS.get(parts[0], parts[0]), *parts[1:]], cwd)
        else:
            text, shown = binlens(n, shown, cwd), 'binlens ' + shown
        return (f'```powershell\n.\\samples\\patch.ps1 {file} {at} "{data}"\n```\n\n'
            f'元の値は`{before.hex(" ").upper()}`です。\n\n' + console(shown, text, opt))
    if verb == 'table':
        return table(n, opt, arg, rest, cwd)
    if verb == 'tests':
        m = re.search(r'Failed: +(\d+), Passed: +(\d+), Skipped: +(\d+)', (BUILDS / f'{n:02}.log').read_text('utf-8', 'replace'))
        if not m or m[1] != '0': raise Bad('テストが成功していない')
        return f'```text\n> dotnet test src/Binlens.Tests\n成功: {m[2]}、失敗: {m[1]}、スキップ: {m[3]}\n```'
    raise Bad(f'未知の指定 {verb}')

def build(path):
    m = re.match(r'(\d+)', path.stem)
    n = int(m[1]) if m else 50
    text, errors = path.read_text('utf-8'), []
    cwd = WORK / 'gen' / path.stem
    cwd.mkdir(parents=True, exist_ok=True)
    if not (cwd / 'samples').exists():
        subprocess.run(['cmd', '/c', 'mklink', '/J', str(cwd / 'samples'), str(WORK / 'samples')], capture_output=True)
    def replace(m):
        head, _, arg = m[1].strip().partition('::')
        verb, _, opt = head.strip().partition(' ')
        lines = arg.strip().split('\n')
        try:
            opt = shlex.split(opt) if verb == 'part' else options(opt)
            return render(n, verb, opt, lines[0].strip(), [l for l in lines[1:] if l.strip()], cwd)
        except (Bad, StopIteration, ValueError, OSError) as e:
            errors.append(f'{path.stem}: {m[1].strip().splitlines()[0]} → {e}')
            return '!!'
    result = re.sub(r'\{\{(.*?)\}\}', replace, text, flags=re.S) if '{{' in text else text
    if re.search(re.escape(os.environ.get('USERNAME') or os.environ.get('USER') or '\0'), result, re.I): errors.append(f'{path.stem}: ユーザー名が混じっている')
    title = re.match(r'# (.+)', result)
    if not title: errors.append(f'{path.stem}: 見出しがない')
    if not errors:
        name = title[1].replace('：', '_').replace(' ', '_').replace('/', '／')
        for old in (ROOT / '本文').glob('*.md'):
            if old.stem.split('_')[0] == name.split('_')[0] and old.stem != name: old.unlink()
        (ROOT / '本文' / f'{name}.md').write_text(result.rstrip() + '\n', 'utf-8', newline='\n')
    return errors, len(result)

if __name__ == '__main__':
    wanted = sys.argv[1:]
    paths = [p for p in sorted((ROOT / '制作/章').glob('*.md')) if not wanted or any(p.stem == w or p.stem.startswith(w + '_') for w in wanted)]
    with ThreadPoolExecutor(6) as pool: results = list(pool.map(build, paths))
    for errors, _ in results: print(*errors, sep='\n', end='\n' if errors else '')
    print(f'{len(paths)}本、エラー{sum(len(e) for e, _ in results)}件、合計{sum(s for _, s in results):,}文字')
