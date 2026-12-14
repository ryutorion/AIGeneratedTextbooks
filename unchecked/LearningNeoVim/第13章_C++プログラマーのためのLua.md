# 第13章 C++プログラマーのための Lua

> **この章のねらい**：Neovim の設定とプラグインを書くための言語 Lua を、C++ と比べながら身につけます。C++ と似ているところより、C++ の感覚で書くとつまずくところを中心に学びます。

Lua は小さな言語です。予約語は 21 個しかなく、データ構造は「テーブル」1 種類だけです。C++ をすでに書ける人なら、文法そのものは 1 日で読めるようになります。

ただし、小さいからこそ C++ とは前提が違うところがあります。配列の添字が 1 から始まる、`0` が真として扱われる、`local` を付け忘れるとグローバル変数になる、といった点です。この章では、そうした「C++ の感覚で書くと間違えるところ」を順に確かめていきます。

Neovim が組み込んでいるのは **Lua 5.1**（の高速な実装である LuaJIT）です。ネットで Lua を調べるときは、5.2 以降の機能（`goto`、整数型、`//` 演算子など）が混ざっていないか気を付けてください。Neovim の Lua で使えるのは 5.1 の機能です。

## 13.1 Lua を動かす

Lua のコードを試す方法は 3 つあります。

### 1 行だけ試す：`:lua` と `:=`

Neovim のコマンドラインで、`:lua` に続けて Lua のコードを書くと実行できます。

```vim
:lua print("hello, " .. "lua")
```

`..` は文字列をつなぐ演算子です。式の値を見たいだけなら、`:=` が便利です。

```vim
:= 7 / 2
```

`3.5` と表示されます。`:= 式` は `:lua print(vim.inspect(式))` と同じ意味で、テーブル（13.5 節）の中身もわかりやすく表示してくれます。

### ファイルに書いて実行する：`nvim -l`

数行を超えるコードは、ファイルに書いて実行します。練習用のフォルダーを作りましょう。PowerShell で次のように実行します。

```powershell
New-Item -ItemType Directory -Force "$env:USERPROFILE\lua-practice"
cd "$env:USERPROFILE\lua-practice"
nvim basics.lua
```

`basics.lua` に次の 1 行を書いて保存し、Neovim を閉じます。

```lua
print(type(nil), type(true), type(42), type(3.5), type("text"), type({}), type(print))
```

PowerShell で次のように実行します。

```powershell
nvim -l basics.lua
```

```
nil     boolean number  number  string  table   function
```

`nvim -l` は、Lua のファイルを実行して、すぐに終了します。画面は開かず、`print()` の出力は PowerShell に表示されます。自分の `init.lua` は読まれないので、設定に左右されずに Lua だけを試せます。`print()` に複数の値を渡すと、タブで区切って表示されます。

### 編集中のファイルを実行する：`:source %`

第12章で使った `:source %` でも、編集中の Lua ファイルを実行できます。Neovim を開いたまま試せるので、設定を書くときに便利です。この章では、出力が見やすい `nvim -l` を使います。

## 13.2 値と型

先ほどの出力のとおり、Lua の値には次の型があります。変数そのものには型が無く、値が型を持ちます。C++ の `auto` だけで書いているようなものですが、`auto` と違って、同じ変数にあとから別の型の値を入れられます。

| Lua の型 | 値の例 | C++ で近いもの |
|---|---|---|
| `nil` | `nil` | `nullptr`、`std::nullopt`。「値が無い」ことを表す |
| `boolean` | `true`、`false` | `bool` |
| `number` | `42`、`3.5`、`0x1F` | `double`（整数と小数の区別が無い） |
| `string` | `"text"`、`'text'` | 変更できない `std::string` |
| `table` | `{ 1, 2, 3 }`、`{ name = "lua" }` | `std::vector` と `std::unordered_map` を兼ねたもの |
| `function` | `print`、`function() end` | 関数ポインターとラムダ式を兼ねたもの |

### 真と偽

C++ プログラマーが最初につまずくのがここです。Lua では、**`nil` と `false` だけが偽**です。`0` も空文字列 `""` も真になります。

`basics.lua` の内容を次のように書き換えて、`nvim -l basics.lua` で実行してみてください。

```lua
if 0 then print("0 is true") end
if "" then print("empty string is true") end
if not nil then print("nil is false") end
```

