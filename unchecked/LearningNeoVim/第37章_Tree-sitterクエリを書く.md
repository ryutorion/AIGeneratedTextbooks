# 第37章 Tree-sitterクエリを書く

> **この章のねらい**：Tree-sitter のクエリの書き方を身につけます。クエリをファイルに置き、利用者が置き換えられるようにします。cxxkit.nvim に、ヘッダーの関数の宣言から、ソースに定義の雛形を作る `:CxxDefine` を加えます。

C++ でメンバー関数を 1 つ足すと、ヘッダーに宣言を書いたあと、ソースに同じことをもう一度書きます。

```cpp
// word_counter.h
bool contains(std::string_view word) const;

// word_counter.cpp
bool word_counter::contains(std::string_view word) const
{
}
```

ソースのほうでは、名前の前に `word_counter::` を付け、引数の既定の値や `static`、`override` を消します。決まった手順なので、道具に任せられます。

この作業には、第36章の clangd ではなく、Tree-sitter（第19章）を使います。宣言を書いた直後のヘッダーは、clangd がまだ解析し終えていないことがあります。Tree-sitter なら、ファイルを開いた瞬間から、書きかけのコードでも構文木を作れます。宣言の文字の並びがわかれば足りる作業には、Tree-sitter が向いています。

第29章では、`(function_definition) @func` という 1 行のクエリで、関数の定義を探しました。この章では、もう少し込み入ったクエリを書きます。

## 37.1 宣言の構文木を見る

クエリを書く前に、探したいものが、構文木の中でどんな形をしているかを見ます。

1. textkit の `include\textkit\word_counter.h` を開き、`clear()` の宣言の下に、次の 2 行を足します。

   ```cpp
   // word が一度でも現れていれば true を返す。
   bool contains(std::string_view word) const;
   ```

2. `contains` の行にカーソルを置き、`:InspectTree` を実行します（`:help :InspectTree`）。カーソルの位置のノードが選ばれた状態で、構文木が表示されます。

   ```
   (field_declaration
     type: (primitive_type)
     declarator: (function_declarator
       declarator: (field_identifier)
       parameters: (parameter_list
         (parameter_declaration
           type: (qualified_identifier
             scope: (namespace_identifier)
             name: (type_identifier))
           declarator: (identifier)))
       (type_qualifier)))
   ```

   （形はおおよそです。パーサーの版によって、ノードの名前が少し違うことがあります。）

見るところは 3 つです。

- **ノードの種類**：`field_declaration`（クラスの中の宣言）、`function_declarator`（関数の名前と引数の部分）などです。`bool` のような型は `type` の側、名前と引数は `declarator` の側にあります。C++ の文法で、宣言が「型」と「宣言子」に分かれているのと同じです。
- **フィールド**：`type:` や `declarator:` は、親から見たときの子の役割の名前です。同じ `identifier` でも、`declarator:` なら宣言される名前です。
- **フィールドの無い子**：末尾の `(type_qualifier)` は `const` です。フィールドの名前は付いていませんが、`function_declarator` の子として、引数のリストの後ろに並んでいます。

`:InspectTree` のウィンドウは、`q` で閉じます。同じように、ほかの宣言も見ておきます。

| 宣言 | 構文木の形 |
|---|---|
| `void add(std::string_view text);` | `field_declaration` の `declarator:` が `function_declarator` |
| `const std::string& name() const;` | `declarator:` が `reference_declarator`、その子が `function_declarator`。`&` は宣言子の側にある |
| `word_counter();`（コンストラクター） | `field_declaration` ではなく `declaration`。型が無い |
| `std::string_view trim(std::string_view text);`（`string_utils.h` の関数） | クラスの外なので `declaration` |
| `void word_counter::add(std::string_view text) { ... }`（ソースの定義） | `function_definition`。`declarator:` の `function_declarator` の名前が `qualified_identifier` |

参照を返す関数で `&` が宣言子の側にあるのは、C++ の `int &x, y;` で `&` が `x` にだけ付くのと同じ理由です。この表の形が、そのままクエリになります。

> **`.h` のファイルタイプ**：Neovim は、`.h` のファイルが C か C++ かを、中身を見て決めます。先頭から 100 行のうちに、`class`、`namespace`、`template`、`using` で始まる行があれば `cpp`、無ければ `c` です（Neovim のソースの `runtime/lua/vim/filetype/detect.lua`）。textkit のヘッダーは `namespace` があるので `cpp` ですが、関数の宣言しか無いヘッダーは `c` になることがあります。`:CxxDefine` は、ファイルタイプによらず、C++ のパーサーで読みます。

## 37.2 クエリの書き方

クエリは、構文木の形を括弧で書いたものです（`:help treesitter-query`）。第29章の `(function_definition) @func` は、いちばん単純な形でした。ここでは、前の節の表を書けるだけの書き方を見ます。

### 入れ子とフィールド

括弧の中に、子のパターンを書けます。

```query
(field_declaration
  declarator: (function_declarator)) @declaration
```

「`declarator:` フィールドが `function_declarator` である `field_declaration`」に合います。フィールドを書かずに `(field_declaration (function_declarator))` と書くと、どのフィールドの子でも、フィールドの無い子でも合います。子のパターンをいくつか書いたときは、その順に並んでいれば、間に別の子があっても合います。どんな種類のノードにも合う `(_)` もあります。

### 選択肢

`[ ]` で囲むと、どれか 1 つに合えばよいパターンになります。

```query
(field_declaration
  declarator: [
    (function_declarator) @function
    (reference_declarator (function_declarator) @function)
  ]) @declaration
```

`void add(...)` のような宣言では 1 つ目、`const std::string& name()` のような宣言では 2 つ目に合います。どちらでも、関数の名前と引数の部分に `@function` という名前が付きます。

### キャプチャー

`@` で始まる名前がキャプチャーです。1 つのパターンに、いくつでも付けられます。上の例では、宣言全体が `@declaration`、その中の関数の部分が `@function` です。パターンが 1 か所に合うと、その 2 つが組になって返ってきます。この組を**マッチ**と呼びます。

