# 第15章 sRGBとリニア色空間

## この章で作るもの

1つの画面を3つに分け、色の計算が正しいかどうかを目で確かめます。

- 左半分：風景の画像。「光の量」で明るさを変えられる
- 右上：赤から緑へ変わるグラデーション
- 右下：白と黒の細かい市松模様と、0.5の灰色

2つの選択欄で、色の変換の有無を切り替えます。組み合わせは4通りで、正しいものは1つだけです。暗すぎる絵と、白っぽい絵を見て、どちらの間違いかを見分けられるようになります。

## 前章からの続き

第13章と第14章では、画像の数値をそのまま計算に使いました。表示するだけなら問題ありませんが、混ぜたり、平均を取ったりすると、正しい明るさになりません。この章で原因を調べ、直します。**これ以降のすべての章で、この章の方法を使います。**

## 概念の説明

### 画像の数値は、光の量ではない

画像の数値は、0から255で表されます。128の灰色は、255の白の半分の光を出すのでしょうか。

違います。**約22%しか出しません。** 光の量をちょうど半分にする数値は、188です。

![画像の数値と光の量の関係を表す曲線。数値128は光の量の22%、光の量50%は数値188に当たる](images/15_srgb_curve.svg)

なぜ、比例させないのでしょうか。人の目は、暗い部分の違いには敏感で、明るい部分の違いには鈍感です。256段階しかないので、目が気付きやすい暗い部分に、多くの段階を割り当てています。

この割り当ての方法を定めた規格が**sRGB**です。ふつうの画像ファイル、CSSの色、モニターは、ほとんどがsRGBを前提にしています。

| 呼び方 | 意味 | 向いていること |
|---|---|---|
| sRGBの値 | 目の感じ方に合わせた数値 | 保存、表示 |
| **リニア**（linear）の値 | 光の量に比例した数値 | 計算 |

### 計算は、光の量で行う

2つの電球を点けると、光の量は足し算になります。半透明のガラスは、光の量に割合を掛けます。現実の光は、リニアの値で足し算や掛け算ができます。

sRGBの値のまま計算すると、おかしなことになります。白（255）と黒（0）を半分ずつ混ぜると、128になります。しかし、光の量で混ぜれば50%なので、正しくは188です。**sRGBの値のまま混ぜると、暗くなります。**

正しい手順は、次の3段階です。

```mermaid
flowchart LR
    A["画像（sRGB）"] -- "光の量に変える" --> B["シェーダーで計算<br>（リニア）"] -- "sRGBに戻す" --> C["画面（sRGB）"]
```

### 変換は、GPUに任せる

シェーダーに変換の式を書くこともできますが、GPUには専用の回路があります。使い方は、形式の名前に`-srgb`を付けるだけです。

- **`-srgb`のテクスチャを読む**と、sRGBからリニアに変換された値が届く
- **`-srgb`の書き込み先へ書く**と、リニアからsRGBに変換されて保存される

`linear`で混ぜるときも、変換してから混ぜてくれます。自分で式を書くと、混ぜた後に変換することになり、結果が変わります。

## 実装

### 段階1：変換の式を確かめる

GPUに任せるといっても、中身を知っておくと、問題を見つけやすくなります。

ファイル：`samples/ch15/color.ts`

```ts
// 画像に入っている数値（0〜1）を、光の量（0〜1）に変える
export function srgbToLinear(value: number): number {
  return value <= 0.04045 ? value / 12.92 : ((value + 0.055) / 1.055) ** 2.4;
}

// 光の量（0〜1）を、画像に入れる数値（0〜1）に変える
export function linearToSrgb(value: number): number {
  return value <= 0.0031308 ? value * 12.92 : 1.055 * value ** (1 / 2.4) - 0.055;
}
```

ほぼ2.2乗の曲線ですが、暗い部分だけは直線になっています。

ファイル：`tests/ch15-color.test.ts`

```ts
test('光の量が半分のとき、画像の数値は188になる', () => {
  expect(Math.round(linearToSrgb(0.5) * 255)).toBe(188);
});
```

CSSの色から、シェーダーへ渡す値を作るときにも、`srgbToLinear()`を使います。

### 段階2：画像を、2つの形式で用意する

ファイル：`samples/ch15/main.ts`

```ts
function createPicture(
  device: GPUDevice,
  bitmap: ImageBitmap,
  format: GPUTextureFormat,
): GPUTexture {
  const size = [bitmap.width, bitmap.height];
  const texture = device.createTexture({
    label: `画像（${format}）`,
    size,
    format,
    usage:
      GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST | GPUTextureUsage.RENDER_ATTACHMENT,
  });
  device.queue.copyExternalImageToTexture({ source: bitmap }, { texture }, size);
  return texture;
}
```