```
0 is true
empty string is true
nil is false
```

C++ の `if (count)` のつもりで `if count then` と書くと、`count` が `0` でも条件は成り立ちます。数値を調べるときは、`if count > 0 then` のように比べる式を書きましょう。

### 数値

Lua 5.1 の数値は、すべて倍精度の浮動小数点数（C++ の `double`）です。整数は 2 の 53 乗までなら正確に表せるので、行番号やカウンターに使う範囲で困ることはありません。ただし、割り算には注意が必要です。

```lua
print(7 / 2)              -- 3.5（C++ の int 同士の割り算と違い、切り捨てない）
print(math.floor(7 / 2))  -- 3（切り捨てたいときは math.floor を使う）
print(7 % 2)              -- 1（剰余）
print(2 ^ 10)             -- 1024（べき乗）
```

`--` から行末まではコメントです。`/` は常に小数まで計算します。C++ の整数の割り算のように切り捨てたいときは、`math.floor` を使います。Lua 5.3 以降にある整数の割り算 `//` は、Neovim の Lua では使えません。

### 文字列

文字列は `"` でも `'` でも囲めます。一度作った文字列は変更できません。文字列を操作する関数は、新しい文字列を返します。

```lua
local s = "neovim"
print(s .. " 0.13")        -- neovim 0.13（.. でつなぐ）
print(#s)                  -- 6（# で長さ）
print(s:upper())           -- NEOVIM
print(#"日本語")           -- 9
print("10" + 1)            -- 11
print("10" .. 1)           -- 101
print(1 == "1")            -- false
```

いくつか注意点があります。

- `#` が返すのは**バイト数**です。UTF-8 の日本語は 1 文字が 3 バイトなので、`#"日本語"` は 9 になります。文字数を数えたいときは、Neovim が用意している `vim.fn.strchars()` を使います（第16章）。
- `s:upper()` は `string.upper(s)` と同じ意味です。`:` を使った呼び出しは 13.7 節で説明します。`upper()` が大文字にするのは ASCII の英字だけで、textkit の `to_upper` と同じ制限があります。
- `"10" + 1` のように、数値の演算に文字列を使うと、Lua は文字列を数値に変換します。逆に `..` では数値が文字列に変換されます。便利なようですが、意図しない変換の原因になるので、`tonumber()` や `tostring()` で明示的に変換するようにしましょう。
- `==` は型が違えば必ず `false` です。`1 == "1"` は `false` になります。

### 演算子の違い

C++ と書き方が違う演算子をまとめておきます。

| 意味 | C++ | Lua |
|---|---|---|
| 等しくない | `a != b` | `a ~= b` |
| かつ、または、否定 | `&&`、`\|\|`、`!` | `and`、`or`、`not` |
| 文字列の連結 | `a + b`（`std::string`） | `a .. b` |
| 長さ | `v.size()`、`s.size()` | `#v`、`#s` |
| 複合代入 | `n += 1`、`++n` | `n = n + 1`（複合代入は無い） |
| 三項演算子 | `c ? a : b` | `c and a or b`（下の注意を参照） |

Lua の `and` と `or` は、`true` や `false` ではなく、評価した値そのものを返します。`a or b` は「`a` が真なら `a`、そうでなければ `b`」です。これを使った `x = x or 10`（`x` が `nil` なら 10 を入れる）は、Lua でよく見る書き方です。C++ の `value_or(10)` にあたります。

`c and a or b` は三項演算子の代わりによく使われますが、`a` が `nil` か `false` のときは、`c` が真でも `b` になってしまいます。`a` が偽になりうるときは、`if` 文で書いてください。

## 13.3 local：変数のスコープ

Lua で最も大事な習慣は、**変数には必ず `local` を付ける**ことです。

```lua
local function set_count()
  count = 1        -- local を付け忘れた
end

set_count()
print(count)       -- 1
```

関数の中で代入した `count` が、関数の外からも見えています。Lua では、`local` を付けずに代入した変数は**グローバル変数**になるからです。C++ なら宣言していない変数はコンパイルエラーになりますが、Lua では黙ってグローバル変数が作られます。