### 述語

パターンの後ろに、`#` で始まる**述語**を書くと、ノードの文字列や祖先で、さらに絞り込めます（`:help treesitter-predicates`）。述語は、キャプチャーと一緒に、もう 1 段の括弧で囲みます。

```query
((field_declaration
  declarator: (function_declarator
    declarator: (field_identifier) @name)) @declaration
  (#eq? @name "add"))
```

`@name` の文字列が `add` のときだけ合います。よく使う述語は次のとおりです。

| 述語 | 意味 |
|---|---|
| `#eq? @a "文字列"` | `@a` の文字列が、その文字列と同じ |
| `#lua-match? @a "パターン"` | `@a` の文字列が、Lua のパターン（第13章）に合う |
| `#any-of? @a "x" "y"` | `@a` の文字列が、どれかと同じ |
| `#has-ancestor? @a 種類 ...` | `@a` の祖先に、その種類のノードがある |

どの述語にも、頭に `not-` を付けた、逆の意味の述語があります（`:help treesitter-predicate-not`）。

### 試しながら書く

クエリは、その場で試しながら書けます。

1. `word_counter.h` で `:EditQuery cpp` を実行します（`:help :EditQuery`）。クエリを書くためのウィンドウが開きます。
2. 述語の例のクエリを打ち込みます。`@name` の上にカーソルを置くと、ヘッダーの中の、そのキャプチャーに合った文字列（`add`）が目立ちます（`:help vim.treesitter.query.edit()`）。
3. `"add"` を `"clear"` に変えて、もう一度 `@name` の上にカーソルを置くと、目立つ場所が変わります。
4. 終わったら、`:q!` で閉じます。このウィンドウは、保存先の決まっていないバッファなので、捨ててかまいません。

## 37.3 クエリをファイルに置く

第29章では、クエリを Lua の文字列で書き、`vim.treesitter.query.parse()` に渡しました。パターンが 1 つなら、それで十分です。この章のクエリは、パターンが 4 つあり、説明のコメントも要ります。こういうクエリは、ファイルに書きます。

Neovim は、`runtimepath` の中の `queries\{言語}\{名前}.scm` というファイルを、クエリとして読み込めます。`vim.treesitter.query.get(言語, 名前)` で取り出します（`:help vim.treesitter.query.get()`）。ファイルが無ければ `nil` が返ります。Neovim の色分けも、同じしくみで、`queries\cpp\highlights.scm` を読み込んでいます。

cxxkit.nvim は、lazy.nvim によって `runtimepath` に入っています（第26章）。そこで、プラグインのフォルダーに `queries\cpp\cxxkit_define.scm` を作ります。名前を `cxxkit_` で始めるのは、ほかのプラグインのクエリと名前がぶつからないようにするためです。

```query
; cxxkit.nvim の :CxxDefine（第37章）が使うクエリ

; ヘッダーの関数の宣言（クラスの中のメンバー関数）
;   void add(std::string_view text);
;   const std::string& name() const;
((field_declaration
  declarator: [
    (function_declarator) @function
    (reference_declarator (function_declarator) @function)
    (pointer_declarator declarator: (function_declarator) @function)
  ]) @declaration
  ; 関数の本体の中にある宣言は除く
  (#not-has-ancestor? @declaration compound_statement))

; ヘッダーの関数の宣言（クラスの外の関数と、コンストラクター、デストラクター）
;   std::string_view trim(std::string_view text);
;   word_counter();
((declaration
  declarator: [
    (function_declarator) @function
    (reference_declarator (function_declarator) @function)
    (pointer_declarator declarator: (function_declarator) @function)
  ]) @declaration
  (#not-has-ancestor? @declaration compound_statement))

; ソースの名前空間
;   namespace textkit { ... }
(namespace_definition
  body: (declaration_list) @body) @namespace

; ソースの関数の定義（@definition は、名前と引数の部分）
;   void word_counter::add(std::string_view text) { ... }
(function_definition
  declarator: [
    (function_declarator) @definition
    (reference_declarator (function_declarator) @definition)
    (pointer_declarator declarator: (function_declarator) @definition)
  ])
```

`;` で始まる行はコメントです。4 つのパターンの役目は、次のとおりです。

1. **クラスの中の宣言**（`field_declaration`）。宣言全体が `@declaration`、関数の名前と引数の部分が `@function`。ポインターを返す関数（`pointer_declarator`）も含めます。`#not-has-ancestor?` で、関数の本体（`compound_statement`）の中の宣言を除きます。
2. **クラスの外の宣言と、コンストラクター、デストラクター**（`declaration`）。キャプチャーは 1 と同じです。
3. **ソースの名前空間**。名前空間全体が `@namespace`、`{ }` の中身が `@body`。雛形を入れる場所を決めるのに使います。
4. **ソースの関数の定義**。名前と引数の部分が `@definition`。定義がもうあるかを確かめるのに使います。

1 つのファイルに、ヘッダーで使うパターンと、ソースで使うパターンが同居しています。ヘッダーにも定義が、ソースにも宣言があることがあるので、使う側で、欲しいキャプチャーを持つマッチだけを選びます。

### 利用者が置き換えられる

`vim.treesitter.query.get()` は、`runtimepath` の中で、最初に見つかったファイルを使います（`:help treesitter-query`）。自分の設定のフォルダーは、プラグインより前にあるので、利用者が自分の設定に `queries\cpp\cxxkit_define.scm` を置けば、cxxkit.nvim のクエリの代わりに使われます。

置き換えるのではなく、パターンを足したいときは、ファイルの先頭に次の行を書きます（`:help treesitter-query-modeline-extends`）。

```query
;; extends
```

すると、cxxkit.nvim のクエリに、そのファイルのパターンが加わります。たとえば、プロジェクトで使っているマクロの付いた宣言を、`:CxxDefine` の対象に加えられます。どのファイルが読み込まれたかは、`vim.treesitter.query.get_files("cpp", "cxxkit_define")` で確かめられます（`:help vim.treesitter.query.get_files()`）。

