"""book/src/chNN.html から book/chNN.html を作り、コードとの一致を検査する。

  python tools/build_book.py ch01          生成して検査する
  python tools/build_book.py ch01 --check  検査だけを行う

本文中の <!--code step2/main.cpp--> は、book/src/chNN/step2/main.cpp の全文に置き換わる。
前のステップか前章の完成コードに同名のファイルがあれば比較し、変わった行に印を付ける。
<!--code /Common.props--> は、code/Common.props（全章で共有するファイル）を指す。
共有ファイルを後の章で変えたときは、変える前の内容を book/src/chNN/shared/ に残し、chNNの本文にはそれを使う。
"""
import difflib, html, re, sys
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC, BOOK, CODE = ROOT / "book/src", ROOT / "book", ROOT / "code"
CHAPTERS = [("ch01", "第1章 開発環境"), ("ch02", "第2章 ウィンドウ"), ("ch03", "第3章 デバイス"), ("ch04", "第4章 クラッシュ解析の土台"),
            ("ch05", "第5章 キューとコマンドプロセッサ"),
            ("ch06", "第6章 メモリ階層"),
            ("ch07", "第7章 シェーダーのコンパイル"),
            ("ch08", "第8章 最初のコンピュート"),
            ("ch09", "第9章 スワップチェーン"),
            ("ch10", "第10章 バリアと画面クリア"),
            ("ch11", "第11章 フレームの多重化"),
            ("ch12", "第12章 最初の三角形"),
            ("ch13", "第13章 頂点とルート定数"),
            ("ch14", "第14章 リサイズと提示の制御"),
            ("ch15", "第15章 ベクトルと行列"),
            ("ch16", "第16章 座標変換と投影"),
            ("ch17", "第17章 深度とReversed-Z"),
            ("ch18", "第18章 カメラ"),
            ("ch19", "第19章 テクスチャ"),
            ("ch20", "第20章 ミップマップとsRGB"),
            ("ch21", "第21章 ライティング"),
            ("ch22", "第22章 メッシュ"),
            ("ch23", "第23章 シーン描画"),
            ("ch24", "第24章 フレーム管理"),
            ("ch25", "第25章 シャドウ"),
            ("ch26", "第26章 HDRとトーンマップ"),
            ("ch27", "第27章 PBR（直接光）"),
            ("ch28", "第28章 PBR（環境光）"),
            ("ch29", "第29章 ポストプロセス"),
            ("ch30", "第30章 パスの整理と並列記録"),
            ("ch31", "第31章 ヒープの自作管理"),
            ("ch32", "第32章 常駐管理"),
            ("ch33", "第33章 従来方式の読み込み"),
            ("ch34", "第34章 DirectStorageへの置換"),
            ("ch35", "第35章 圧縮とGPU展開"),
            ("ch36", "第36章 GACLとビルド工程"),
            ("ch37", "第37章 テクスチャストリーミング"),
            ("ch38", "第38章 方式の比較"),
            ("ch39", "第39章 計測の作法"),
            ("ch40", "第40章 GPU Trace"),
            ("ch41", "第41章 非同期コンピュート"),
            ("ch42", "第42章 CPU側とPSO生成"),
            ("ch43", "第43章 TDRとデバイスロスト"),
            ("ch44", "第44章 Dump Filesの導入"),
            ("ch45", "第45章 解析演習1: ハング"),
            ("ch46", "第46章 解析演習2: 不正参照"),
            ("ch47", "第47章 クラッシュ解析の運用"),
            ("ch48", "第48章 Aftermathと3つの手法の比較"),
            ("ch49", "第49章 バインドレス"),
            ("ch50", "第50章 GPU駆動描画"),
            ("ch51", "第51章 メッシュシェーダー"),
            ("ch52", "第52章 レイトレーシング1"),
            ("ch53", "第53章 レイトレーシング2"),
            ("ch54", "第54章 SER"),
            ("ch55", "第55章 Opacity Micromaps"),
            ("ch56", "第56章 Work Graphs"),
            ("ch57", "第57章 総合演習")]

