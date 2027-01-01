# 付録F 新しい機能と対応状況

本編では、広く使える機能だけを扱いました。この付録では、その先にある機能と、対応状況の調べ方を紹介します。内容は2027年1月1日時点のものです。

## ブラウザーの対応状況

GPU for the Web Community Groupの実装状況のページをもとにした表です。

| ブラウザー | 環境 | 状況 |
|---|---|---|
| Chrome、Edge | Windows（x86、x64）、macOS、ChromeOS | 113から |
| Chrome、Edge | Windows（ARM64） | フラグが必要 |
| Chrome | Android 12以降、ARM、Qualcomm、IntelのGPU | 121から |
| Chrome、Edge | Linux、Intel Gen12以降のGPU | 144から |
| Chrome、Edge | Linux、NVIDIA（Wayland） | 147から |
| Firefox | Windows | 141から |
| Firefox | macOS（Appleシリコン） | 145から。147からは、すべてのmacOSの版 |
| Firefox | Linux | Nightlyのみ |
| Safari | macOS、iOS、iPadOS、visionOSの26 | 26から |

本書のサンプルは、Windows版のChrome 159とEdge 159で確かめています。Firefoxでは確かめていません。

## 機能は4種類ある

| 種類 | 調べ方 | 使い始め方 |
|---|---|---|
| 追加の機能（feature） | `adapter.features.has('名前')` | `requestDevice()`の`requiredFeatures`に書く |
| 上限（limit） | `adapter.limits.名前` | `requiredLimits`に書く |
| WGSLの拡張（enable） | 対応する機能を求める | WGSLの先頭に`enable 名前;` |
| WGSLの言語機能（requires） | `navigator.gpu.wgslLanguageFeatures.has('名前')` | そのまま使える。`requires 名前;`と書くと、必要なことが伝わる |

求めていない機能は、GPUが対応していても使えません。第43章の`chooseFeatures()`のように、**あれば使い、なければ別の方法にする**のが基本です。

## immediates：小さな値を、バッファーなしで渡す

物体ごとの番号や色のような小さな値を、バッファーもバインドグループも作らずに、シェーダーへ渡せます。第21章で扱った「物体ごとの値」の、もう1つの渡し方です。Chromeでは、149と150の変更点として紹介されました。

WGSL側は、`var<immediate>`で受け取ります。

```wgsl
requires immediate_address_space;

var<immediate> color: vec4f;

@fragment
fn fragmentMain() -> @location(0) vec4f {
  return color;
}
```

TypeScript側は、パイプラインを選んだ後に、`setImmediates()`で渡します。

```ts
if (navigator.gpu.wgslLanguageFeatures.has('immediate_address_space')) {
  pass.setPipeline(pipeline);
  pass.setImmediates(0, new Float32Array([1, 0.5, 0, 1]));
  pass.draw(3);
}
```

筆者の環境（Chrome 159）では、この方法で塗った画素を読み戻し、渡した色になることを確かめました。

ただし、TypeScript 7.1.2に付属する型定義には、`setImmediates()`がありません。そのままでは型エラーになるので、本書のサンプルでは使いませんでした。型定義に入るまでは、次のように自分で宣言を足せます。

```ts
declare global {
  interface GPURenderPassEncoder {
    setImmediates(rangeOffset: number, data: BufferSource): void;
  }
}
```

この宣言は、`import`か`export`のあるファイルに書きます。TypeScriptの更新で型定義に入ったら、消してください。

渡せる大きさは、`device.limits.maxImmediateSize`までです。行列をいくつも渡す用途には向きません。

## subgroups：同時に動く仲間と、値をやり取りする

GPUは、いくつかの呼び出しを、ひとまとめにして動かしています。このまとまりがサブグループです。`subgroupAdd()`などを使うと、共有メモリを通さずに、まとまりの中の合計などを求められます。Chromeでは、134から使えます。

```wgsl
enable subgroups;

@group(0) @binding(0) var<storage, read_write> values: array<f32>;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
  let sum = subgroupAdd(values[id.x]);
  values[id.x] = sum;
}
```

`requiredFeatures: ['subgroups']`が必要です。まとまりの大きさは、GPUによって違います。大きさを決めつけたコードは、ほかのGPUで誤った結果になります。