これは、クエリを Lua の文字列で書くと得られない利点です。`DESIGN.md` の決まりにも加えます。

### 書き間違いを見つける

クエリのファイルを開くと、ファイルタイプは `query` になります。ノードの名前の書き間違いは、次のコマンドで診断として出ます（`:help vim.treesitter.query.lint()`）。

```vim
:lua vim.treesitter.query.lint(0)
```

フォルダーの名前（`queries\cpp\`）から、C++ のパーサーで確かめます。たとえば `function_declarator` を `function_declaration` と書き間違えると、その行に「無効なノードの種類」という意味の診断が出ます。開いたときや保存したときに自動で確かめたいときは、`vim.g.query_lint_on` を設定します（`:help ft-query-plugin`）。Neovim 0.12 から、既定では自動で確かめなくなりました。

## 37.4 マッチごとに取り出す

第29章では、`iter_captures()` を使いました。これは、キャプチャーを 1 つずつ、ファイルの中の順に返します。パターンにキャプチャーが 1 つしかなければ、それで足ります。

この章のパターンには、`@declaration` と `@function` の 2 つがあり、組で使いたいところです。`iter_captures()` で 1 つずつ受け取ると、どの `@function` がどの `@declaration` のものかを、自分で突き合わせることになります。

`iter_matches()` は、マッチを 1 つずつ返します（`:help Query:iter_matches()`）。

```lua
for pattern, match, metadata in query:iter_matches(root, buf) do
  for id, nodes in pairs(match) do
    local name = query.captures[id] -- "declaration" や "function"
    local node = nodes[1]
  end
end
```

- **`pattern`**：合ったパターンの番号（ファイルの中で何番目のパターンか。1 から数える）。
- **`match`**：キャプチャーの番号から、ノードの**リスト**への表。キャプチャーの番号は `query.captures` で名前に直せます。リストになっているのは、1 つのキャプチャーが複数のノードに合うことがあるからです（`(identifier)+ @names` のような書き方）。この章のクエリでは、どのキャプチャーも 1 つのノードにしか合わないので、`[1]` で取り出します。
- **`metadata`**：述語の仲間の「ディレクティブ」が付けた情報です（`:help treesitter-directives`）。この章では使いません。

`define.lua` では、マッチを「キャプチャーの名前からノードへの表」に直す小さな関数 `captures_of()` を作り、`nodes.declaration` や `nodes.body` のように使います。`function` は Lua の予約語なので、`nodes["function"]` と書きます。

## 37.5 lua\cxxkit\define.lua

見本は `samples\cxxkit.nvim\ch37` です。新しく `lua\cxxkit\define.lua` を作ります。

```lua
-- ヘッダーの関数の宣言から、ソースに定義の雛形を作る
local M = {}

-- ヘッダーのファイルタイプが c でも、C++ のパーサーで読む
local LANG = "cpp"

-- queries/cpp/cxxkit_define.scm を読み込んで覚えておく。読み込めなければ false
local query
local function get_query()
  if query == nil then
    local ok, q = pcall(vim.treesitter.query.get, LANG, "cxxkit_define")
    query = ok and q or false
  end
  return query or nil
end

-- ノードの文字列。改行や続いた空白は、空白 1 つにまとめる
-- source はバッファ番号か文字列（第38章のテストでは文字列を使う）
local function text(node, source)
  return (vim.treesitter.get_node_text(node, source):gsub("%s+", " "))
end

-- from から to までの文字列。from と to は { 行, 桁, バイト }（node:start() の戻り値）
local function slice(source, from, to)
  local result
  if type(source) == "string" then
    result = source:sub(from[3] + 1, to[3])
  else
    result = table.concat(vim.api.nvim_buf_get_text(source, from[1], from[2], to[1], to[2], {}), "\n")
  end
  return vim.trim((result:gsub("%s+", " ")))
end

-- 1 つのマッチの、キャプチャーの名前からノードへの表を作る
local function captures_of(match)
  local nodes = {}
  for id, list in pairs(match) do
    nodes[get_query().captures[id]] = list[1]
  end
  return nodes
end

-- 戻り値の型に含めない、宣言の前に付く語の種類
local SKIP_SPECIFIERS = {
  storage_class_specifier = true, -- static、inline など
  explicit_function_specifier = true, -- explicit
  attribute_specifier = true,
  attribute_declaration = true, -- [[nodiscard]] など
  ms_declspec_modifier = true,
  comment = true,
}

-- 引数のリストのあとに付く語のうち、定義にも書くもの
local KEEP_POSTFIX = {
  type_qualifier = true, -- const
  ref_qualifier = true, -- & と &&
  noexcept = true,
  throw_specifier = true,
  trailing_return_type = true, -- -> int
  requires_clause = true,
}

---------------------------------------------------------------------------
-- 宣言を読む関数。画面には触らないので、第38章でテストを書ける
---------------------------------------------------------------------------

