# 第22章 MSAA

## この章で作るもの

細い棒を、時計の文字盤のように12本、放射状に並べて回します。

「MSAAを使う」を外すと、棒の縁がギザギザになり、細い部分が途切れます。チェックを入れると、縁が滑らかになります。「画素の大きさ」を6倍にすると、1画素ずつの色の違いを、目で確かめられます。

**第5章から残していた「斜めの辺のギザギザ」を、この章で直します。**

## 前章からの続き

第5章で、斜めの辺が階段状になるのを見ました。画素は「塗る」か「塗らない」かの2通りしかないためです。第13章の床のちらつきも、同じ仲間の問題でした。そちらはミップマップで直しましたが、物体の縁には効きません。

## 概念の説明

### 画素の中を、何か所か調べる

第5章では、画素の中心が三角形の内側にあるかどうかだけで、塗るかどうかを決めていました。画素の半分が覆われていても、中心が外なら塗られません。

本当は、半分覆われた画素には、半分だけ混ざった色を塗りたいところです。そこで、**1つの画素の中で、複数の点を調べます**。この点を**サンプル**（sample）と呼びます。4つのうち2つが内側なら、覆われた割合は約50%です。

![1画素を中心の1点で判断する場合と、4つの点で判断して平均する場合を比べた図](images/22_samples.svg)

サンプルごとの色を記録しておき、最後に平均して1画素の色にします。この平均の処理を**解決**（resolve）と呼びます。

この方法が**MSAA**（multisample anti-aliasing）です。

### 4倍の計算をするわけではない

画面を縦横2倍の大きさで描いて縮めても、似た結果になります。しかし、フラグメントシェーダーの計算も4倍になります。

MSAAでは、**フラグメントシェーダーは、1つの三角形につき、画素ごとに1回だけ**動きます。その色を、覆われたサンプルにだけ書きます。三角形の内側なら、4つとも同じ色です。計算が増えるのは、三角形の縁の画素だけです。

その代わり、色と深度は、4サンプル分を保存しなければなりません。**メモリーは4倍**必要です。

### 直せるもの、直せないもの

| 原因 | MSAA | 別の対処 |
|---|---|---|
| 三角形の縁のギザギザ | 直る | |
| テクスチャの細かい模様のちらつき | 直らない | ミップマップ（第14章） |
| `if`や`discard`で作った、面の中の境目 | 直らない | `smoothstep`などで滑らかにする（第6章の練習問題） |
| 強い反射の、小さな光の点のちらつき | 直らない | 別の方法が必要 |

画素の中で計算が1回だけなので、面の中の模様には効かない、と考えると覚えやすくなります。

## 実装

### 段階1：4サンプルの書き込み先を作る

キャンバスのテクスチャは、1画素に1サンプルです。別に、4サンプルのテクスチャを用意します。

ファイル：`samples/ch22/main.ts`

```ts
type Targets = { width: number; height: number; sampleCount: number; color?: GPUTexture; depth: GPUTexture };

function createTargets(
  device: GPUDevice,
  width: number,
  height: number,
  sampleCount: number,
  format: GPUTextureFormat,
): Targets {
  const depth = device.createTexture({
    label: `深度バッファー（${sampleCount}サンプル）`,
    size: [width, height],
    sampleCount,
    format: depthFormat,
    usage: GPUTextureUsage.RENDER_ATTACHMENT,
  });
  if (sampleCount === 1) {
    return { width, height, sampleCount, depth };
  }
  const color = device.createTexture({
    label: `色の書き込み先（${sampleCount}サンプル）`,
    size: [width, height],
    sampleCount,
    format,
    usage: GPUTextureUsage.RENDER_ATTACHMENT,
  });
  return { width, height, sampleCount, color, depth };
```

| 項目 | 指定するもの | 間違えたとき |
|---|---|---|
| `sampleCount` | 1画素あたりのサンプルの数。**1か4**だけ | 2や8は検証エラーになる |
| `format` | 解決する先のビューと同じ形式 | 違うと検証エラーになる |
| `usage` | `RENDER_ATTACHMENT` | サンプルが4つのテクスチャには必ず必要 |

**深度バッファーも、同じサンプルの数で作ります。** 縁では、サンプルごとに、手前の物体が違うことがあるからです。

チェックボックスやウィンドウの大きさが変わったら、古いものを片付けて作り直します。

ファイル：`samples/ch22/main.ts`

```ts
    const sampleCount = msaaInput.checked ? 4 : 1;
    if (
      !targets ||
      targets.width !== width ||
      targets.height !== height ||
      targets.sampleCount !== sampleCount
    ) {
      targets?.color?.destroy();
      targets?.depth.destroy();
      targets = createTargets(device, width, height, sampleCount, viewFormat);
```

### 段階2：パイプラインに、サンプルの数を書く

ファイル：`samples/ch22/main.ts`

```ts
      multisample: { count: sampleCount },
```

`multisample.count`は、レンダーパスの書き込み先と同じ数にします。既定値は1です。

数はパイプラインの一部なので、切り替えるには、2つのパイプラインが必要です。

ファイル：`samples/ch22/main.ts`

```ts
  const singlePipeline = createPipeline(1);
  const multiPipeline = createPipeline(4);
```

### 段階3：解決する先を指定する

レンダーパスの色の書き込み先に、`resolveTarget`を加えます。

ファイル：`samples/ch22/main.ts`