CPP = re.compile(
    r"(?P<c>//[^\n]*)|(?P<s>\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*')|(?P<p>^[ \t]*#\w+[^\n]*)"
    r"|(?P<k>\b(?:alignas|auto|bool|break|case|char|class|const|constexpr|continue|default|do|double|else|enum|extern|false"
    r"|float|for|if|inline|int|namespace|new|noexcept|nullptr|operator|private|public|return|sizeof|static|static_assert"
    r"|static_cast|struct|switch|template|this|true|typename|unsigned|using|void|volatile|wchar_t|while)\b)"
    r"|(?P<n>\b(?:0x[0-9A-Fa-f']+|\d[\d'.]*)[uUlLfF]*\b)", re.M)
XML = re.compile(r"(?P<c><!--.*?-->)|(?P<k></?[\w.]+|/?>)|(?P<s>\"[^\"\n]*\")", re.S)


def highlight(text, name):
    rule = CPP if name.endswith((".cpp", ".h", ".hlsl")) else XML
    out, pos = [], 0
    for m in rule.finditer(text):
        out.append(html.escape(text[pos:m.start()], quote=False))
        # 行ごとに分割しても壊れないよう、色付けは行をまたがせない
        out.append("\n".join(f'<i class="{m.lastgroup}">{html.escape(x, quote=False)}</i>' for x in m.group().split("\n")))
        pos = m.end()
    return "".join(out) + html.escape(text[pos:], quote=False)


def source(chapter, ref):
    if not ref.startswith("/"): return SRC / chapter / ref
    kept = SRC / chapter / "shared" / ref[1:]
    return kept if kept.exists() else CODE / ref[1:]


def code_block(chapter, ref):
    path = source(chapter, ref)
    text = path.read_text(encoding="utf-8").rstrip("\n")
    lines, changed, note = text.split("\n"), set(), "新規"
    label = "code/" + ref[1:]
    older = []
    if not ref.startswith("/"):
        step, name = ref.split("/", 1)
        label = f"code/{chapter}/{name}"
        number = int(chapter[2:])
        # 比較の相手は、直近のステップ。なければ前章の完成コード。
        older = [(SRC / chapter / f"step{n}" / name, "") for n in range(int(step[4:]) - 1, 0, -1)]
        older.append((CODE / f"ch{number - 1:02}" / name, f"第{number - 1}章から"))
    else:
        number = int(chapter[2:])
        older = [(SRC / f"ch{n:02}" / "shared" / ref[1:], f"第{n}章から") for n in range(number - 1, 0, -1)]
    if older:
        for before, since in older:
            if before.exists():
                old, removed = before.read_text(encoding="utf-8").rstrip("\n").split("\n"), 0
                for tag, a, b, c, d in difflib.SequenceMatcher(None, old, lines, False).get_opcodes():
                    if tag != "equal":
                        changed.update(range(c, d))
                        removed += tag == "delete" and b - a
                note = f"{since}変更 {len(changed)}行" + (f"、削除 {removed}行" if removed else "")
                if old == lines: note = f"{since or '前のステップから'}変更なし"
                break
    # 改行はspanの中に置く。外に置くと、行がブロック表示のため空行が増える
    rows = highlight(text, path.name).split("\n")
    body = "".join(f'<span class="{"l ch" if i in changed else "l"}">{x}{chr(10) if i + 1 < len(rows) else ""}</span>'
                   for i, x in enumerate(rows))
    return (f'<figure class="code" data-src="{html.escape(ref)}"><figcaption><b>{html.escape(label)}</b>'
            f'<span>{note}</span><button type="button" class="copy">コピー</button></figcaption>'
            f'<pre tabindex="0"><code>{body}</code></pre></figure>')


def contents(body):
    items = re.findall(r'<h([23]) id="([^"]+)">(.*?)</h\1>', body)
    out, deep = ["<ol>"], False
    for i, (level, ident, title) in enumerate(items):
        if level == "2":
            if deep: out.append("</ol>")
            if i: out.append("</li>")
            out.append(f'<li><a href="#{ident}">{title}</a>'); deep = False
        else:
            if not deep: out.append("<ol>"); deep = True
            out.append(f'<li><a href="#{ident}">{title}</a></li>')
    return "".join(out) + ("</ol>" if deep else "") + "</li></ol>"


