# 第1章 WebGPUの全体像

## この章で作るもの

ブラウザーの開発者ツールに短いコードを貼り付け、次の2つを確かめます。

- 自分のブラウザーでWebGPUが使えるか
- 画面の画素をCPUで1つずつ塗ると、どれくらい時間がかかるか

完成すると、コンソールに「WebGPUを使えます」という文と、画面の大きさごとの処理時間が並びます。Node.jsなどのインストールは次の章で行うので、この章で必要なのはChromeかEdgeだけです。

## 前章からの続き

最初の章なので、前提はありません。何らかの言語で変数、関数、繰り返しを使ったことがあれば読み進められます。TypeScript、3Dグラフィックス、GPUの知識は、必要になったところで説明します。

## 概念の説明

### 画面を塗るのは、量の多い仕事です

画面は、画素（pixel）という小さな点の集まりです。画像を表示するとは、すべての画素の色を決めることです。

| 画面の大きさ | 画素の数 | 毎秒60回塗り直すときの画素の数 |
|---|---:|---:|
| 1920×1080 | 2,073,600 | 124,416,000 |
| 3840×2160 | 8,294,400 | 497,664,000 |

滑らかに動く画面を毎秒60回の更新で作るなら、1回に使える時間は約16.7ミリ秒（1000÷60）です。その間に、数百万個の画素の色を決め終えなければなりません。

1つの画素の計算は難しくありません。問題は数です。

### CPUとGPUは得意な仕事が違います

- **CPU**は、少数の高性能なコアを持ちます。条件分岐の多い、順序のある仕事が得意です。
- **GPU**は、単純な計算をする回路を大量に持ちます。同じ計算を、違うデータに対して一斉に行う仕事が得意です。

画素の色の計算は「同じ計算を、違う位置に対して行う」仕事なので、GPUに向いています。ある画素の色を決めるのに、隣の画素の計算が終わるのを待つ必要もありません。

GPU上で動くプログラムを**シェーダー**（shader）と呼びます。WebGPUでは、WGSL（WebGPU Shading Language）という言語で書きます。

そこで、役割を次のように分けます。

| CPU（TypeScript） | GPU（WGSL） |
|---|---|
| 何を描くかを決める | 頂点の位置や画素の色を計算する |
| データを用意してGPUへ送る | 受け取ったデータを大量に並列処理する |
| 実行してほしい命令を並べる | 命令を順に実行する |

### 命令は、記録してからまとめて送ります

WebGPUでは、「この色で塗って」という関数を呼んでも、その場では実行されません。命令はいったん記録され、あとでまとめてGPUへ送られます。

```mermaid
sequenceDiagram
    participant C as CPU（TypeScript）
    participant Q as キュー
    participant G as GPU
    C->>C: 命令を記録する
    C->>C: 記録を完成させる
    C->>Q: まとめて送る（submit）
    Note over C: CPUは待たずに次の仕事へ進む
    Q->>G: 順に渡す
    G->>G: 実行する
```

料理の注文に似ています。1品ずつ厨房へ走るのではなく、注文票に書いてから渡します。正確に言うと、記録したものを**コマンドバッファー**（command buffer）、渡す先を**キュー**（queue）と呼びます。CPUは、GPUの処理が終わるのを待たずに次へ進みます。

この形になっている理由は2つあります。

1. **やり取りの回数を減らすため。** CPUからGPUへの依頼には手間がかかります。まとめれば手間は1回で済みます。
2. **両方を同時に働かせるため。** GPUが前の画面を描いている間に、CPUは次の準備ができます。

この仕組みは、あとで出会う疑問の答えにもなります。「関数を呼んだのに、エラーが次の行で起きない」「結果を読むのに`await`が要る」のは、CPUとGPUが別々の時間で動いているからです。

### 命令がGPUに届くまで

TypeScriptの命令は、いくつかの層を通ってGPUに届きます。図はWindows版のChromeの場合です。

![WebGPUの命令が、TypeScript、WebGPU API、Dawn、Direct3D 12、ドライバーを通ってGPUに届く図](images/01_layers.svg)

