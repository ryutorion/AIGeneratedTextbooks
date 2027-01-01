# 第27章 HDRとトーンマッピング

## この章で作るもの

第25章の部屋を、白飛びを抑えて描きます。光の強さをそのままにして、明るい場所の色の違いも、暗い場所の様子も見えるようになります。

「露出」のスライダーで、カメラのように全体の明るさを調整できます。「収め方」を「切り捨て」にすると、第25章の状態に戻ります。

## 前章からの続き

第25章では、光を足した結果が1を超え、白く飛びました。**その問題を、この章で直します。** 部屋と光のデータ、部屋を描くシェーダーは、第25章と同じものです。1行も変えません。

## 概念の説明

### 2つの問題を分ける

白飛びの原因は、次の2つが同時に起きていたことです。

1. 計算した結果を、**1までしか入らない場所**に書いていた
2. モニターが出せる明るさにも、上限がある

2番目は、変えられません。しかし、1番目は変えられます。まず、1を超える値をそのまま保存し、その後で、モニターの範囲に**収める方法を選びます**。

```mermaid
flowchart LR
    A["部屋を描く"] --> B["浮動小数点の<br>テクスチャ<br>0から数万まで"] --> C["露出を掛け、<br>1以下に収める"] --> D["キャンバス<br>0から1まで"]
```

1を超える広い範囲の明るさを扱うことを、**HDR**（high dynamic range）と呼びます。

ここでのHDRは、計算の途中の話です。HDR対応のモニターに、明るい光をそのまま出す機能とは別です。

### 浮動小数点のテクスチャ

`rgba16float`は、1つの成分を16ビットの小数で持つ形式です。最大で約65,504まで入ります。1画素は8バイトで、`rgba8unorm`の2倍です。

### 露出

カメラは、明るい屋外ではシャッターを短く、暗い室内では長く開けて、全体の明るさを調整します。同じことを、掛け算で行います。これを**露出**（exposure）と呼びます。

写真では、明るさを2倍、4倍、8倍と変える単位がよく使われます。この章のスライダーも、1増やすと2倍になります。

### トーンマッピング

露出を掛けても、1を超える場所は残ります。明るい値ほど強く縮めて、1以下に収める処理を、**トーンマッピング**（tone mapping）と呼びます。

![切り捨てとReinhardの、入力と出力の関係を示したグラフ](images/27_curve.svg)

いちばん単純な式が、2002年にReinhardらが発表した方式から取った、次の式です。**Reinhard**と呼ばれます。

```text
出力 = 入力 / (1 + 入力)
```

入力が0.1なら約0.09で、ほとんど変わりません。1なら0.5、9なら0.9です。どんなに大きくても、1を超えません。

ただし、どれだけ明るくても1に届かないので、全体が少し眠い絵になります。「この明るさを、ちょうど白にする」という上限を加えた式もあります。この章では、両方を試せます。

## 実装

### 段階1：書き込み先を浮動小数点にする

変えるのは、部屋を描くパイプラインの`format`と、書き込み先です。

ファイル：`samples/ch27/main.ts`

```ts
const hdrFormat: GPUTextureFormat = 'rgba16float';
```

ファイル：`samples/ch27/main.ts`

```ts
  const attachment = GPUTextureUsage.RENDER_ATTACHMENT;
  const readable = attachment | GPUTextureUsage.TEXTURE_BINDING;
  const getColor = createSizedTexture(device, '4サンプルの色', hdrFormat, attachment, 4);
  const getDepth = createSizedTexture(device, '深度バッファー', 'depth24plus', attachment, 4);
  const getHdr = createSizedTexture(device, 'HDRの色', hdrFormat, readable);
```

4サンプルの`rgba16float`から、1サンプルの`rgba16float`へ解決します（第22章）。解決する先は、次のパスで読むので、`TEXTURE_BINDING`の用途も必要です。

パイプラインの`targets`の`format`を変え忘れると、第19章や第22章と同じ「互換性がない」という検証エラーになります。

### 段階2：画面全体を覆う三角形を描く

2つ目のパスでは、キャンバスのすべての画素を1回ずつ処理します。そのために、画面全体を覆う形を描きます。

ファイル：`samples/ch27/tone.wgsl`

```wgsl
// 頂点バッファーなしで、画面全体を覆う1つの三角形を作る
@vertex
fn fullscreenVertex(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let x = f32((index << 1u) & 2u);
  let y = f32(index & 2u);
  return vec4f(x * 2.0 - 1.0, 1.0 - y * 2.0, 0.0, 1.0);
}
```

第14章のミップマップと同じ方法です。四角形を2つの三角形で作らないのは、対角線の上の画素が2回処理されるのを避けるためです。頂点バッファーもいりません。

このパスでは、深度テストは不要です。パイプラインに`depthStencil`を書かず、レンダーパスにも深度バッファーを渡しません。

### 段階3：1画素ずつ読んで、収める

ファイル：`samples/ch27/tone.wgsl`

```wgsl
const whitePoint = 8.0;

fn toneMap(color: vec3f) -> vec3f {
  switch tone.method {
    case 1u: {
      return color / (1.0 + color);
    }
    case 2u: {
      return color * (1.0 + color / (whitePoint * whitePoint)) / (1.0 + color);
    }
    default: {
      return color;
    }
  }
}

@fragment
fn toneFragment(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let hdr = textureLoad(hdrTexture, vec2u(position.xy), 0).rgb;
  return vec4f(toneMap(hdr * tone.exposure), 1.0);
```