Neovim の中では、自分の `init.lua` も、すべてのプラグインも、同じ 1 つの Lua の環境で動いています。グローバル変数を作ると、ほかのプラグインの変数とぶつかるおそれがあります。必ず `local` を付けましょう。第39章で導入する lua-language-server は、`local` の付け忘れを警告してくれます。

`local` を付けた変数のスコープは、C++ と同じくブロックの中だけです。Lua のブロックは、`{` と `}` の代わりに、`do`、`then` などで始まり `end` で終わります。

```lua
local x = 1
do
  local x = 2      -- 外側の x とは別の変数
  print(x)         -- 2
end
print(x)           -- 1
```

## 13.4 制御構文

C++ との対応を表にまとめます。

| C++ | Lua |
|---|---|
| `if (a) { ... } else if (b) { ... } else { ... }` | `if a then ... elseif b then ... else ... end` |
| `while (a) { ... }` | `while a do ... end` |
| `do { ... } while (!a);` | `repeat ... until a` |
| `for (int i = 1; i <= 3; ++i) { ... }` | `for i = 1, 3 do ... end` |
| `for (int i = 10; i >= 1; i -= 3) { ... }` | `for i = 10, 1, -3 do ... end` |
| `for (auto& x : v) { ... }` | `for i, x in ipairs(v) do ... end` |
| `break;` | `break` |
| `continue;` | 無い |

数値の `for` は、**終わりの値を含みます**。`for i = 1, 3 do` は 1、2、3 の 3 回まわります。C++ の `i < n` の感覚で書くと、1 回多くなるので注意してください。また、ループ変数 `i` は自動で `local` になり、ループの外からは見えません。

`else if` ではなく `elseif` と続けて書くのも、C++ と違う点です。Lua には `continue` がありません。ループの残りを飛ばしたいときは、`if` で処理を囲みます。

## 13.5 テーブル

Lua のデータ構造は**テーブル**だけです。配列も、連想配列も、構造体も、クラスのオブジェクトも、すべてテーブルで表します。

### 配列として使う

```lua
local words = { "hello", "world" }
print(words[1])                      -- hello
print(#words)                        -- 2
print(words[0])                      -- nil

table.insert(words, "lua")           -- 末尾に追加（push_back）
print(table.concat(words, ", "))     -- hello, world, lua

table.remove(words, 1)               -- 1 番目を取り除く
print(words[1])                      -- world
```

**添字は 1 から始まります**。`words[1]` が最初の要素で、`words[0]` は `nil` です。範囲外を読んでもエラーにはならず、`nil` が返ります。`#words` は要素の数で、最後の要素は `words[#words]` です。

全要素を順にたどるには `ipairs` を使います。

```lua
for i, w in ipairs(words) do
  print(i, w)
end
```

`ipairs` は、添字 `i` と値 `w` の組を、1 から順に返します。添字が要らないときは、`for _, w in ipairs(words) do` と書きます。`_` は「使わない」ことを示す、慣例の変数名です。

途中に `nil` が入った配列（`{ 1, nil, 3 }` のような、穴のあいた配列）では、`#` が返す値は決まっていません。`ipairs` も穴のところで止まります。配列から要素を消すときは、`t[i] = nil` ではなく `table.remove(t, i)` を使ってください。

### 連想配列として使う

```lua
local ext = { cpp = "C++", h = "C/C++ header", ["CMakeLists.txt"] = "CMake" }
print(ext.cpp)                       -- C++
print(ext["CMakeLists.txt"])         -- CMake
ext.lua = "Lua"                      -- 追加
ext.h = nil                          -- 削除

for key, value in pairs(ext) do
  print(key, value)
end
```

`{ cpp = "C++" }` は `{ ["cpp"] = "C++" }` の省略形です。キーが識別子として使える文字列なら、`ext.cpp` のように `.` で読み書きできます。`.` を含むキーのように識別子にならないものは、`[` と `]` で囲みます。存在しないキーを読むと `nil` が返り、値に `nil` を入れるとそのキーは削除されます。

全要素をたどるには `pairs` を使います。`pairs` が返す順番は**決まっていません**。C++ の `std::unordered_map` と同じです。順番が必要なら、キーを配列に集めて `table.sort` で並べ替えます（13.7 節）。

### テーブルは参照で扱われる

```lua
local a = { 1, 2, 3 }
local b = a
b[1] = 100
print(a[1])        -- 100
```

