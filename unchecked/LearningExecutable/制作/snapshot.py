"""第N章終了時点のソースを組み立てる。  使い方: python snapshot.py N 出力先

- 先頭行が「// 第K章」の.csファイルは、K <= N のときだけ含める。
- 行末が「// 第K章」の行は、K <= N のときだけ残す（目印そのものは取り除く）。
- 旧版/AA-BB/ にあるファイルは、AA <= N <= BB のあいだ本来のファイルの代わりに使う。
"""
import re, shutil, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEAD = re.compile(r'^// 第(\d+)章')
TAIL = re.compile(r'^(.*\S)\s*// 第(\d+)章$')

def load(path, n):
    """章Nでの中身。まだ存在しない章なら None。"""
    for d in sorted((ROOT / '制作/旧版').iterdir()):
        a, b = map(int, d.name.split('-'))
        if a <= n <= b and (d / path).exists():
            return strip((d / path).read_text('utf-8'), n)
    text = (ROOT / path).read_text('utf-8')
    if 'Viewer' in path and n < 48: return None
    m = HEAD.match(text)
    if m and int(m[1]) > n: return None
    if path.endswith('.slnx') and n < 48:
        text = ''.join(l for l in text.splitlines(True) if 'Viewer' not in l)
    return strip(text, n) if path.endswith('.cs') else text

def strip(text, n):
    out = []
    for line in text.splitlines():
        m = TAIL.match(line)
        if m:
            if int(m[2]) > n: continue
            line = m[1]
        out.append(line)
    return '\n'.join(out) + '\n'

def added_lines(path, n):
    """章Nで加わった行だけを返す。"""
    result = []
    for line in (ROOT / path).read_text('utf-8').splitlines():
        m = TAIL.match(line)
        if m and int(m[2]) == n: result.append(m[1])
    return result

def files():
    return [p.relative_to(ROOT).as_posix() for p in (ROOT / 'src').rglob('*')
            if p.is_file() and not {'bin', 'obj'} & set(p.parts)]

if __name__ == '__main__':
    n, out = int(sys.argv[1]), Path(sys.argv[2])
    for f in files():
        text = load(f, n)
        if text is None: continue
        target = out / Path(f).relative_to('src')
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text, 'utf-8', newline='\n')