-- 関数の宣言を読み、定義に要るものを返す。作れないときは nil と理由を返す
-- declaration は宣言全体、func はその中の function_declarator のノード
function M.signature(declaration, func, source)
  -- = 0 の付いた純粋仮想関数には、ふつう定義を書かない
  if declaration:field("default_value")[1] then
    return nil, "純粋仮想関数には、定義の雛形を作りません"
  end

  -- 名前空間とクラスの名前を、外側から順に集める
  local namespaces, classes = {}, {}
  local parent = declaration:parent()
  while parent do
    local kind = parent:type()
    if kind == "template_declaration" then
      return nil, "テンプレートには対応していません"
    elseif kind == "friend_declaration" then
      return nil, "friend の宣言には対応していません"
    elseif kind == "class_specifier" or kind == "struct_specifier" or kind == "union_specifier" then
      local name = parent:field("name")[1]
      if not name then
        return nil, "名前の無いクラスの中の宣言です"
      end
      table.insert(classes, 1, text(name, source))
    elseif kind == "namespace_definition" then
      local name = parent:field("name")[1]
      if not name then
        return nil, "名前の無い名前空間の中の宣言です"
      end
      table.insert(namespaces, 1, text(name, source))
    end
    parent = parent:parent()
  end

  -- 戻り値の型：宣言子より前の、名前のある子のうち、static などを除いたもの
  local outer = declaration:field("declarator")[1]
  local ret = {}
  for child in declaration:iter_children() do
    if child:equal(outer) then
      break
    end
    if child:named() and not SKIP_SPECIFIERS[child:type()] then
      table.insert(ret, text(child, source))
    end
  end
  local ret_text = table.concat(ret, " ")
  -- 参照やポインターを返す関数では、& や * が宣言子の側にある
  if not outer:equal(func) then
    ret_text = ret_text .. slice(source, { outer:start() }, { func:start() })
  end

  -- 引数：既定の値（= 以降）を取り除く
  local params = {}
  local postfix = {}
  local after_params = false
  for child in func:iter_children() do
    local kind = child:type()
    if kind == "parameter_list" then
      after_params = true
      for param in child:iter_children() do
        local pkind = param:type()
        if pkind == "optional_parameter_declaration" then
          local value = param:field("default_value")[1]
          local before = slice(source, { param:start() }, { value:start() })
          table.insert(params, vim.trim((before:gsub("=$", ""))))
        elseif pkind ~= "(" and pkind ~= ")" and pkind ~= "," and pkind ~= "comment" then
          table.insert(params, text(param, source))
        end
      end
    elseif after_params and KEEP_POSTFIX[kind] then
      -- override、final、属性は、定義には書かない
      table.insert(postfix, text(child, source))
    end
  end

  return {
    namespaces = namespaces,
    classes = classes,
    ret = ret_text,
    name = text(func:field("declarator")[1], source),
    params = table.concat(params, ", "),
    postfix = table.concat(postfix, " "),
  }
end

-- 定義の 1 行目を作る。with_namespaces が true なら、名前空間の名前も付ける
function M.head(sig, with_namespaces)
  local scope = {}
  if with_namespaces then
    vim.list_extend(scope, sig.namespaces)
  end
  vim.list_extend(scope, sig.classes)
  table.insert(scope, sig.name)
  local head = table.concat(scope, "::") .. "(" .. sig.params .. ")"
  if sig.postfix ~= "" then
    head = head .. " " .. sig.postfix
  end
  if sig.ret ~= "" then
    head = sig.ret .. " " .. head
  end
  return head
end

-- 定義がすでにあるかを比べるための文字列（空白を除いた、戻り値の型より後ろ）
local function key(sig, with_namespaces)
  local head = M.head(vim.tbl_extend("force", sig, { ret = "" }), with_namespaces)
  return (head:gsub("%s", ""))
end

-- ノードが属している名前空間の名前を、外側から "::" でつないで返す
local function namespace_path(node, source)
  local names = {}
  while node do
    if node:type() == "namespace_definition" then
      local name = node:field("name")[1]
      -- 名前の無い名前空間は、宣言の側で断っているので、どの名前とも合わない印にする
      table.insert(names, 1, name and text(name, source) or "")
    end
    node = node:parent()
  end
  return table.concat(names, "::")
end

---------------------------------------------------------------------------
-- バッファを読み書きする
---------------------------------------------------------------------------

-- バッファ buf の構文木の根を返す。C++ のパーサーが無ければ nil
local function root_of(buf)
  local parser = vim.treesitter.get_parser(buf, LANG)
  if not parser then
    return nil
  end
  return parser:parse()[1]:root()
end

-- カーソルの位置にある関数の宣言を探す。見つかれば宣言と関数の宣言子のノードを返す
local function declaration_at_cursor(buf, root)
  local row, col = unpack(vim.api.nvim_win_get_cursor(0))
  row = row - 1
  local best
  for _, match in get_query():iter_matches(root, buf) do
    local nodes = captures_of(match)
    if nodes.declaration and vim.treesitter.is_in_node_range(nodes.declaration, row, col) then
      -- 入れ子になっていれば、いちばん内側（短いもの）を選ぶ
      if not best or nodes.declaration:byte_length() < best.declaration:byte_length() then
        best = nodes
      end
    end
  end
  if best then
    return best.declaration, best["function"]
  end
  return nil
end