`local b = a` は、テーブルをコピーしません。`a` と `b` は同じテーブルを指します。C++ の `std::vector` の代入（コピー）とは違い、ポインターや `std::shared_ptr` の代入に近い動きです。関数にテーブルを渡したときも同じで、関数の中で変更すると呼び出し元のテーブルも変わります。コピーが必要なときは、Neovim が用意している `vim.deepcopy(a)` を使います。

## 13.6 関数とクロージャー

### 関数は値

Lua の関数は、数値や文字列と同じ「値」です。変数に入れたり、引数として渡したり、テーブルに入れたりできます。

```lua
local function add(a, b)
  return a + b
end

local twice = function(f, x)
  return f(f(x, 1), 1)
end

print(twice(add, 10))    -- 12
```

`local function add(a, b)` は、`local add = function(a, b)` とほぼ同じ意味です（自分自身を呼ぶ再帰関数を書けるかどうかだけが違います）。引数の型は書きません。足りない引数は `nil` になり、多すぎる引数は捨てられます。C++ のようなオーバーロードはありません。

### 複数の値を返す

```lua
local function min_max(t)
  local lo, hi = t[1], t[1]
  for _, x in ipairs(t) do
    if x < lo then lo = x end
    if x > hi then hi = x end
  end
  return lo, hi
end

local lo, hi = min_max({ 3, 1, 4, 1, 5 })
print(lo, hi)            -- 1       5
```

`return lo, hi` のように、関数は複数の値を返せます。C++ で `std::pair` や構造化束縛を使うところを、Lua ではそのまま書けます。

### クロージャー

関数の中で作った関数は、外側の `local` 変数を使い続けられます。

```lua
local function make_counter()
  local n = 0
  return function()
    n = n + 1
    return n
  end
end

local c1 = make_counter()
local c2 = make_counter()
print(c1())              -- 1
print(c1())              -- 2
print(c2())              -- 1
```

`make_counter()` が返した関数は、`make_counter()` が終わったあとも、自分専用の `n` を持ち続けます。C++ で言えば、`n` を `std::shared_ptr` に入れて、ラムダ式で値キャプチャしたものに近い動きです。`c1` と `c2` は、それぞれ別の `n` を持っています。

この仕組みは、Neovim の設定でたくさん使います。キーマップ（第14章）や autocmd（第15章）では、「このキーが押されたら」「ファイルを保存する前に」実行する処理を、関数として渡します。

## 13.7 メタテーブルとクラス風の書き方

Lua にはクラスがありません。その代わりに、**メタテーブル**という仕組みで、テーブルの振る舞いを変えられます。これを使うと、C++ のクラスのような書き方ができます。

textkit の `word_counter` を Lua で書いてみましょう。練習用のフォルダーに `counter.lua` を作り、次の内容を保存します。

```lua
-- 単語の出現回数を数える（textkit の word_counter を Lua で書いたもの）
local WordCounter = {}
WordCounter.__index = WordCounter

-- 新しい WordCounter を作る
function WordCounter.new()
  local self = setmetatable({}, WordCounter)
  self.counts = {}
  self.total_words = 0
  return self
end

-- text に含まれる単語を数えて加える
function WordCounter:add(text)
  for word in text:gmatch("%S+") do
    self.counts[word] = (self.counts[word] or 0) + 1
    self.total_words = self.total_words + 1
  end
end

-- word の出現回数を返す。一度も現れていなければ 0
function WordCounter:count(word)
  return self.counts[word] or 0
end

-- これまでに数えた単語の総数を返す
function WordCounter:total()
  return self.total_words
end

-- 出現回数の多い順に、最大 n 個の { word = 単語, count = 回数 } を返す
function WordCounter:most_common(n)
  if type(n) ~= "number" or n < 1 then
    error("n must be at least 1")
  end
  local list = {}
  for word, c in pairs(self.counts) do
    table.insert(list, { word = word, count = c })
  end
  table.sort(list, function(a, b)
    if a.count ~= b.count then
      return a.count > b.count
    end
    return a.word < b.word
  end)
  local result = {}
  for i = 1, math.min(n, #list) do
    result[i] = list[i]
  end
  return result
end

-- print() で表示するときの文字列
function WordCounter:__tostring()
  return string.format("WordCounter(%d words)", self.total_words)
end

return WordCounter
```