```ts
    const colorAttachment: GPURenderPassColorAttachment = targets.color
      ? {
          view: targets.color.createView({ label: '4サンプルのビュー' }),
          resolveTarget: canvasView,
          loadOp: 'clear',
          clearValue: { r: 0.01, g: 0.01, b: 0.02, a: 1 },
          storeOp: 'discard',
        }
      : {
          view: canvasView,
          loadOp: 'clear',
          clearValue: { r: 0.01, g: 0.01, b: 0.02, a: 1 },
          storeOp: 'store',
        };
```

| 項目 | 指定するもの | 間違えたとき |
|---|---|---|
| `view` | 描く先。4サンプルのテクスチャ | キャンバスを渡すと、パイプラインの数と合わず検証エラーになる |
| `resolveTarget` | 平均した結果を書く先。1サンプルのテクスチャ | 書かないと、キャンバスには何も出ない |
| `storeOp` | 4サンプルのほうを残すか | 平均した後は不要なので、`'discard'`にする |

平均の計算は、パスが終わるときにGPUが自動で行います。シェーダーは、1行も変わりません。

書き込み先が`-srgb`の形式なので、平均は光の量で行われます。第15章の設定が、ここでも効いています。

### 段階4：画素を大きくして見る

「画素の大きさ」を6倍にします。キャンバスの描画バッファーを6分の1にし、CSSの`image-rendering: pixelated`で、ぼかさずに引き伸ばして表示しています。

- MSAAなし：縁の画素は、棒の色か、背景の色のどちらかです。細い棒は、ところどころで途切れます。
- MSAAあり：縁に、中間の色の画素が並びます。

4つのサンプルでは、割合は0%、25%、50%、75%、100%の5段階しかありません。それでも、普通の大きさで見ると、十分に滑らかに見えます。

## 動作確認

`http://localhost:5173/ch22/`を開き、次のことを確かめます。

1. 12本の棒が、縁の滑らかな状態で回る
2. 「MSAAを使う」を外すと、縁がギザギザになる
3. 「6倍」にすると、縁の画素の色の違いが分かる

第5章のサンプルにも、同じ変更を加えられます。練習問題1で試してください。

## うまくいかないとき

### `Attachment state of [RenderPipeline ...] is not compatible with [RenderPassEncoder ...]`と表示される

- **原因**：パイプラインの`multisample.count`と、書き込み先の`sampleCount`が違います。色と深度の片方だけを変えたときにも起こります。
- **対処**：色、深度、パイプラインの3つをそろえます。

### `The resolve target ... does not match the color attachment`と表示される

- **原因**：`resolveTarget`に、形式の違うビューを渡しています。多くは、`-srgb`の付け忘れです。
- **対処**：4サンプルのテクスチャの`format`と、`resolveTarget`のビューの形式を、同じ`viewFormat`にします。

### 画面が真っ黒になる

- **原因**：`resolveTarget`を書いていません。描画は成功していますが、結果がキャンバスに届いていません。
- **対処**：キャンバスのビューを`resolveTarget`に渡します。

### 棒の面の中の模様は、ギザギザのまま

- **原因**：MSAAは、三角形の縁にしか効きません。
- **対処**：上の表の、別の対処を使います。

## Windowsの裏側

Direct3D 12では、テクスチャの`SampleDesc.Count`と、パイプラインの`SampleDesc`に当たります。解決は`ResolveSubresource`、またはレンダーパスの終わりの処理で行います。

Direct3D 12では2や8も使えるGPUがありますが、WebGPUが1と4だけにしているのは、どのGPUでも使える数だからです。

現在のゲームでは、MSAAの代わりに、前のフレームの情報を使うTAAという方法もよく使われます。面の中のちらつきにも効きますが、動くものの跡が残りやすいという弱点があります。本書では扱いません。

## まとめ

- MSAAは、1画素の中の4点を調べ、縁の色を平均します。
- フラグメントシェーダーの計算は、ほとんど増えません。メモリーは4倍必要です。
- 色、深度、パイプラインのサンプルの数をそろえます。
- `resolveTarget`に、平均した結果を書く先を指定します。
- 面の中の模様には効きません。

これで第4部は終わりです。立体を、自由な視点から、たくさん、滑らかに描けるようになりました。ただし、どの面も同じ明るさで、形が分かりにくいままです。第5部では、光を当てます。

## 練習問題

1. **基本**：第5章のサンプルに、MSAAを加えてください。深度バッファーは必要ですか。
2. **応用**：幅1920、高さ1080の画面で、色（4バイト）と深度（4バイト）に4サンプルを使うと、何MiBのメモリーが必要ですか。
3. **発展**：パイプラインの`multisample`に`alphaToCoverageEnabled: true`を加えると、フラグメントシェーダーの返すアルファが、塗るサンプルの数に変わります。アルファを0.5にして、ブレンドなしで半透明のように見えることを確かめてください。

解答は[answers/22.md](answers/22.md)にあります。

## 参考資料

- [WebGPU仕様：マルチサンプルの設定](https://www.w3.org/TR/webgpu/#multisample-state)
- [WebGPU仕様：色の書き込み先](https://www.w3.org/TR/webgpu/#color-attachments)
- [WebGPU仕様：サンプルのマスク](https://www.w3.org/TR/webgpu/#sample-masking)
- [GPUDevice.createTexture()（MDN）](https://developer.mozilla.org/docs/Web/API/GPUDevice/createTexture)
- [image-rendering（MDN）](https://developer.mozilla.org/docs/Web/CSS/image-rendering)