-- ソースのバッファ buf に、sig の定義の雛形を入れ、カーソルを移す
local function insert_definition(buf, sig)
  local log = require("cxxkit.log")
  local root = root_of(buf)
  if not root then
    return
  end

  -- 名前空間と、すでにある定義を集める
  local wanted = table.concat(sig.namespaces, "::")
  local target -- 雛形を入れる名前空間の { body } のノード
  local keys = { [key(sig, true)] = true, [key(sig, false)] = true }
  for _, match in get_query():iter_matches(root, buf) do
    local nodes = captures_of(match)
    if nodes.definition and keys[(text(nodes.definition, buf):gsub("%s", ""))] then
      vim.api.nvim_win_set_cursor(0, { nodes.definition:start() + 1, 0 })
      log.warn("定義はもうあります")
      return
    end
    if nodes.body and wanted ~= "" and namespace_path(nodes.namespace, buf) == wanted then
      target = nodes.body -- 同じ名前空間がいくつかあれば、最後のものを使う
    end
  end

  -- 入れる行：名前空間の閉じる } の行の前。その } が行頭に無ければ、ファイルの最後
  local row, lines
  if target then
    local end_row, end_col = target:end_()
    local closing = vim.api.nvim_buf_get_lines(buf, end_row, end_row + 1, false)[1]
    if closing:sub(1, end_col - 1):match("^%s*$") then
      row = end_row
      lines = { M.head(sig, false), "{", "}" }
    else
      target = nil -- namespace a { void f(); } のように 1 行で閉じていれば、使わない
    end
  end
  if not row then
    row = vim.api.nvim_buf_line_count(buf)
    lines = { M.head(sig, true), "{", "}" }
  end

  -- 前の行が空行でなければ、空行をはさむ。名前空間の中なら、閉じる } の前にも空行を残す
  local above = row > 0 and vim.api.nvim_buf_get_lines(buf, row - 1, row, false)[1] or ""
  local first = row
  if above:match("^%s*$") then
    if target then
      table.insert(lines, "")
    end
  else
    table.insert(lines, 1, "")
    first = row + 1
  end

  vim.api.nvim_buf_set_lines(buf, row, row, false, lines)
  -- { の行にカーソルを置く
  vim.api.nvim_win_set_cursor(0, { first + 2, 0 })
  log.info("定義の雛形を作りました。o で本体を書けます")
end

-- カーソルの位置の関数の宣言から、対になるソースに定義の雛形を作る
function M.define()
  local log = require("cxxkit.log")
  local buf = vim.api.nvim_get_current_buf()
  local path = vim.api.nvim_buf_get_name(buf)
  if path == "" then
    log.warn("このバッファにはファイル名がありません")
    return
  end
  local root = root_of(buf)
  if not root or not get_query() then
    log.warn("C++ の Tree-sitter パーサーか、クエリ cxxkit_define がありません（:checkhealth cxxkit）")
    return
  end

  local declaration, func = declaration_at_cursor(buf, root)
  if not declaration then
    log.warn("カーソルの位置に、関数の宣言がありません")
    return
  end
  local sig, reason = M.signature(declaration, func, buf)
  if not sig then
    log.warn(reason)
    return
  end

  local switch = require("cxxkit.switch")
  local function go(source_path)
    switch.open(source_path)
    insert_definition(vim.api.nvim_get_current_buf(), sig)
  end

  -- 対になるソースを探す（ヘッダーで実行したときは、ソースが見つかる）
  local found = vim.tbl_filter(function(p)
    return not require("cxxkit.header").is_header(p)
  end, switch.find_counterparts(path))
  if #found == 0 then
    log.warn("対になるソースが見つかりません。:CxxSwitch で作ってから、もう一度実行してください")
  elseif #found == 1 then
    go(found[1])
  else
    vim.ui.select(found, { prompt = "定義を作るソースを選んでください", kind = "cxxkit.define" }, function(choice)
      if choice then
        go(choice)
      end
    end)
  end
end

return M
```

上半分の `M.signature()` と `M.head()` は、ノードを読んで文字列を作るだけで、画面にもバッファにも触りません。下半分が、バッファを読み書きする部分です。分けておくと、第38章で、上半分を文字列のソースで試すテストが書けます。そのために、`text()` と `slice()` は、`source` にバッファ番号と文字列のどちらを受け取っても動くようにしてあります。

### 宣言を読む

`M.signature()` は、宣言のノードから、定義に要るものを取り出します。使っているノードの関数は、次のとおりです。

| 関数 | 返すもの |
|---|---|
| `node:field(名前)` | そのフィールドの子のリスト（`:help TSNode:field()`）。無ければ空のリスト |
| `node:iter_children()` | 子を順に返すイテレーター（`:help TSNode:iter_children()`）。`(` や `,` のような記号の子も返す |
| `node:named()` | 名前のあるノードなら `true`（`:help TSNode:named()`）。`(` や `virtual` のような記号は `false` |
| `node:equal(other)` | 同じ木の同じノードなら `true`（`:help TSNode:equal()`）。ノードどうしは、これで比べる |
| `node:start()` | 始まりの行、桁、バイト位置（`:help TSNode:start()`） |
| `node:parent()` | 親のノード。根なら `nil` |

手順は 4 つです。

1. **祖先をたどる**：`parent()` を根までたどり、クラス（`class_specifier` など）と名前空間（`namespace_definition`）の名前を、外側から順に集めます。テンプレートの中や `friend` の宣言なら、理由を返して止めます。
2. **戻り値の型**：宣言の子のうち、`declarator:` より前にある、名前のあるノードをつなぎます。`static` や `explicit`、`[[nodiscard]]` のような属性は、種類を見て除きます。`virtual` は名前の無いノードなので、`named()` で自然に除かれます。参照やポインターを返す関数では、`&` や `*` が宣言子の側にあるので、宣言子の始まりから関数の部分の始まりまでの文字列（`&` など）を後ろに付けます。
3. **引数**：`parameter_list` の子を順に見ます。既定の値のある引数は `optional_parameter_declaration` になり、`default_value:` フィールドに値があります。その手前までの文字列を取り、最後の `=` を消します。
4. **引数の後ろ**：`const`、`&`、`noexcept`、`-> int` のような、定義にも書くものだけを残します。`override` と `final`（`virtual_specifier`）は除きます。

`slice()` は、2 つの位置の間の文字列を取り出します。`node:start()` は、行と桁のほかに、ファイルの先頭からのバイト位置も返すので、文字列のソースでは `source:sub()` で、バッファでは `nvim_buf_get_text()` で取り出せます。

純粋仮想関数（`= 0`）には、ふつう定義を書かないので、`default_value:` フィールドを見て止めます。パーサーの版によっては、`= 0` の付いた宣言が別の種類のノードになり、クエリに合わないこともあります。そのときは「カーソルの位置に、関数の宣言がありません」と出ます。

### 定義の 1 行目を作る

`M.head()` は、取り出したものを並べます。`with_namespaces` が `true` なら、名前空間の名前も付けます。例を挙げます。

| ヘッダーの宣言 | 雛形の 1 行目（名前空間の中に入れるとき） |
|---|---|
| `bool contains(std::string_view word) const;` | `bool word_counter::contains(std::string_view word) const` |
| `const std::string& name() const;` | `const std::string& word_counter::name() const` |
| `static word_counter from_file(const std::string& path);` | `word_counter word_counter::from_file(const std::string& path)` |
| `explicit word_counter(std::size_t reserve);` | `word_counter::word_counter(std::size_t reserve)` |
| `void draw() const override;`（クラス `circle` の中） | `void circle::draw() const` |
| `std::vector<std::string> split_lines(std::string_view text, bool keep_empty = false);` | `std::vector<std::string> split_lines(std::string_view text, bool keep_empty)` |

型や引数の中の空白は、`text()` で 1 つにまとめます。宣言が複数の行にわたっていても、雛形は 1 行になります。行が長くなったら、第30章の `:CxxFormat`（clang-format）で整えます。

### どこに入れるか

`insert_definition()` は、ソースのバッファで、もう一度クエリを使います。

- **定義がもうあるか**：`@definition`（ソースの定義の名前と引数の部分）の文字列から空白を除いたものと、雛形の 1 行目から戻り値の型を除き、空白を除いたものを比べます。名前空間の名前を付けたものと、付けないものの両方と比べます。同じものがあれば、雛形は作らず、その定義へ移ります。
- **入れる場所**：宣言と同じ名前空間（`textkit` など）の `@body` を探し、その閉じる `}` の行の前に入れます。名前空間がソースに無いか、`}` が行の頭に無いときは、ファイルの終わりに、名前空間の名前を付けて入れます。
- **空行**：前の行が空行でなければ、空行を 1 つはさみます。textkit のソースは、名前空間の閉じる `}` の前に空行を置いているので、雛形の後ろにも空行を残して、その形を保ちます。

雛形は `{` と `}` の 2 行だけで、カーソルを `{` の行に置きます。`o` を押せば、本体を書き始められます。中身を考えるのは、書く人の仕事です。

### 全体の流れ

`M.define()` は、次の順に進みます。

1. 今のバッファを C++ のパーサーで読み、`iter_matches()` で、カーソルの位置を含む `@declaration` を探します。`vim.treesitter.is_in_node_range()` で、位置がノードの範囲に入っているかを確かめます（`:help vim.treesitter.is_in_node_range()`）。入れ子になったクラスでは、外側と内側の両方の宣言が合うことがあるので、いちばん短いものを選びます。
2. `M.signature()` で読みます。
3. 第28章の `switch.find_counterparts()` で、対になるファイルを探し、ソースだけを残します。1 つならそれを、複数なら `vim.ui.select()` で選んでもらいます。無ければ、`:CxxSwitch` で作るように知らせます。
4. `switch.open()` でソースを開き、`insert_definition()` で雛形を入れます。

ここで `switch.lua` の `open()` を使うために、`local function open(path)` を `function M.open(path)` に変え、`switch.lua` の中の 4 か所の呼び出しも `M.open(...)` にします。

### コマンドとキーマップ

`ftplugin\c.lua` の `:CxxFormat` の前に、次を加えます。

```lua
-- カーソルの位置の関数の宣言から、対になるソースに定義の雛形を作る
vim.api.nvim_buf_create_user_command(0, "CxxDefine", function()
  require("cxxkit.define").define()
end, { desc = "関数の宣言から、ソースに定義の雛形を作る" })

vim.keymap.set("n", "<Plug>(CxxDefine)", function()
  require("cxxkit.define").define()
end, { buf = 0, desc = "関数の宣言から、ソースに定義の雛形を作る" })
```

## 37.6 ヘルスチェック、ヘルプ、設計メモ

### ヘルスチェック

C++ のパーサーを入れ直すと、ノードの種類の名前が変わることがあります。そうなると、クエリのファイルは読み込めなくなり、`vim.treesitter.query.get()` がエラーを出します。`:CxxDefine` を使ったときに初めて気づくのでは困るので、`:checkhealth cxxkit` で確かめます。`health.lua` の、パーサーを確かめるところを次のようにします。

```lua
  if vim.treesitter.language.add("cpp") then
    health.ok("C++ の Tree-sitter パーサーがあります")
    -- パーサーの版が変わってノードの名前が変わると、クエリが読み込めなくなる
    local ok, err = pcall(vim.treesitter.query.get, "cpp", "cxxkit_define")
    if ok and err then
      health.ok("クエリ cxxkit_define を読み込めます")
    else
      health.error(
        "クエリ cxxkit_define を読み込めません。:CxxDefine は使えません: " .. tostring(err),
        "パーサーを入れ直すか、queries/cpp/cxxkit_define.scm を直してください（第37章）"
      )
    end
  else
    health.warn(
      "C++ の Tree-sitter パーサーがありません。:CxxFuncLines と :CxxDefine は使えません",
      "第19章の手順で、cpp のパーサーを入れてください"
    )
  end
```

`pcall()` が成功したときは、2 つ目の戻り値がクエリです。エラーのときは、2 つ目の戻り値がエラーのメッセージ、ファイルが無いときは `nil` です。どちらも `tostring()` で表示します。

### ヘルプと設計メモ

`doc\cxxkit.txt` には、次を加えます。全体は見本の `samples\cxxkit.nvim\ch37` にあります。

- 「はじめに」に、関数の定義の雛形を作れること。
- 「コマンド」に `:CxxDefine`、「キーマップ」に `<Plug>(CxxDefine)`。

```
:CxxDefine						*:CxxDefine*
    カーソルの位置にある関数の宣言から、対になるソースに定義の雛形を
    作ります。雛形は、宣言と同じ名前空間の中の終わりに入れます。その
    名前空間がソースに無ければ、ファイルの終わりに、名前空間の名前を
    付けて入れます。引数の既定の値、`static`、`virtual`、`override` は
    定義に書かないので、雛形でも省きます。定義がもうあれば、そこへ
    移ります。テンプレートと、純粋仮想関数には使えません。
    対になるソースが無ければ、先に |:CxxSwitch| で作ってください。
    C++ の Tree-sitter パーサーと、クエリ `cxxkit_define` を使います。
    クエリは、自分の `queries/cpp/cxxkit_define.scm` で置き換えられます
    （|treesitter-query|）。
```

`DESIGN.md` の決まりには、次を加えます。

```markdown
- Tree-sitter のクエリは `queries/cpp/*.scm` に書き、名前は `cxxkit_` で始める（第37章）。パターンが 1 つの小さなクエリ（第29章の行数の表示）は、Lua の中に書いてもよい。
  利用者は、自分の `queries/cpp/` に同じ名前のファイルを置いて、クエリを置き換えたり足したりできる。
```

### 自分の設定

自分の設定（`samples\nvim-config\ch37`）の `after\ftplugin\cpp.lua` に、キーマップを加えます。

```lua
-- 関数の宣言から、ソースに定義の雛形を作る（cxxkit.nvim、第37章）
vim.keymap.set("n", "<leader>cd", "<Plug>(CxxDefine)", { buf = 0, desc = "定義の雛形を作る" })
```

## 37.7 読まないもの

- **テンプレート**：テンプレートの関数は、ふつうヘッダーに定義を書きます。ソースに書くなら `template <typename T>` の行も要るので、`:CxxDefine` は断ります。（練習問題 3）
- **引数の名前の違い**：定義がもうあるかは、文字列で比べています。ソースの定義で引数の名前を変えていたり、`std::string_view` を `string_view` と書いていたりすると、別の関数だと思って、もう 1 つ雛形を作ります。正しく比べるには、型を理解している clangd が要ります。
- **マクロ**：`TEXTKIT_API void add(...);` のように、宣言の前にマクロを付けるプロジェクトがあります。Tree-sitter はマクロを展開しないので、パーサーがこれをどう読むかは、マクロの書き方によります。合わない宣言は、クエリを足して（`;; extends`）対象に加えます。
- **`friend` と、名前の無い名前空間**：雛形の書き方が決まらないので、断ります。

## 37.8 試す

`:restart` して、textkit の `include\textkit\word_counter.h` を開きます。

### 動く環境を確かめる

`:checkhealth cxxkit` に「クエリ cxxkit_define を読み込めます」と出ることを確かめます。

### 定義の雛形を作る

1. 37.1 で足した `bool contains(std::string_view word) const;` の行にカーソルを置き、`<leader>cd` を押します。`src\word_counter.cpp` が開き、名前空間の終わりに雛形が入ります。

   ```cpp
   void word_counter::clear()
   {
       counts_.clear();
       word_total_ = 0;
   }

   bool word_counter::contains(std::string_view word) const
   {
   }

   } // namespace textkit
   ```

   カーソルは `{` の行にあり、「cxxkit: 定義の雛形を作りました。o で本体を書けます」と出ます。

2. `o` を押して、本体を書きます。

   ```cpp
       return counts_.find(word) != counts_.end();
   ```

   `counts_` は `std::less<>` を使った `std::map` なので、`std::string_view` のまま探せます。`:w` で保存します。

3. `<leader>o` でヘッダーに戻り、同じ行でもう一度 `<leader>cd` を押します。今度は雛形を作らず、「cxxkit: 定義はもうあります」と出て、ソースの `contains()` の定義へ移ります。
4. ヘッダーに戻り、`void add(std::string_view text);` の行で `<leader>cd` を押します。これも、もうある定義へ移ります。

### 既定の値を省く

1. `include\textkit\string_utils.h` を開き、`split()` の下に、次の 2 行を足して保存します。

   ```cpp
   // text を行に分ける。keep_empty が false なら、空の行は除く。
   std::vector<std::string> split_lines(std::string_view text, bool keep_empty = false);
   ```

2. 足した行で `<leader>cd` を押します。`src\string_utils.cpp` の名前空間の終わりに、次の雛形が入ります。

   ```cpp
   std::vector<std::string> split_lines(std::string_view text, bool keep_empty)
   {
   }
   ```

   `= false` が消えています。既定の値は、宣言にだけ書くものだからです。

3. このまま保存してビルドすると、値を返していないという警告が出ます。本体を書くのは、練習問題 5 にします。今は `u` で雛形を取り消し、ヘッダーに足した 2 行も消しておきます。

### クエリを確かめる

1. `samples\cxxkit.nvim\ch37` ではなく、自分の `cxxkit.nvim` のフォルダーの `queries\cpp\cxxkit_define.scm` を開きます。
2. `function_declarator` の 1 つを `function_declaration` に書き換え、`:lua vim.treesitter.query.lint(0)` を実行します。その行に診断が出ます。
3. `u` で元に戻し、もう一度 `:lua vim.treesitter.query.lint(0)` を実行すると、診断が消えます。

### Git に記録する

```powershell
cd $env:USERPROFILE\src\cxxkit.nvim
git add .
git commit -m "Tree-sitter のクエリで定義の雛形を作る :CxxDefine を加える"
```

`contains()` を足した textkit も、同じように記録しておきます。

## 37.9 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `cxxkit: C++ の Tree-sitter パーサーか、クエリ cxxkit_define がありません` と出る | `:checkhealth cxxkit` で、どちらが無いかを確かめる。クエリが無いときは、`queries\cpp\` のフォルダーの名前と場所を確かめる |
| `:checkhealth cxxkit` で「クエリ cxxkit_define を読み込めません」と出る | パーサーの版が変わり、クエリの中のノードの名前が無くなった。`.scm` のファイルを開いて `:lua vim.treesitter.query.lint(0)` で、どの名前かを確かめる |
| `cxxkit: カーソルの位置に、関数の宣言がありません` と出る | 宣言の行の外か、関数でない宣言（メンバー変数など）の上で実行した。`:InspectTree` で、その行が `field_declaration` か `declaration` になっているかを確かめる |
| `cxxkit: 対になるソースが見つかりません` と出る | ソースがまだ無い。`:CxxSwitch` で作ってから実行する |
| 同じ定義の雛形が 2 つできる | ヘッダーとソースで、引数の名前や型の書き方が違う（37.7）。片方を消す |
| 雛形がファイルの終わりに入る | ソースに、宣言と同じ名前空間が無いか、`namespace textkit { ... }` が 1 行で閉じている。`using namespace textkit;` で書いたソースも、名前空間が無いものとして扱う |

## まとめ

- Tree-sitter のクエリは、構文木の形を括弧で書いたものです。`:InspectTree` で形を見てから書きます。
- `declarator:` のようなフィールド、`[ ]` の選択肢、入れ子、`@` のキャプチャー、`#` の述語を組み合わせて、探したい形を表せます。`:EditQuery` で試しながら書けます。
- クエリは `queries\{言語}\{名前}.scm` に置き、`vim.treesitter.query.get()` で読み込みます。利用者は、同じ名前のファイルで置き換えたり、`;; extends` で足したりできます。書き間違いは `vim.treesitter.query.lint()` で見つかります。
- パターンに複数のキャプチャーがあり、組で使いたいときは、`iter_matches()` でマッチごとに受け取ります。
- `node:field()`、`node:iter_children()`、`node:named()`、`node:start()` で、ノードの中を読めます。
- ノードを読む関数と、バッファを書き換える関数を分けておくと、テストが書きやすくなります。

第6部はこれで終わりです。cxxkit.nvim は、ヘッダーとソースの切り替えから、ビルド、テスト、clang-tidy、clangd、Tree-sitter まで使う、ひととおりのプラグインになりました。次の第7部では、このプラグインを、ほかの人にも使ってもらえる品質に仕上げます。最初の第38章では、この章の `M.signature()` のような関数に、テストを書きます。

## 練習問題

1. `:EditQuery cpp` で、`word_counter.h` の中の、`const` の付いたメンバー関数の名前だけを目立たせるクエリを書いてください。
2. `contains()` のような、`bool` を返すメンバー関数の宣言だけに合うクエリを書いてください。（ヒント：`type:` フィールドと `#eq?`）
3. `:CxxDefine` をテンプレートのメンバー関数に使えるようにするには、`M.signature()` と `M.head()` をどう変えればよいでしょうか。
4. 自分の設定に `queries\cpp\cxxkit_define.scm` を作り、先頭に `;; extends` を書いて、パターンを 1 つ足しました。`:CxxDefine` の動きを変えずに、足したパターンが読み込まれたことを確かめるには、どうすればよいでしょうか。
5. `split_lines()` の本体を書き、textkit のテストに、`keep_empty` が `true` と `false` のときの 2 つのテストを足してください。`:CxxTestNearest`（第34章）で動かします。

（答えの例：1. `(field_declaration declarator: (function_declarator declarator: (field_identifier) @name (type_qualifier)))`。`(type_qualifier)` を子のパターンとして書くと、`const` の付いた宣言だけに合う。厳密には `constexpr` も `type_qualifier` なので、`((type_qualifier) @q (#eq? @q "const"))` と述語で絞るとよい／2. `((field_declaration type: (primitive_type) @type declarator: (function_declarator)) @declaration (#eq? @type "bool"))`。`(primitive_type)` は `bool`、`int` などの組み込みの型のノード／3. `M.signature()` で、祖先に `template_declaration` があったときに止めるのをやめ、その `parameters:` フィールド（`template_parameter_list`）の文字列を覚えておく。`M.head()` では、その文字列を使って `template <typename T>` の行を雛形の前に足し、クラスの名前を `word_counter<T>::` のように、テンプレートの引数の名前を付けて書く。既定の型（`typename T = int`）は、引数と同じように定義では省く。ただし、ソースに書いたテンプレートの定義は、ほかのソースから使えないことが多いので、そもそもヘッダーに書くほうがよい／4. `:lua print(vim.inspect(vim.treesitter.query.get_files("cpp", "cxxkit_define")))` で、自分のファイルとプラグインのファイルの両方が並ぶことを確かめる。`;; extends` を書き忘れると、自分のファイルだけが使われ、`:CxxDefine` が動かなくなる／5. 本体の例：`std::vector<std::string> result; std::size_t start = 0; while (start <= text.size()) { auto end = text.find('\n', start); if (end == std::string_view::npos) { end = text.size(); } auto line = text.substr(start, end - start); if (keep_empty || !line.empty()) { result.emplace_back(line); } start = end + 1; } return result;`。テストは `TEST(StringUtilsTest, SplitLinesDropsEmpty)` などの名前で、`split_lines("a\n\nb")` が `{"a", "b"}`、`split_lines("a\n\nb", true)` が `{"a", "", "b"}` になることを `EXPECT_EQ` で確かめる）

## 参照した情報源

- `:help treesitter-query`（`queries` フォルダーのしくみと、最初に見つかったファイルが使われること）、`:help treesitter-predicates`、`:help treesitter-predicate-eq?`、`:help treesitter-predicate-lua-match?`、`:help treesitter-predicate-any-of?`、`:help treesitter-predicate-has-ancestor?`、`:help treesitter-predicate-not`、`:help treesitter-directives`、`:help treesitter-query-modeline-extends`
- `:help vim.treesitter.query.get()`、`:help vim.treesitter.query.get_files()`、`:help vim.treesitter.query.lint()`、`:help ft-query-plugin`、`:help news-0.12`（クエリのファイルを自動で確かめなくなったこと）、`:help vim.treesitter.query.edit()`、`:help :EditQuery`、`:help :InspectTree`
- `:help Query:iter_matches()`、`:help Query:iter_captures()`、`:help TSNode:field()`、`:help TSNode:iter_children()`、`:help TSNode:named()`、`:help TSNode:equal()`、`:help TSNode:start()`、`:help TSNode:byte_length()`、`:help vim.treesitter.get_node_text()`、`:help vim.treesitter.is_in_node_range()`、`:help vim.treesitter.get_parser()`、`:help vim.treesitter.language.add()`
- `:help nvim_buf_get_text()`、`:help nvim_buf_set_lines()`、`:help vim.ui.select()`
- Neovim v0.13.0 のソース `runtime/lua/vim/filetype/detect.lua`（`.h` のファイルタイプの決め方）
- tree-sitter-cpp と tree-sitter-c の `grammar.js`（`field_declaration`、`function_declarator`、`reference_declarator`、`optional_parameter_declaration` の形と、コンストラクターの宣言が `declaration` になること）
- Tree-sitter のドキュメント「Query Syntax」（https://tree-sitter.github.io/tree-sitter/using-parsers/queries/1-syntax.html ）