`textkit` と比べると、句読点を取り除く処理はありませんが、クラスの形はよく似ています。C++ と対応させながら見ていきます。

- **`local WordCounter = {}`**：クラスにあたるテーブルです。メソッドはこのテーブルに入れます。
- **`WordCounter.__index = WordCounter`**：ここがメタテーブルの要です。あるテーブル `t` のメタテーブルが `WordCounter` のとき、`t` に無いキーを読むと、Lua は `WordCounter.__index`、つまり `WordCounter` からそのキーを探します。オブジェクトに無いメソッドをクラスから探す、という C++ の仕組みに近い動きです。
- **`setmetatable({}, WordCounter)`**：新しいテーブルを作り、そのメタテーブルを `WordCounter` にします。これがコンストラクターにあたります。`WordCounter.new()` は、C++ の `word_counter{}` にあたります。
- **`function WordCounter:add(text)`**：`:` を使って定義すると、最初の引数として `self` が自動で加わります。`function WordCounter.add(self, text)` と同じ意味です。`self` は C++ の `this` にあたりますが、`self.counts` のように必ず明示して使います。
- **`text:gmatch("%S+")`**：`%S+` は「空白以外の文字の 1 回以上の繰り返し」を表す Lua のパターンです。`gmatch` は、パターンに合う部分を順に返します。
- **`self.counts[word] or 0`**：まだ数えていない単語は `nil` なので、`or 0` で 0 として扱います。C++ の `std::map` の `operator[]` が 0 を作るのと同じ結果になります。
- **`table.sort(list, function(a, b) ... end)`**：比較関数を渡して並べ替えます。`std::sort` の比較関数と同じく、「`a` が `b` より前なら `true`」を返します。`table.sort` は安定ソートではないので、回数が同じときの順番を単語で決めています。C++ 版は `std::map`（単語順）を `std::ranges::stable_sort` で並べているので、同じ結果になります。
- **`function WordCounter:__tostring()`**：`__tostring` は、`print()` などで文字列に変換されるときに呼ばれる特別なキーです。C++ で `operator<<` を定義するのに近いものです。`__index` や `__tostring` のように `__` で始まるキーを**メタメソッド**と呼びます。ほかにも、`+` の動きを決める `__add`、`==` の `__eq` などがあります。
- **`return WordCounter`**：ファイルの最後でテーブルを返します。これがモジュールの公開部分になります（13.8 節）。

メソッドを呼ぶときも `:` を使います。`counter:add("hello")` は `counter.add(counter, "hello")` と同じ意味です。`.` と `:` を間違えると、`self` がずれて思わぬエラーになります。Lua を書き始めたころに最も多い間違いの一つです。

> **Lua のパターンは正規表現ではない**
> `gmatch` や `match`、`gsub` で使うパターンは、正規表現に似ていますが別物です。`%S`（空白以外）、`%d`（数字）、`%a`（英字）、`%w`（英数字）、`.`（任意の 1 文字）、`*`、`+`、`-`（最短一致の 0 回以上）、`?` が使えます。エスケープには `\` ではなく `%` を使います。`|` による選択や `{n,m}` の回数指定はありません。

## 13.8 require とモジュール

`counter.lua` を使うプログラムを書きます。同じフォルダーに `main.lua` を作ります。

```lua
local WordCounter = require("counter")

local counter = WordCounter.new()
counter:add("hello world hello")
counter:add("lua and c++ and lua")

print(counter)
print("total:", counter:total())
print("hello:", counter:count("hello"))

for i, entry in ipairs(counter:most_common(3)) do
  print(i, entry.word, entry.count)
end

local ok, err = pcall(counter.most_common, counter, 0)
print(ok)
print(err)
```

PowerShell で実行します。

```powershell
nvim -l main.lua
```

```
WordCounter(8 words)
total:  8
hello:  2
1       and     2
2       hello   2
3       lua     2
false
.\counter.lua:34: n must be at least 1
```

`require("counter")` は、`counter.lua` を実行して、その戻り値（`WordCounter` のテーブル）を返します。C++ の `#include` に似ていますが、次の点が違います。