## shader-f16：16ビットの小数

`f16`型を使うと、メモリと計算の量を減らせることがあります。`requiredFeatures: ['shader-f16']`と、WGSLの`enable f16;`が必要です。表せる最大の値は65504で、有効な桁数もおよそ3桁です。位置の計算のように、桁数が必要なところには向きません。

## HDRキャンバス：1を超える明るさを表示する

第27章では、HDRの計算結果を、トーンマッピングで0から1に収めました。対応したモニターでは、1を超える明るさを、そのまま出せます。

```ts
context.configure({
  device,
  format: 'rgba16float',
  toneMapping: { mode: 'extended' },
});
```

`mode`の既定は`'standard'`で、1より明るい値は切り捨てられます。画面がHDRに対応しているかは、次のように調べられます。

```ts
const canShowHdr = window.matchMedia('(dynamic-range: high)').matches;
```

対応していない画面では、1を超える部分が失われます。HDR用と普通の画面用で、トーンマッピングの式を分けてください。筆者の環境では、この設定がChrome 159で受け付けられることだけを確かめました。HDRモニターでの見え方は、確かめていません。

## そのほかの機能

| 名前 | できること | 関係する章 |
|---|---|---|
| `texture-compression-bc`、`-etc2`、`-astc` | 圧縮したままのテクスチャを使い、メモリを減らす | 第13章、第33章 |
| `bgra8unorm-storage` | `bgra8unorm`に、コンピュートから直接書く | 第37章 |
| `float32-filterable` | 32ビット小数のテクスチャを、滑らかに読む | 第27章 |
| `indirect-first-instance` | 間接描画で、`firstInstance`に0以外を使う | 第41章 |
| `clip-distances` | 好きな平面で、形を切り取る | 第18章 |
| `dual-source-blending` | ブレンドに、2つの色を使う | 第16章 |
| `subgroup-size-control` | サブグループの大きさを指定する | 第34章 |

どれも、`adapter.features`を調べてから求めます。圧縮テクスチャは、PCではBC、スマートフォンではETC2かASTCが使えることが多く、1種類だけを用意すると、動かない環境が出ます。

## 新しい機能を使うか、決める手順

1. 仕様（[WebGPU](https://www.w3.org/TR/webgpu/)、[WGSL](https://www.w3.org/TR/WGSL/)）に載っているかを見る。載っていなければ、変わる可能性が高い
2. 対応状況のページで、利用者のブラウザーが対応しているかを見る
3. 使えないときの代わりの方法を、先に作る
4. 使えるときだけ、新しい方法に切り替える
5. 第42章の方法で測り、本当に速くなったかを確かめる

`chrome://flags`や起動時の引数で有効にする機能は、自分の環境での実験だけに使います。利用者に設定を求めないでください。

## 新しい情報の追い方

- **Chrome**：「What's New in WebGPU」の記事に、変更点が版ごとにまとまっています。
- **ほかのブラウザー**：実装状況のページと、各ブラウザーのリリースノートを見ます。
- **古い記事に注意**：2023年より前の記事には、変更される前の書き方が残っています。動かないときは、仕様とMDNを確かめてください。

## 参考資料

- [Implementation Status（GPU for the Web）](https://github.com/gpuweb/gpuweb/wiki/Implementation-Status)
- [Chrome for Developers：What's New in WebGPU](https://developer.chrome.com/docs/web-platform/webgpu/news)
- [What's New in WebGPU（Chrome 149-150）：Immediates](https://developer.chrome.com/blog/new-in-webgpu-149-150)
- [What's New in WebGPU（Chrome 134）：subgroups](https://developer.chrome.com/blog/new-in-webgpu-134)
- [What's New in WebGPU（Chrome 129）：HDR](https://developer.chrome.com/blog/new-in-webgpu-129)
- [MDN：GPUCanvasContext.configure()](https://developer.mozilla.org/docs/Web/API/GPUCanvasContext/configure)
- [WebGPU仕様：機能の一覧](https://www.w3.org/TR/webgpu/#feature-index)
- [WGSL仕様：言語機能](https://www.w3.org/TR/WGSL/#language-extensions-sec)