`textureLoad()`は、テクスチャの**画素の番号**を指定して、そのままの値を読む関数です。サンプラーを使わないので、補間もされません。キャンバスとHDRのテクスチャは同じ大きさなので、フラグメントの位置をそのまま番号にできます。

3番目の引数は、ミップマップの段です。

書き込み先は`-srgb`のビューなので、sRGBへの変換はGPUが行います。トーンマッピングは、**リニアの値に対して**行い、最後にsRGBへ変換します。順序を逆にすると、色が崩れます。

### 段階4：テクスチャが変わったら、バインドグループも作り直す

ファイル：`samples/ch27/main.ts`

```ts
    // HDRのテクスチャが作り直されたら、バインドグループも作り直す
    const currentHdr = getHdr(width, height);
    if (currentHdr !== hdrTexture || !toneGroup) {
      hdrTexture = currentHdr;
      toneGroup = device.createBindGroup({
        label: 'トーンマッピングのバインドグループ',
        layout: tonePipeline.getBindGroupLayout(0),
        entries: [
          { binding: 0, resource: { buffer: toneBuffer } },
          { binding: 1, resource: currentHdr.createView({ label: 'HDRを読むビュー' }) },
        ],
      });
```

バインドグループは、**特定のテクスチャ**を指しています。ウィンドウの大きさが変わり、テクスチャを作り直したら、古いバインドグループは使えません。

毎フレーム作り直しても動きますが、変わったときだけにすると、無駄がありません。

### 段階5：比べる

「収め方」を切り替えます。

- **切り捨て**：第25章と同じように、床が白く飛びます。露出を下げると、色が見えてきます。**情報は失われておらず、見せ方だけの問題だった**ことが分かります。
- **Reinhard**：白飛びがなくなり、色が見えます。全体に、コントラストが弱くなります。
- **白の上限あり**：明るい所が、もう少しはっきりします。

どれが正解ということはありません。作りたい絵に合わせて選びます。映画やゲームでは、フィルムの特性に似せた、より複雑な曲線（ACESやAgXと呼ばれる方式など）も使われます。

## 動作確認

`http://localhost:5173/ch27/`を開き、次のことを確かめます。

1. 光の数と強さを上げても、色が分かる
2. 露出を変えると、全体の明るさが変わる
3. 「切り捨て」で白く飛んでいる場所も、露出を下げると色が見える
4. ウィンドウの大きさを変えても、正しく表示される

## うまくいかないとき

### `Destroyed texture [Texture "HDRの色"] used in a submit.`と表示される

- **原因**：ウィンドウの大きさを変えた後、片付けた古いテクスチャを、バインドグループが指しています。
- **対処**：段階4のように、バインドグループも作り直します。

### 1を超える値が、やはり切り捨てられる

- **原因**：4サンプルのテクスチャか、解決する先のどちらかが、`rgba8unorm`のままです。
- **対処**：両方を`rgba16float`にします。形式が違えば検証エラーになるので、エラーの表示も確かめます。

### 全体が、白っぽく眠い絵になる

- **原因1**：sRGBへの変換を2回行っています。シェーダーで`pow(color, 1/2.2)`を掛け、さらに`-srgb`のビューに書いています。
- **原因2**：Reinhardの性質です。
- **対処**：変換は1回だけにします。それでも気になるなら、露出を調整するか、別の曲線を使います。

### とても明るい物体の縁が、ギザギザになる

- **原因**：MSAAの平均を、トーンマッピングの**前**に行っているためです。明るさ100と0の平均は50で、収めるとどちらもほぼ白になり、中間の色が出ません。
- **対処**：本書では、このままにします。気になる場合は、解決の前に値を縮めておく方法があります。

## Windowsの裏側

Windowsの「HDRを使用する」設定をオンにしても、この章のサンプルの明るさは、1が上限のままです。キャンバスを`rgba16float`にし、`configure()`の`toneMapping`に`{ mode: 'extended' }`を指定すると、対応したモニターに、1を超える明るさを出せます。付録Fで紹介します。

## まとめ

- `rgba16float`に描けば、1を超える明るさを保存できます。
- 露出は、全体に掛ける倍率です。
- トーンマッピングは、明るい値ほど強く縮めて、1以下に収めます。
- テクスチャを作り直したら、それを指すバインドグループも作り直します。
- トーンマッピングは、sRGBへの変換の前に行います。

次の章からは、いつもこの方法で描きます。第28章では、材質を、物理の法則に近い形で表します。

## 練習問題

1. **基本**：Reinhardで、入力が3、15のときの出力を計算してください。
2. **応用**：画面の左半分を「切り捨て」、右半分を選んだ方法にして、並べて比べてください。
3. **発展**：Reinhardを、色の成分ごとではなく、明るさ（輝度）に対して計算してください。明るい赤い光の見え方は、どう変わりますか。

解答は[answers/27.md](answers/27.md)にあります。

## 参考資料

- [WGSL仕様：textureLoad](https://www.w3.org/TR/WGSL/#textureload)
- [WebGPU仕様：テクスチャ形式の機能](https://www.w3.org/TR/webgpu/#texture-format-caps)
- [GPUCanvasContext.configure()（MDN）](https://developer.mozilla.org/docs/Web/API/GPUCanvasContext/configure)