- **一度しか実行されません**。2 回目以降の `require("counter")` は、1 回目の戻り値を覚えておいて、それを返します。C++ のインクルードガードと同じ効果が、自動で得られます。
- **戻り値を変数で受け取ります**。`#include` のように名前がそのまま使えるようになるのではなく、`local WordCounter = require("counter")` のように、自分で名前を付けて使います。名前空間を自分で選べる、と考えるとよいでしょう。

この例では、`nvim -l` を実行したフォルダーから `counter.lua` が見つかっています。Neovim の設定やプラグインでは、`require` は runtimepath（第12章）の各フォルダーの `lua\` サブフォルダーから探します。`require("textkit.counter")` と書くと、`lua\textkit\counter.lua` が探されます。`.` がフォルダーの区切りになります。`init.lua` をこの仕組みで分割する方法は、第17章で扱います。

> **require の結果は覚えておかれる**
> `require` が結果を覚えておく仕組みは、Neovim を起動したまま `counter.lua` を書き換えたときに問題になります。もう一度 `require` しても、書き換える前の結果が返るからです。第12章で「迷ったら `:restart`」と書いたのは、こうした理由もあります。プラグインを開発しながら読み込み直す方法は、第26章で扱います。

## 13.9 pcall：エラーを捕まえる

`main.lua` の最後の 3 行は、エラーを捕まえる例です。

```lua
local ok, err = pcall(counter.most_common, counter, 0)
print(ok)
print(err)
```

`counter.lua` の `most_common` は、`n` が 1 より小さいと `error()` を呼びます。`error()` は C++ の `throw` にあたり、処理を中断して呼び出し元へエラーを伝えます。何もしなければ、プログラム全体がエラーで止まります。

`pcall`（protected call）は、関数を呼び出して、エラーが起きたら捕まえます。C++ の `try` と `catch` を 1 つの関数にしたようなものです。

| C++ | Lua |
|---|---|
| `throw std::invalid_argument("...");` | `error("...")` |
| `try { r = f(a, b); } catch (const std::exception& e) { ... }` | `local ok, r = pcall(f, a, b)` |

`pcall(f, a, b)` は、`f(a, b)` を呼び出します。エラーが起きなければ `true` と `f` の戻り値を、エラーが起きたら `false` とエラーメッセージを返します。メソッドを呼ぶときは、`self` にあたる `counter` を自分で渡す必要があります。`pcall(counter:most_common(0))` と書くと、`pcall` に渡す前に `most_common` が呼ばれてしまうので、エラーを捕まえられません。

エラーメッセージの先頭には、`error()` を呼んだファイル名と行番号（ここでは `counter.lua` の 34 行目）が付きます。ファイル名の部分の表示は、実行のしかたによって変わることがあります。

Neovim の設定では、「プラグインが入っていなければ、その設定を飛ばす」という場面で `pcall` をよく使います。

```lua
local ok, telescope = pcall(require, "telescope")
if ok then
  -- telescope の設定を書く
end
```

`require` は、モジュールが見つからないとエラーにします。`pcall` で包めば、見つからないときも設定ファイル全体が止まらずに済みます。

## 13.10 Neovim が用意している便利な関数

Lua 5.1 の標準ライブラリは最小限です。C++ の標準ライブラリにあるような、文字列の分割や前後の空白の除去は入っていません。その代わりに、Neovim が `vim.` で始まる便利な関数を用意しています。いくつか試してみましょう。Neovim のコマンドラインで `:=` を使います。

```vim
:= vim.split("a,b,,c", ",")
:= vim.trim("  text  ")
:= vim.startswith("textkit", "text")
:= vim.tbl_keys({ cpp = 1, h = 2 })
```

それぞれ、`{ "a", "b", "", "c" }`、`"text"`、`true`、`{ "cpp", "h" }`（順番は決まっていない）のように表示されます。`vim.split` は、textkit の `split` と同じく空の要素も残します。`vim.trim` は textkit の `trim` にあたります。どんな関数があるかは `:help lua-stdlib` で一覧できます。`vim.api` と `vim.fn` は第16章で扱います。

## まとめ

- Neovim の Lua は Lua 5.1（LuaJIT）です。`:lua` や `:=` で 1 行ずつ、`nvim -l` でファイルを試せます。
- 偽になるのは `nil` と `false` だけです。`0` や `""` は真です。数値はすべて `double` で、`/` は切り捨てません。
- 変数には必ず `local` を付けます。付け忘れるとグローバル変数になります。
- テーブルは配列にも連想配列にもなります。配列の添字は 1 から始まり、`#` で長さを得ます。`ipairs` は順番どおり、`pairs` は順不同にたどります。テーブルの代入はコピーではなく参照です。
- 関数は値です。複数の値を返せ、外側の `local` 変数をつかんだクロージャーを作れます。
- メタテーブルの `__index` を使うと、クラスのような書き方ができます。`:` で定義・呼び出しすると `self` が自動で渡されます。
- `require` はモジュールを一度だけ実行し、戻り値を返します。`pcall` はエラーを捕まえます。