同じ画像から、`rgba8unorm-srgb`と`rgba8unorm`の2つを作ります。保存される数値は同じです。違うのは、**読むときに変換されるかどうか**だけです。

### 段階3：キャンバスの書き込み先を`-srgb`にする

キャンバスにも`-srgb`を付けたいのですが、次のように書くとエラーになります。

途中の段階：`samples/ch15/main.ts`（試したら元に戻す）

```ts
  context.configure({ device, format: 'bgra8unorm-srgb', alphaMode: 'opaque' });
```

`configure()`の`format`に指定できるのは、`bgra8unorm`、`rgba8unorm`、`rgba16float`だけと決まっています。

代わりに、**「あとで`-srgb`として見ることがある」と予告しておき、ビューを作るときに指定します**。

ファイル：`samples/ch15/main.ts`

```ts
  const viewFormat: GPUTextureFormat = format === 'bgra8unorm' ? 'bgra8unorm-srgb' : 'rgba8unorm-srgb';
  context.configure({ device, format, viewFormats: [viewFormat], alphaMode: 'opaque' });
```

| 項目 | 指定するもの | 間違えたとき |
|---|---|---|
| `viewFormats` | `format`と違う形式で見たいときの、形式の一覧 | 書かないと、`createView()`で検証エラーになる |

`viewFormats`に入れられるのは、`-srgb`の有無だけが違う形式です。

描くときに、ビューの形式を指定します。

ファイル：`samples/ch15/main.ts`

```ts
          view: context.getCurrentTexture().createView({
            label: 'キャンバスのビュー',
            format: output.format,
          }),
```

パイプラインの`targets`も、**ビューの形式に合わせます**。`configure()`の形式ではありません。

ファイル：`samples/ch15/main.ts`

```ts
  const createPipeline = (targetFormat: GPUTextureFormat): GPURenderPipeline =>
    device.createRenderPipeline({
      label: `色のパイプライン（${targetFormat}）`,
      layout: pipelineLayout,
      vertex: { module, entryPoint: 'vertexMain' },
      fragment: { module, entryPoint: 'fragmentMain', targets: [{ format: targetFormat }] },
    });
```

### 段階4：シェーダーは、計算だけを書く

ファイル：`samples/ch15/color.wgsl`

```wgsl
@fragment
fn fragmentMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let pixel = position.xy;
  let half = params.size * 0.5;

  // 左半分：画像に光の量を掛ける
  let uv = pixel / vec2f(half.x, params.size.y);
  let picture = textureSample(pictureTexture, pictureSampler, uv).rgb * params.light;

  // 右上：赤から緑へ混ぜる
  let gradient = mix(vec3f(1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0), (pixel.x - half.x) / half.x);

  // 右下：白と黒の細かい市松模様と、0.5の灰色を並べる
  let cell = vec2u(pixel);
  let checker = f32((cell.x + cell.y) % 2u);
  let gray = select(checker, 0.5, pixel.x > params.size.x * 0.75);

  let right = select(gradient, vec3f(gray), pixel.y > half.y);
  return vec4f(select(picture, right, pixel.x > half.x), 1.0);
}
```

変換の式は、どこにもありません。受け取る値も、返す値も、リニアとして計算しています。画面の切り替えで変わるのは形式だけで、**このシェーダーは4通りとも同じ**です。

右下では、`checker`が1画素ごとに0と1を繰り返します。目から離れて見ると、白と黒が混ざって、光の量が50%の灰色に見えます。その隣に、計算した0.5を並べました。両者が同じ明るさに見えれば、変換が正しいと分かります。モニターと目を使った、簡単な検査です。

### 段階5：4つの組み合わせを見比べる

| 画像の形式 | 書き込み先 | 画像の見え方 | 右下の灰色 | 状態 |
|---|---|---|---|---|
| `-srgb` | `-srgb` | 正しい | 市松模様と同じ明るさ | **正しい** |
| そのまま | `-srgb` | **白っぽい** | 同じ明るさ | 読むときの変換を忘れた |
| `-srgb` | そのまま | **暗い** | 市松模様より暗い | 書くときの変換を忘れた |
| そのまま | そのまま | 正しく見える | 市松模様より暗い | 計算が誤っている |

2番目は、sRGBの値を、もう一度sRGBに変換しています。**変換を2回かけると、白っぽくなります。**

3番目は、リニアの値をそのまま画面に出しています。**戻す変換を忘れると、暗くなります。** 影や黒い部分がつぶれて見えたら、まずこれを疑います。

やっかいなのは、4番目です。画像をそのまま表示するだけなら正しく見えるので、間違いに気付きません。第13章と第14章は、この状態でした。次の2つで、違いが現れます。