def link(index, mark):
    if not 0 <= index < len(CHAPTERS): return "<span></span>"
    name, title = CHAPTERS[index]
    text = mark.format(title)
    return f'<a href="{name}.html">{text}</a>' if (SRC / f"{name}.html").exists() else f"<span>{text}（執筆予定）</span>"


def build(chapter):
    body = (SRC / f"{chapter}.html").read_text(encoding="utf-8")
    body = re.sub(r"<!--code (\S+)-->", lambda m: code_block(chapter, m.group(1)), body)
    toc = contents(body)
    body = re.sub(r'<h([23]) id="([^"]+)">(.*?)</h\1>', r'<h\1 id="\2"><a class="anchor" href="#\2">\3</a></h\1>', body)
    index = [c[0] for c in CHAPTERS].index(chapter)
    nav = f'<nav class="pager" aria-label="前後の章">{link(index - 1, "← {}")}{link(index + 1, "{} →")}</nav>'
    page = (SRC / "template.html").read_text(encoding="utf-8")
    for key, value in {"{{title}}": CHAPTERS[index][1], "{{style}}": (SRC / "style.css").read_text(encoding="utf-8"),
                       "{{script}}": (SRC / "script.js").read_text(encoding="utf-8"), "{{toc}}": toc, "{{nav}}": nav,
                       "{{body}}": body}.items():
        page = page.replace(key, value)
    (BOOK / f"{chapter}.html").write_text(page, encoding="utf-8", newline="\n")


class Page(HTMLParser):
    """生成後のHTMLだけを見て、表示されるコードと構造を取り出す。"""
    def __init__(self):
        super().__init__()
        self.codes, self.ids, self.hrefs, self.outside = [], [], [], []
        self.ref, self.inside = None, False

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if "id" in a: self.ids.append(a["id"])
        if tag == "a": self.hrefs.append(a.get("href", ""))
        if tag in ("script", "img", "iframe") and not a.get("src", "data:").startswith("data:") or tag == "link": self.outside.append(tag)
        if tag == "figure" and "data-src" in a: self.ref = a["data-src"]
        if tag == "code" and self.ref: self.inside = True; self.codes.append([self.ref, ""])

    def handle_endtag(self, tag):
        if tag == "code": self.inside = False
        if tag == "figure": self.ref = None

    def handle_data(self, data):
        if self.inside: self.codes[-1][1] += data


def check(chapter):
    page, errors = Page(), []
    page.feed((BOOK / f"{chapter}.html").read_text(encoding="utf-8"))
    latest = {}
    for ref, text in page.codes:
        if text != source(chapter, ref).read_text(encoding="utf-8").rstrip("\n"): errors.append(f"本文と元ファイルが違う: {ref}")
        latest[ref if ref.startswith("/") else ref.split("/", 1)[1]] = text
    skip = {"bin", "obj", ".vs"}
    for path in (CODE / chapter).rglob("*"):
        parts = path.relative_to(CODE / chapter).parts
        if path.is_dir() or skip & set(parts) or path.suffix == ".user": continue
        name = "/".join(parts)
        if name not in latest: errors.append(f"本文に載っていない: code/{chapter}/{name}")
        elif latest[name] != path.read_text(encoding="utf-8").rstrip("\n"): errors.append(f"完成コードと違う: code/{chapter}/{name}")
    errors += [f"idの重複: {i}" for i in {x for x in page.ids if page.ids.count(x) > 1}]
    errors += [f"リンク先がない: {h}" for h in page.hrefs if h.startswith("#") and h[1:] not in page.ids]
    errors += [f"外部ファイルへの依存: {t}" for t in page.outside]
    print("\n".join(errors) or f"{chapter}: 一致（コード {len(page.codes)}個、完成ファイル {len([n for n in latest])}個）")
    return bool(errors)


if __name__ == "__main__":
    if "--check" not in sys.argv: build(sys.argv[1])
    sys.exit(check(sys.argv[1]))