## 練習問題：C++ を Lua に書き換える

次の C++ のコードと同じ動きをする Lua のコードを書いてください。`nvim -l` で実行して確かめましょう。

1. 合計を求める。
   ```cpp
   std::vector<int> v{3, 1, 4, 1, 5};
   int sum = 0;
   for (int x : v) { sum += x; }
   std::cout << sum << '\n';
   ```
2. 次の Lua のコードは、C++ の感覚で書いたために、意図と違う動きをします。何が表示されるかを考え、正しく直してください。
   ```lua
   local v = { "a", "b", "c" }
   for i = 0, #v do
     print(v[i])
   end
   ```
3. 次の C++ のコードを Lua に書き換えると、`count` が `0` のときに違う動きになりがちです。正しく書き換えてください。
   ```cpp
   int count = 0;
   if (count) { std::cout << "has items\n"; } else { std::cout << "empty\n"; }
   ```
4. `std::map<std::string, int>` のように、キーの順に表示する。
   ```cpp
   std::map<std::string, int> m{{"lua", 3}, {"cpp", 5}, {"vim", 1}};
   for (const auto& [k, v] : m) { std::cout << k << ' ' << v << '\n'; }
   ```
5. `counter.lua` の `WordCounter` に、textkit の `word_counter::remove` と同じ動きをする `remove(word)` メソッドを追加してください。単語を取り除き、取り除いた回数を返します。総数も減らします。単語が無ければ 0 を返します。

答えの例：

```lua
-- 1.
local v = { 3, 1, 4, 1, 5 }
local sum = 0
for _, x in ipairs(v) do
  sum = sum + x
end
print(sum)               -- 14

-- 2. 添字は 1 から始まるので、最初に nil が表示されてから a、b、c が表示される。
--    for i = 1, #v do と書く（または for _, s in ipairs(v) do）
for i = 1, #v do
  print(v[i])
end

-- 3. 0 は真なので、if count then では常に "has items" になる。比べる式を書く
local count = 0
if count > 0 then print("has items") else print("empty") end

-- 4. pairs の順番は決まっていないので、キーを集めて並べ替える
local m = { lua = 3, cpp = 5, vim = 1 }
local keys = {}
for k in pairs(m) do
  table.insert(keys, k)
end
table.sort(keys)
for _, k in ipairs(keys) do
  print(k, m[k])
end

-- 5. counter.lua の return WordCounter の前に追加する
function WordCounter:remove(word)
  local removed = self.counts[word]
  if removed == nil then
    return 0
  end
  self.total_words = self.total_words - removed
  self.counts[word] = nil
  return removed
end
```

## 参照した情報源

- `:help lua-intro`、`:help lua-compat`、`:help lua-luajit`（Neovim の Lua は 5.1、LuaJIT の拡張の扱い）
- `:help :lua`、`:help :lua=`、`:help -l`（Lua の実行方法）
- `:help luaref`（Lua 5.1 リファレンスマニュアル）、特に `:help lua-length`（`#` 演算子と穴のあいた配列）、`:help lua-upvalue`、`:help table.sort()`（安定ソートではないこと）、`:help lua-pattern`、`:help lua-metatable`、`:help pcall()`、`:help error()`、`:help require()`
- `:help lua-module-load`（Neovim の `require` が runtimepath の `lua/` から探す仕組みと、結果の保持）
- `:help lua-stdlib`、`:help vim.split()`、`:help vim.trim()`、`:help vim.startswith()`、`:help vim.tbl_keys()`、`:help vim.deepcopy()`、`:help vim.inspect()`（Neovim が用意する関数）
- textkit の `src/word_counter.cpp`（C++ 版の `most_common` と `remove`）