- 右上のグラデーション：中央が、くすんだ暗い色になります。正しい計算では、中央が明るい黄色になります。
- 「光の量」を0.5にしたとき：画像が、必要以上に暗くなります。

### 第13章と第14章を直すには

テクスチャの形式を`rgba8unorm-srgb`に変え、書き込み先のビューを`-srgb`にします。

第14章の`generateMipmaps()`は、書き換える必要がありません。`texture.format`からパイプラインを作っているので、読むときにリニアに変換し、平均を取り、書くときにsRGBへ戻すようになります。

### `-srgb`にしてはいけない画像

変換するのは、**色を表す画像だけ**です。第26章の法線マップや、第33章の粗さの画像は、色ではなく数値の並びです。`-srgb`で読むと、値が変わってしまいます。

## 動作確認

`http://localhost:5173/ch15/`を開き、次のことを確かめます。

1. 初めの状態で、右下の市松模様と灰色が、ほぼ同じ明るさに見える
2. 右上のグラデーションの中央が、明るい黄色になっている
3. 「画像の形式」だけを変えると、画像が白っぽくなる
4. 「書き込み先の形式」だけを変えると、画像が暗くなる

1番は、画面を少し離れて見るか、目を細めると分かりやすくなります。ブラウザーやWindowsの拡大は、この章のキャンバスには影響しません。ただし、画面の写真や、縮小した画像では、市松模様がつぶれて正しく比べられません。

## うまくいかないとき

### 画像が白っぽい

- **原因**：sRGBへの変換が2回かかっています。画像を`-srgb`なしの形式で読んでいるか、シェーダーの最後で`pow(color, 1/2.2)`のような計算をしています。
- **対処**：色の画像は`-srgb`の形式にし、シェーダーの変換の式を消します。

### 画像が暗い

- **原因**：書き込み先が`-srgb`になっていません。
- **対処**：`viewFormats`と、`createView()`の`format`を確かめます。

### `was not created with the texture view format ... in the list of compatible view formats`と表示される

- **原因**：`configure()`に`viewFormats`を書いていません。
- **対処**：段階3のように、使う形式を予告します。

### `Attachment state of [RenderPipeline ...] is not compatible`と表示される

- **原因**：パイプラインの`targets`が、`-srgb`の付かない形式のままです。
- **対処**：ビューと同じ`viewFormat`を渡します。

### `clearValue`の色が、CSSの色より明るい

- **原因**：`-srgb`の書き込み先では、`clearValue`もリニアの値として扱われ、変換されます。
- **対処**：CSSの色から作るときは、`srgbToLinear()`を通します。

## Windowsの裏側

Direct3Dでも、画面に使うスワップチェーンの形式に`-srgb`を付けられず、描画用のビューにだけ付ける、という決まりがあります。現在の表示方式（フリップモデル）の制約です。WebGPUの`viewFormats`が同じ形になっているのは、こうした土台の事情と合っています。

WindowsのHDR表示を有効にしたモニターでは、sRGBの画面を、さらに変換して表示します。見え方がモニターごとに違うのは、このためでもあります。

## まとめ

- 画像の数値は、光の量に比例していません。128は、白の約22%の光です。
- 計算は、光の量（リニア）で行います。
- `-srgb`の形式を使うと、読み書きのときにGPUが変換します。
- キャンバスは`viewFormats`で予告し、ビューで`-srgb`を指定します。
- 白っぽければ変換しすぎ、暗ければ変換し忘れです。

次の章では、正しい色の計算の上で、半透明の重なりを扱います。

## 練習問題

1. **基本**：グラデーションを、青から黄色に変えてください。4番目の組み合わせと、正しい組み合わせで、中央の色を比べてください。
2. **応用**：`-srgb`の書き込み先で、背景をCSSの`#336699`と同じ色にする`clearValue`を求めてください。
3. **発展**：第14章の床で、白（240, 240, 240）と青（40, 60, 110）の平均の赤の成分を、正しい方法と誤った方法で計算し、差を求めてください。

解答は[answers/15.md](answers/15.md)にあります。

## 参考資料

- [WebGPU仕様：GPUCanvasConfiguration](https://www.w3.org/TR/webgpu/#canvas-configuration)
- [WebGPU仕様：キャンバスで使える形式](https://www.w3.org/TR/webgpu/#supported-context-formats)
- [WebGPU仕様：テクスチャの形式](https://www.w3.org/TR/webgpu/#texture-formats)
- [GPUCanvasContext.configure()（MDN）](https://developer.mozilla.org/docs/Web/API/GPUCanvasContext/configure)
- [CSS Color 4：sRGBの変換の式](https://www.w3.org/TR/css-color-4/#color-conversion-code)