- **WebGPU API**は、ブラウザーが用意する窓口です。JavaScriptやTypeScriptから使えます。
- **Dawn**は、Chromiumに入っているWebGPUの実装です。命令に誤りがないかを調べ、OSごとの描画APIに変換します。Chromeと同じくChromiumを基にしたEdgeも、Dawnを使います。Firefoxは`wgpu`という別の実装を使います。
- **Direct3D 12**は、Windowsが持つ描画APIです。macOSではMetal、LinuxやAndroidでは主にVulkanが同じ役目を担います。

ページを動かすプロセスは、安全のためにOSの機能へ直接触れられないよう制限されています（サンドボックス）。GPUを扱う仕事は、別のプロセスが引き受けます。

層が多いことは、手間に見えるかもしれません。しかし、この層のおかげで、同じコードがWindows、macOS、Androidで動きます。また、誤った命令はGPUに届く前に検証で止まるので、ページの間違いがほかのページやOSを壊すことを防げます。

### WebGPUは、絵を描くだけのAPIではありません

WebGPUが用意するのは、「三角形を描く」「大量の計算をする」といった低い段階の機能です。「立方体を置く」「影を付ける」という関数はありません。それらは、本書で順に作っていきます。

## 実装

### 段階1：開発者ツールを開く

ChromeかEdgeで、WebGPUの仕様書 <https://www.w3.org/TR/webgpu/> を開きます。`https`で始まるページなら、ほかのページでもかまいません。WebGPUは、`https`のような安全な接続で開いたページでしか使えないためです。この条件は第3章で詳しく説明します。

F12キーを押し、「Console」（「コンソール」）タブを選びます。

### 段階2：WebGPUが使えるかを調べる

次のコードをコンソールに貼り付け、Enterキーを押します。

```js
const gpu = navigator.gpu;
const adapter = gpu ? await gpu.requestAdapter() : null;
console.log(adapter ? 'WebGPUを使えます' : 'WebGPUを使えません');
```

- `navigator.gpu`は、WebGPUの入口です。対応していないブラウザーや、安全でない接続では存在しません。
- `requestAdapter()`は、使えるGPUを探します。見つからなければ`null`を返します。探すのに時間がかかるので、`await`で結果を待ちます。

「WebGPUを使えます」と表示されれば、本書のサンプルを動かせます。

### 段階3：CPUで画素を塗ってみる

次に、CPUだけで画面を塗る時間を測ります。同じコンソールに貼り付けてください。

```js
function paintOnCpu(width, height) {
  const pixels = new Uint8ClampedArray(width * height * 4);
  for (let y = 0; y < height; y += 1) {
    for (let x = 0; x < width; x += 1) {
      const i = (y * width + x) * 4;
      const wave = Math.sin((x / width) * 20) * Math.cos((y / height) * 20);
      pixels[i] = (x / width) * 255;
      pixels[i + 1] = (y / height) * 255;
      pixels[i + 2] = (wave * 0.5 + 0.5) * 255;
      pixels[i + 3] = 255;
    }
  }
  return pixels;
}

for (const [width, height] of [[640, 360], [1920, 1080], [3840, 2160]]) {
  const start = performance.now();
  paintOnCpu(width, height);
  console.log(`${width}×${height}：${(performance.now() - start).toFixed(1)}ミリ秒`);
}
```

`paintOnCpu`は、左上から右へ、上から下へと画素を1つずつ訪れます。画素1つは、赤、緑、青、不透明度の4つの数で表します。そのため、配列の長さは「幅×高さ×4」です。

### 段階4：結果を読む

筆者の環境（アプリ内のChromium 156）で一度測った値は、次のとおりです。CPUの性能やほかの処理の状況で変わるので、自分の結果と傾向を比べてください。

| 大きさ | 画素の数 | 時間 |
|---|---:|---:|
| 640×360 | 230,400 | 4.7ミリ秒 |
| 1920×1080 | 2,073,600 | 41.0ミリ秒 |
| 3840×2160 | 8,294,400 | 161.6ミリ秒 |

この環境では、1920×1080の時点で、毎秒60回の更新に必要な16.7ミリ秒を超えました。しかも、ここで計算しているのは簡単な模様だけです。光や影、材質の計算を加えれば、1画素あたりの仕事はずっと増えます。

