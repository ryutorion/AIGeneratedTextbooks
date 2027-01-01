# 第2章 Windowsに開発環境を作る

## この章で作るもの

本書のサンプルを書き、動かし、検査するための環境を作ります。

完成すると、`npm run dev`というコマンドでサンプルの一覧ページが開きます。一覧から第2章を選ぶと、環境を確かめる3つの項目に「○」が並びます。

## 前章からの続き

第1章では、開発者ツールに直接コードを貼り付けました。短い実験には便利ですが、コードを保存できず、書き間違いを事前に見つける手段もありません。この章で、ファイルに書いて動かす方法に切り替えます。

## 概念の説明

### なぜ道具が必要なのか

本書のサンプルはTypeScriptで書きます。しかし、ブラウザーはTypeScriptをそのまま実行できません。また、ブラウザーでWebGPUを使うには、ファイルを直接開くのではなく、`http://localhost`のようなアドレスで開く必要があります。

そこで、次の3つを使います。

| 道具 | 役目 |
|---|---|
| Node.jsとnpm | 道具を動かす土台と、道具を入手する仕組み |
| TypeScript | 型の誤りを、実行する前に見つける |
| Vite | TypeScriptをJavaScriptに変換し、`localhost`で配信する |

**Node.js**は、ブラウザーの外でJavaScriptを動かす実行環境です。TypeScriptもViteも、Node.jsの上で動きます。**npm**はNode.jsに付属する道具で、公開されている部品（パッケージ）を入手し、版を記録します。

### 変換と型検査は、別の仕事です

ここは誤解しやすいところです。

```mermaid
flowchart LR
    A["main.ts"] --> B["Vite<br>型の記述を取り除く"] --> C["ブラウザーで実行"]
    A --> D["tsc<br>型の誤りを探す"] --> E["エラーの一覧"]
```

- **Vite**は、TypeScriptから型の記述を取り除いてJavaScriptにします。型が正しいかどうかは調べません。
- **`tsc`**（TypeScriptのコンパイラー）は、型の誤りを調べます。本書ではJavaScriptのファイルを出力させず、検査だけに使います。

つまり、型に誤りがあっても、ブラウザーでは動いてしまうことがあります。この章の段階6で実際に試します。

### 型とは何か

型は、値の種類の約束です。たとえば`boolean`は`true`か`false`だけを表します。

```ts
let ok: boolean = true;
ok = 'yes'; // 誤り：文字列はbooleanではない
```

WebGPUでは、多くの項目を持つ設定をGPUへ渡します。項目名の書き間違いや入れ忘れを、型検査が実行前に見つけてくれるので、TypeScriptを使う効果が大きい分野です。

## 実装

### 段階1：Visual Studio CodeとNode.jsを入れる

Windowsのスタートメニューから「ターミナル」を開きます。PowerShellが起動するので、次の2つのコマンドを順に実行します。すでに入っているものは飛ばしてかまいません。

```powershell
winget install --id Microsoft.VisualStudioCode -e
```

```powershell
winget install --id OpenJS.NodeJS.LTS -e
```