画素の数に応じて仕事が増えることは、GPUでも変わりません。違うのは、GPUが多数の画素を同時に計算できることです。これが、描画をGPUに任せる理由です。

## 動作確認

コンソールに次のような表示が出れば完了です。数値は環境によって異なります。

```text
WebGPUを使えます
640×360：4.7ミリ秒
1920×1080：41.0ミリ秒
3840×2160：161.6ミリ秒
```

同じ内容をページにしたものを、`samples/ch01/`に用意しました。第2章で環境を整えると開けます。塗った模様を画面で見ることもできます。

## うまくいかないとき

### 「WebGPUを使えません」と表示される

- **原因1**：`http`で始まるページや、ブラウザーの設定画面などを開いている。
  **対処**：`https`で始まるページを開いて、もう一度試します。
- **原因2**：ブラウザーが古い。
  **対処**：Chromeなら`chrome://settings/help`、Edgeなら`edge://settings/help`を開いて更新します。
- **原因3**：GPUドライバーが古いなどの理由で、ブラウザーがGPUを使えない。
  **対処**：`chrome://gpu`を開き、「WebGPU」の行を見ます。「Hardware accelerated」でなければ、GPUドライバーを更新します。詳しくは第3章で説明します。

### コードを貼り付けられない

- **原因**：初めて貼り付けるときに、ブラウザーが安全のため止めることがあります。だまして危険なコードを貼らせる手口を防ぐためです。
- **対処**：画面の警告を読み、指示された文字を入力します。コンソールには、自分で内容を理解したコードだけを貼り付けてください。

### `Identifier 'adapter' has already been declared`と表示される

- **原因**：同じ名前の変数が、すでに宣言されています。
- **対処**：ページを再読み込みしてから貼り付けます。

## Windowsの裏側

WebGPUの考え方は、Direct3D 12とよく似ています。どちらも、命令を記録し、キューへまとめて送ります。

| WebGPU | Direct3D 12での主な対応 |
|---|---|
| `GPUDevice` | `ID3D12Device` |
| `GPUQueue` | `ID3D12CommandQueue` |
| `GPUCommandEncoder`、`GPUCommandBuffer` | `ID3D12GraphicsCommandList` |

大きな違いは、WebGPUのほうが利用者に任せる仕事が少ないことです。Direct3D 12では、GPUがまだ使っているメモリを書き換えないように管理することや、リソースの状態の切り替えを、プログラムの側で行います。WebGPUでは、実装（ChromeならDawn）が引き受けます。

## まとめ

- 画面を塗る仕事は、単純な計算を大量に繰り返すものです。
- GPUは、同じ計算を多くのデータに対して同時に行うのが得意です。
- WebGPUでは、CPUが命令を記録し、まとめてキューへ送ります。CPUとGPUは別々の時間で動きます。
- Windows版Chromeでは、命令がDawnを通ってDirect3D 12に変換されます。

次の章では、TypeScriptでサンプルを書いて動かすための環境を作ります。

## 練習問題

1. **基本**：2560×1440の画面の画素数を計算してください。毎秒144回塗り直すと、1秒に何画素を塗ることになりますか。
2. **応用**：`paintOnCpu`の`wave`の計算を10回繰り返すように変え、時間がどう変わるかを測ってください。
3. **発展**：次の仕事のうち、GPUに向いているものはどれですか。理由も考えてください。
   (a) 写真のすべての画素を白黒に変える、(b) 1行ずつ前の行の結果を使って計算する帳簿、(c) 10万個の粒子をそれぞれ独立に動かす

解答は[answers/01.md](answers/01.md)にあります。

## 参考資料

- [WebGPU仕様（W3C）](https://www.w3.org/TR/webgpu/)
- [Dawnの説明（GitHub）](https://github.com/google/dawn)
- [Dawnのリポジトリの構成](https://github.com/google/dawn/blob/main/docs/dawn/overview.md)
- [Chromiumの描画の構成（Chrome for Developers）](https://developer.chrome.com/docs/chromium/renderingng-architecture)
- [gpuwebの実装状況](https://github.com/gpuweb/gpuweb/wiki/Implementation-Status)
- [WebGPUのトラブルシューティング（Chrome for Developers）](https://developer.chrome.com/docs/web-platform/webgpu/troubleshooting-tips)