`winget`は、Windowsに付属するアプリの管理ツールです。`LTS`は長期サポート版を指します。`winget`が使えない場合は、[Node.jsの公式サイト](https://nodejs.org/)と[Visual Studio Codeの公式サイト](https://code.visualstudio.com/)からインストーラーを入手します。

インストールが終わったら、**ターミナルを開き直します**。開いたままのターミナルは、新しく入った`node`の場所を知らないためです。

```powershell
node --version
```

`v26`で始まる版が表示されれば成功です。

### 段階2：npmが動くことを確かめる

```powershell
npm --version
```

版の番号が表示されれば、段階3へ進みます。次のようなエラーが出た場合は、ここで直します。

```text
npm: このシステムではスクリプトの実行が無効になっているため、ファイル C:\Program Files\nodejs\npm.ps1 を読み込めません。
```

エラーを読むと、止まったのはnpmそのものではなく、`npm.ps1`というPowerShellのスクリプトだと分かります。PowerShellには、スクリプトの実行を制限する**実行ポリシー**があります。Windowsに標準で入っているWindows PowerShell 5.1では、既定が`Restricted`（スクリプトを実行しない）です。

直し方は2つあります。

**方法A：自分のアカウントだけ、実行ポリシーを変える（本書で使う方法）**

```powershell
Set-ExecutionPolicy -ExecutionPolicy RemoteSigned -Scope CurrentUser
```

`RemoteSigned`にすると、自分のPCで作ったスクリプトは実行でき、インターネットから入手したスクリプトには信頼できる発行元の署名が必要になります。`-Scope CurrentUser`は、変更の範囲を自分のアカウントに限る指定です。会社や学校のPCでは、管理者の方針を先に確認してください。

**方法B：設定を変えずに、`npm.cmd`を使う**

```powershell
npm.cmd --version
```

`npm.cmd`はPowerShellのスクリプトではないので、実行ポリシーの対象になりません。この方法を選んだ場合は、以後の`npm`を`npm.cmd`に、`npx`を`npx.cmd`に読み替えてください。

### 段階3：プロジェクトのフォルダーを作る

好きな場所に作業用のフォルダーを作り、Visual Studio Codeで開きます。

```powershell
mkdir LearningWebGPU
```

```powershell
cd LearningWebGPU
```

```powershell
code .
```

Visual Studio Codeで「ターミナル」→「新しいターミナル」を選ぶと、このフォルダーでPowerShellが開きます。以後のコマンドは、ここで実行します。

次に、`package.json`というファイルを作ります。プロジェクトが使う部品と、よく使うコマンドを記録するファイルです。

ファイル：`package.json`

```json
{
  "name": "learning-webgpu",
  "private": true,
  "type": "module",
  "scripts": {
    "dev": "vite",
    "dev:lan": "vite --host",
    "typecheck": "tsc -p .",
    "build": "vite build",
    "test": "vitest run",
    "check:wgsl": "node tools/check-wgsl.mjs",
    "check:book": "node tools/check-book.mjs",
    "check:browsers": "node tools/check-browsers.mjs"
  },
  "dependencies": {
    "wgpu-matrix": "3.4.3"
  },
  "devDependencies": {
    "typescript": "7.1.2",
    "vite": "8.4.6",
    "vitest": "5.1.2",
    "webgpu": "0.6.2"
  }
}
```

主な項目の意味は次のとおりです。

| 項目 | 意味 | 間違えたとき |
|---|---|---|
| `private` | 誤って公開することを防ぐ | 省いても動くが、公開の操作を止められない |
| `type` | `.js`を、`import`を使う新しい形式として扱う | 省くと、古い形式とみなされる場合がある |
| `scripts` | `npm run 名前`で実行するコマンド | 名前が違うと`Missing script`と表示される |
| `dependencies` | 実行時に使う部品 | |
| `devDependencies` | 開発時にだけ使う部品 | |

版の番号には`^`を付けません。`^8.4.6`と書くと、より新しい8系が入ることがあり、本書と結果が変わる可能性があるためです。

部品の役目と、登場する章は次のとおりです。

| 部品 | 版 | 役目 | 使う章 |
|---|---|---|---|
| `typescript` | 7.1.2 | 型検査 | この章から |
| `vite` | 8.4.6 | 変換と配信 | この章から |
| `vitest` | 5.1.2 | CPU側の処理のテスト | 第4章の補足、第17章から |
| `webgpu` | 0.6.2 | シェーダーの検証 | 任意。`tools/`のスクリプトが使う |
| `wgpu-matrix` | 3.4.3 | 行列計算 | 第20章から |

`check:`で始まる3つは、本書のサンプルと原稿を点検するためのコマンドです。自分でコードを書き進めるときは、なくてもかまいません。

部品を入れます。

```powershell
npm install
```

`node_modules`というフォルダーと、`package-lock.json`というファイルができます。前者は部品の本体です。後者は、実際に入った版をすべて記録したもので、手で書き換えません。

npmの版によっては、次の警告が出ます。

```text
npm warn install-scripts 1 package had install scripts blocked because they are not covered by allowScripts:
npm warn install-scripts   webgpu@0.6.2 (postinstall: node build/postinstall.js)
```

これは、部品に含まれるスクリプトの自動実行を、npmが安全のために止めたという知らせです。このスクリプトはmacOS専用の後始末で、Windowsでは何もしません。許可せずに、そのまま進めて問題ありません。

### 段階4：TypeScriptを設定する

ファイル：`tsconfig.json`

```json
{
  "compilerOptions": {
    "target": "ES2024",
    "module": "ESNext",
    "moduleResolution": "bundler",
    "lib": ["ES2024", "DOM", "DOM.Iterable"],
    "types": ["vite/client"],
    "strict": true,
    "noEmit": true,
    "skipLibCheck": true,
    "verbatimModuleSyntax": true
  },
  "include": ["samples", "tests"]
}
```

| 項目 | 指定する理由 | 間違えたとき |
|---|---|---|
| `target` | 使うJavaScriptの世代を決める | 古くすると、新しい書き方がエラーになることがある |
| `module`、`moduleResolution` | `import`の探し方を、Viteに合わせる | `import './color'`のような書き方が見つからなくなる |
| `lib` | 標準で使える機能の型を選ぶ | `DOM`がないと、`document`や`navigator.gpu`が見つからない |
| `types` | Viteが用意する型を使う | `.wgsl?raw`の読み込みが型エラーになる（第5章） |
| `strict` | 検査を厳しくする | 省くと、`null`の確認漏れなどを見逃す |
| `noEmit` | 検査だけを行う | 省くと、JavaScriptのファイルがあちこちにできる |
| `skipLibCheck` | 部品の型定義そのものの検査を省く | 省くと、検査が遅くなる |
| `verbatimModuleSyntax` | 型だけの読み込みに`import type`を求める | 型と値の区別が曖昧になる |
| `include` | 検査するフォルダーを決める | 含まれないファイルは、単独では検査されない |

#### `@webgpu/types`は入れません

WebGPUの古い記事では、型定義として`@webgpu/types`を入れるよう説明しています。本書では**入れません**。

TypeScript 7.1は、標準の型定義（`lib.dom.d.ts`）にWebGPUの型を含みます。`lib`に`DOM`を指定するだけで使えます。両方を入れると、同じ名前の型が2か所で定義されます。`skipLibCheck`を`false`にして検査すると、次のエラーになりました。

```text
error TS2300: Duplicate identifier 'GPUQueueDescriptor'.
```

`skipLibCheck: true`では、この重複が表に出ないことがあります。見えないだけで混ざっているので、初めから入れないのが安全です。

### 段階5：Viteを設定し、ページを作る

本書では、章ごとに`samples/ch02/`、`samples/ch03/`のようなフォルダーを作ります。Viteに、そのことを教えます。

ファイル：`vite.config.js`

```js
import { readdirSync } from 'node:fs';
import { resolve } from 'node:path';
import { defineConfig } from 'vite';

const root = resolve(import.meta.dirname, 'samples');

// samples/ch01、samples/ch02……を探し、それぞれのindex.htmlを入口にする
const chapters = readdirSync(root).filter((name) => /^ch\d\d$/.test(name));
const input = { index: resolve(root, 'index.html') };
for (const chapter of chapters) {
  input[chapter] = resolve(root, chapter, 'index.html');
}

export default defineConfig({
  root,
  appType: 'mpa',
  build: {
    outDir: resolve(import.meta.dirname, 'dist'),
    emptyOutDir: true,
    target: 'esnext',
    rolldownOptions: { input },
  },
  test: {
    root: import.meta.dirname,
    include: ['tests/**/*.test.ts'],
  },
});
```

- `root`は、配信するフォルダーです。`samples`にすると、`http://localhost:5173/ch02/`で`samples/ch02/index.html`が開きます。
- `appType: 'mpa'`は、複数のページからなるサイトだという指定です。既定のままだと、URLを間違えたときに、エラーではなく一覧ページが表示されて混乱します。
- `build`は、公開用のファイルを作るときの設定です。`rolldownOptions.input`に、すべてのページを並べます。入れ忘れたページは、出力されません。
- `test`は、単体テストの設定です。

次に、一覧ページを作ります。

ファイル：`samples/index.html`

```html
<!doctype html>
<html lang="ja">
  <head>
    <meta charset="utf-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1" />
    <link rel="icon" href="data:," />
    <title>TypeScriptで学ぶWebGPU入門：サンプル一覧</title>
  </head>
  <body>
    <h1>サンプル一覧</h1>
    <ul>
      <li><a href="./ch01/">第1章 WebGPUの全体像</a></li>
      <li><a href="./ch02/">第2章 Windowsに開発環境を作る</a></li>
```

`<li>`の行は、章が進むたびに1行ずつ足します。自分で一から作っている場合は、今は第2章の行だけでかまいません。その後に、`</ul>`、`</body>`、`</html>`を書いて閉じます。

続いて、第2章のページです。

ファイル：`samples/ch02/index.html`

```html
<!doctype html>
<html lang="ja">
  <head>
    <meta charset="utf-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1" />
    <link rel="icon" href="data:," />
    <title>第2章 Windowsに開発環境を作る</title>
  </head>
  <body>
    <h1>第2章 Windowsに開発環境を作る</h1>
    <ul id="checks"></ul>
    <script type="module" src="./main.ts"></script>
  </body>
</html>
```

`<link rel="icon" href="data:," />`は、空のアイコンの指定です。ないと、ブラウザーがアイコンのファイルを探し、見つからないというエラーがコンソールに出ることがあります。

`<script>`が、`main.ts`を直接読み込んでいます。Viteが配信するときにJavaScriptへ変換するので、このように書けます。`type="module"`を付けると、ほかのファイルを`import`で読み込めます。また、ページの読み込みが終わってから実行されます。

最後に、`main.ts`を作ります。まず、調べる項目の形を決めます。

ファイル：`samples/ch02/main.ts`

```ts
type Check = {
  name: string;
  ok: boolean;
  advice: string;
};
```

`type Check`は、「`name`と`advice`は文字列、`ok`は真偽値」という約束です。この約束に沿って、3つの項目を並べます。

ファイル：`samples/ch02/main.ts`

```ts
const checks: Check[] = [
  {
    name: 'TypeScriptのコードが動いている',
    ok: true,
    advice: '',
  },
  {
    name: 'セキュアコンテキストで開いている',
    ok: window.isSecureContext,
    advice: 'アドレスバーのURLをhttp://localhost:5173/にしてください。',
  },
  {
    name: 'navigator.gpuがある',
    ok: 'gpu' in navigator,
    advice: 'ChromeまたはEdgeを最新版に更新してください。',
  },
];
```

`Check[]`は、`Check`の配列という意味です。「セキュアコンテキスト」は、ブラウザーが安全とみなす開き方のことで、第3章で説明します。

結果をページに表示します。

ファイル：`samples/ch02/main.ts`

```ts
const list = document.querySelector('#checks');
if (!list) {
  throw new Error('index.htmlにid="checks"の要素が必要です。');
}

for (const check of checks) {
  const item = document.createElement('li');
  item.textContent = check.ok ? `○ ${check.name}` : `× ${check.name}：${check.advice}`;
  list.append(item);
}
```

`querySelector`は、要素が見つからないと`null`を返します。TypeScriptは、`null`かもしれない値をそのまま使うことを許しません。そこで、先に確認し、見つからないときは理由の分かるエラーにします。この書き方は、本書を通じて何度も使います。

### 段階6：わざと型を間違える

最初の項目の`ok: true`を、`ok: 'yes'`に変えて保存してください。

```powershell
npm run dev
```

表示されたURL（`http://localhost:5173/`）を、Ctrlキーを押しながらクリックします。第2章を開くと、**エラーは出ず**、「○」が表示されます。JavaScriptでは、空でない文字列は真とみなされるためです。

Viteは動かしたまま、別のターミナルを開き、型検査を実行します。

```powershell
npm run typecheck
```

```text
samples/ch02/main.ts(10,5): error TS2322: Type 'string' is not assignable to type 'boolean'.
```

「10行目：文字列は`boolean`に入れられません」という意味です。実行しただけでは気付けない誤りを、型検査が見つけました。`ok: true`に戻し、もう一度実行してエラーが消えることを確かめてください。

Visual Studio Codeでは、同じ誤りに赤い波線が付きます。波線があるうちは、ブラウザーで動いていても直しておきます。

## 動作確認

`npm run dev`を実行したまま`http://localhost:5173/ch02/`を開き、次の表示を確かめます。

```text
○ TypeScriptのコードが動いている
○ セキュアコンテキストで開いている
○ navigator.gpuがある
```

ファイルを保存すると、ページは自動で更新されます。サーバーを止めるときは、ターミナルでCtrl+Cを押します。

別のターミナルで、残りの検査も実行します。

```powershell
npm run typecheck
```

何も表示されずに終われば成功です。

```powershell
npm run build
```

`✓ built in`で始まる行が出れば成功です。公開用のファイルが`dist`フォルダーにできます。

## うまくいかないとき

### `node`や`code`が見つからないと表示される

- **原因**：インストールする前から開いているターミナルを使っています。
- **対処**：ターミナルを開き直します。Visual Studio Codeの中のターミナルなら、Visual Studio Codeごと開き直します。

### `npm.ps1`を読み込めないと表示される

- **原因**：PowerShellの実行ポリシーです。
- **対処**：段階2の方法AかBを行います。

### `Missing script: "dev"`と表示される

- **原因**：`package.json`のないフォルダーで実行しているか、`scripts`の名前が違います。
- **対処**：`dir`と入力し、`package.json`が一覧にあることを確かめます。

### URLのポート番号が5173ではない

- **原因**：別のサーバーが5173番を使っているため、Viteが次の空き番号を選びました。
- **対処**：表示されたURLを使えば、そのまま進められます。前に起動したViteが残っているなら、そのターミナルでCtrl+Cを押して止めます。

### `index.html`をダブルクリックして開くと動かない

- **原因**：URLが`file:`で始まっています。この開き方では、TypeScriptの変換が行われません。
- **対処**：必ず`npm run dev`で表示されたURLを開きます。

### ARM64版のWindowsで`navigator.gpu`が「×」になる

- **原因**：gpuwebの実装状況ページによると、ARM64版のWindowsでは、Chromeのフラグを有効にする必要があります（2026年12月31日に確認）。
- **対処**：`chrome://flags/#enable-unsafe-webgpu`を開いて「Enabled」にし、ブラウザーを再起動します。名前に「unsafe」とあるとおり、実験中の機能も有効になります。学習が終わったら元に戻してください。筆者はARM64のPCで確認していません。

## まとめ

- Viteは変換と配信、`tsc`は型検査を担当します。役目が違うので、両方を使います。
- PowerShellで`npm`が止まるのは、実行ポリシーが原因です。
- TypeScript 7.1はWebGPUの型を標準で含むので、`@webgpu/types`は入れません。
- 版を固定しておくと、あとから同じ結果を再現できます。

次の章では、いよいよWebGPUからGPUに接続します。

## 練習問題

1. **基本**：`checks`に、画面の幅が1024以上かを調べる項目を足してください。幅は`window.innerWidth`で得られます。
2. **応用**：`advice`を書き忘れた項目を作り、型検査が何と表示するかを確かめてください。次に、`advice`を省略できるように型を変えてください。
3. **発展**：`npm run build`を実行し、`dist`の中身を見てください。`main.ts`はどうなりましたか。型の記述は残っていますか。

解答は[answers/02.md](answers/02.md)にあります。

## 参考資料

- [about_Execution_Policies（Microsoft Learn）](https://learn.microsoft.com/powershell/module/microsoft.powershell.core/about/about_execution_policies)
- [Vite：静的アセットの扱い](https://vite.dev/guide/assets)
- [Vite：本番用のビルド](https://vite.dev/guide/build)
- [Node.jsの版の一覧](https://nodejs.org/dist/index.json)
- [gpuwebの実装状況](https://github.com/gpuweb/gpuweb/wiki/Implementation-Status)
