# 第33章 glTFローダーを作る（2）材質

## この章で作るもの

台の上に、材質の見本を並べたモデルを表示します。金属と塗装が市松模様になった球、凹凸のあるレンガ、葉の形に切り抜いた板、色ガラスの球、光る輪の付いたランプです。どれも、1つのGLBファイルに入っています。

「粗さと金属度」を「逆に読む」にすると、**金色の部分が金属でなくなり、青い塗装が金属のように光ります**。

## 前章からの続き

第32章で、形と階層を読み込みました。この章では、材質を読み込みます。照らし方は、第31章のIBLをそのまま使います。新しい計算は、ほとんどありません。**これまでの部品に、ファイルの値をつなぐ**章です。

## 概念の説明

### 材質は、数とテクスチャの掛け算

glTFの材質は、第28章と同じ「色、金属度、粗さ」で表します。それぞれに、全体の値を決める**数**（factor）と、場所ごとの値を決める**テクスチャ**があり、掛け合わせて使います。

![材質の5枚のテクスチャと、色として読むか数値として読むかの区別の図](images/33_material.svg)

`metallicRoughnessTexture`は、1枚の画像に2つの値を入れています。**緑が粗さ、青が金属度**です。赤は使わないので、ここに周囲の隠れ具合（occlusion）を入れて、画像を1枚で済ませることもよくあります。

**周囲の隠れ具合**は、溝の奥のように、周りの光が届きにくい場所を暗くするための値です。アンビエントオクルージョン（AO）とも呼びます。第30章の解答で触れた、環境光の弱点を補います。

### 色空間は、仕様で決まっている

第26章で、色は`-srgb`で、数値は`-srgb`なしで読むと学びました。どちらなのかは、画像を見ても分かりません。glTFでは、**どの項目から参照されたか**で決まります。

- 色：`baseColorTexture`、`emissiveTexture`
- 数値：`metallicRoughnessTexture`、`normalTexture`、`occlusionTexture`

### 透明の3つの種類

| `alphaMode` | 意味 | 描き方 |
|---|---|---|
| `OPAQUE` | 不透明。アルファを無視する | 普通に描く |
| `MASK` | 境目の値より小さければ、穴を空ける | `discard`で捨てる。順序は気にしなくてよい |
| `BLEND` | 背景と混ぜる | 不透明なものの後に、遠い順に描く |

葉や金網には`MASK`が向いています。深度バッファーに正しく書き込まれるので、第16章のような並べ替えの問題が起きません。

## 実装

### 段階1：材質の値を読む

ファイル：`samples/ch33/gltf.ts`

```ts
// 省略された項目を、仕様で決められた既定値で埋める
function readMaterial(material: Material): MaterialData {
  const pbr = material.pbrMetallicRoughness ?? {};
  return {
    baseColor: pbr.baseColorFactor ?? [1, 1, 1, 1],
    metallic: pbr.metallicFactor ?? 1,
    roughness: pbr.roughnessFactor ?? 1,
    emissive: material.emissiveFactor ?? [0, 0, 0],
    normalScale: material.normalTexture?.scale ?? 1,
    occlusionStrength: material.occlusionTexture?.strength ?? 1,
    alphaMode: material.alphaMode ?? 'OPAQUE',
    alphaCutoff: material.alphaCutoff ?? 0.5,
    doubleSided: material.doubleSided ?? false,
    textures: {
      baseColor: pbr.baseColorTexture?.index,
      metallicRoughness: pbr.metallicRoughnessTexture?.index,
      normal: material.normalTexture?.index,
      occlusion: material.occlusionTexture?.index,
      emissive: material.emissiveTexture?.index,
    },
  };
}
```

省略された項目を、仕様の既定値で埋めます。描く側では、値があるかどうかを気にせずに済みます。

モデルは、第32章と同じように、コマンドで作りました。画像もプログラムで描いています。

```powershell
node tools/make-showcase.mjs
```

### 段階2：画像を取り出す

ファイル：`samples/ch33/material.ts`

```ts
// GLBの中の画像を取り出して、ブラウザーに展開してもらう
async function decodeImages(glb: Glb): Promise<ImageBitmap[]> {
  const images = (glb.json.images ?? []).map((image) => {
    if (image.bufferView === undefined) {
      throw new Error('対応しているのは、GLBの中に入った画像だけです。');
    }
    const view = pick(glb.json.bufferViews, image.bufferView, 'bufferViews');
    const start = glb.binary.byteOffset + (view.byteOffset ?? 0);
    const bytes = new Uint8Array(glb.binary.buffer, start, view.byteLength);
    const blob = new Blob([bytes], { type: image.mimeType ?? '' });
    return createImageBitmap(blob, { colorSpaceConversion: 'none', premultiplyAlpha: 'none' });
  });
  return Promise.all(images);
}
```

GLBの中の画像は、PNGやJPEGのファイルが、そのまま入っています。取り出して`Blob`にすれば、ブラウザーが展開してくれます。

`createImageBitmap()`の2つの指定が重要です。

| 項目 | 指定するもの | 間違えたとき |
|---|---|---|
| `colorSpaceConversion` | `'none'`。画像に付いた色の情報による変換をしない | 法線などの数値が、勝手に変えられることがある |
| `premultiplyAlpha` | `'none'`。色にアルファを掛けない | 透明な部分の色が失われ、切り抜きの縁が黒くなる（第16章） |

### 段階3：色か数値かで、形式を選ぶ

ファイル：`samples/ch33/material.ts`

```ts
  // 同じ画像でも、色として読むか数値として読むかで、別のテクスチャにする
  const cache = new Map<string, GPUTextureView>();
  const loadTexture = (index: number | undefined, isColor: boolean): GPUTextureView | undefined => {
    if (index === undefined) {
      return undefined;
    }
    const { source } = pick(glb.json.textures, index, 'textures');
    const image = pick(images, source ?? 0, 'images');
    const key = `${source} ${isColor}`;
    const saved = cache.get(key);
    if (saved) {
      return saved;
    }
    const size = [image.width, image.height];
    const texture = device.createTexture({
      label: `画像${source}（${isColor ? '色' : '数値'}）`,
      size,
      format: isColor ? 'rgba8unorm-srgb' : 'rgba8unorm',
      mipLevelCount: countMipLevels(image.width, image.height),
      usage:
        GPUTextureUsage.TEXTURE_BINDING |
        GPUTextureUsage.COPY_DST |
        GPUTextureUsage.RENDER_ATTACHMENT,
    });
    device.queue.copyExternalImageToTexture({ source: image }, { texture }, size);
    generateMipmaps(device, texture);
    const view = texture.createView({ label: `画像${source}のビュー` });
    cache.set(key, view);
    return view;
  };
```

同じ画像が、複数の材質で使われることがあります。一度作ったものは覚えておき、使い回します。

### 段階4：ないものは、1画素のテクスチャで補う

ファイル：`samples/ch33/material.ts`

```ts
  // テクスチャのない項目には、1画素のテクスチャを渡す
  const createPixel = (label: string, color: number[]): GPUTextureView => {
    const texture = device.createTexture({
      label,
      size: [1, 1],
      format: 'rgba8unorm',
      usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST,
    });
    device.queue.writeTexture({ texture }, new Uint8Array(color), { bytesPerRow: 4 }, [1, 1]);
    return texture.createView({ label: `${label}のビュー` });
  };
  const white = createPixel('白い1画素', [255, 255, 255, 255]);
  const flat = createPixel('平らな法線の1画素', [128, 128, 255, 255]);
```

材質によって、テクスチャがあるものと、ないものがあります。その組み合わせごとにシェーダーを分けると、数が増えて大変です。

そこで、ない項目には、**掛けても結果が変わらない、1画素のテクスチャ**を渡します。白（1.0）を掛けても値は変わりません。法線なら、傾いていないことを表す`(128, 128, 255)`です。シェーダーは1つで済みます。

### 段階5：シェーダーで組み合わせる

ファイル：`samples/ch33/model.wgsl`

```wgsl
@fragment
fn modelFragment(input: ModelInput) -> @location(0) vec4f {
  let baseColor = textureSample(baseColorMap, materialSampler, input.uv) * factors.baseColor;
  let packed = textureSample(metallicRoughnessMap, materialSampler, input.uv);
  let occlusion = textureSample(occlusionMap, materialSampler, input.uv).r;
  let emissive = textureSample(emissiveMap, materialSampler, input.uv).rgb * factors.emissive;
  var n = readNormal(input);
  if (baseColor.a < factors.alphaCutoff) {
    discard;
  }

  // 緑が粗さ、青が金属度
  var roughness = packed.g * factors.roughness;
  var metallic = packed.b * factors.metallic;
  if (scene.swapChannels > 0.5) {
    roughness = packed.b * factors.roughness;
    metallic = packed.g * factors.metallic;
  }
  n = select(-n, n, input.isFront);
  let v = normalize(scene.cameraPosition - input.worldPosition);
  let light = environmentLight(baseColor.rgb, metallic, clamp(roughness, 0.03, 1.0), n, v);
  let color = light * mix(1.0, occlusion, factors.occlusionStrength) + emissive * 3.0;
  return vec4f(color, baseColor.a);
}
```

- アルファが境目より小さければ、`discard`で捨てます。`MASK`でない材質では、境目を0にしているので、捨てられる画素はありません。
- `@builtin(front_facing)`は、表を向いていれば`true`です。葉は両面を描くので、裏から見たときは、法線を反対に向けます。
- テクスチャは、`discard`より前に、すべて読んでいます。`textureSample()`は、隣の画素との差を使うので、画素によって通る道が違う場所では使えないためです。
- ランプの光は、3倍にしています。第39章のブルームで、光がにじむようになります。

法線の読み方は、第26章とほぼ同じです。接線を持たないモデルも多いので、その場合は計算で補います。

ファイル：`samples/ch33/model.wgsl`

```wgsl
// 法線マップを読む。モデルに接線がなければ、隣の画素との差から接線を求める
fn readNormal(input: ModelInput) -> vec3f {
  let n = normalize(input.normal);
  let dx = dpdx(input.worldPosition);
  let dy = dpdy(input.worldPosition);
  let du = dpdx(input.uv);
  let dv = dpdy(input.uv);
  var local = textureSample(normalMap, materialSampler, input.uv).xyz * 2.0 - 1.0;
  local = vec3f(local.xy * factors.normalScale, local.z);

  var along = input.tangent.xyz;
  var side = input.tangent.w;
  if (dot(along, along) < 0.000001) {
    let area = du.x * dv.y - dv.x * du.y;
    along = (dx * dv.y - dy * du.y) * sign(area);
    side = -sign(area) * sign(dot(cross(dx, dy), n));
  }
  let flatPart = along - n * dot(n, along);
  if (dot(flatPart, flatPart) < 0.00000000001) {
    return n;
  }
  let t = normalize(flatPart);
  let b = cross(n, t) * side;
  return normalize(t * local.x + b * local.y + n * local.z);
}
```

`dpdx()`と`dpdy()`は、**隣の画素との値の差**を返す関数です。横に1画素進んだとき、位置とテクスチャ座標がどれだけ変わるかが分かれば、テクスチャの右がどちらを向いているかを逆算できます。

### 段階6：種類に合わせて、パイプラインを選ぶ

ファイル：`samples/ch33/main.ts`

```ts
  // 透明かどうかと、両面を描くかどうかで、4つのパイプラインを用意する
  const createPipeline = (isTransparent: boolean, doubleSided: boolean): GPURenderPipeline =>
    device.createRenderPipeline({
      label: `モデルのパイプライン（透明：${isTransparent}、両面：${doubleSided}）`,
      layout: modelLayout,
      vertex: { module, entryPoint: 'modelVertex', buffers: [vertexLayout] },
      fragment: {
        module,
        entryPoint: 'modelFragment',
        targets: [
          {
            format: hdrFormat,
            blend: isTransparent
              ? {
                  color: { srcFactor: 'src-alpha', dstFactor: 'one-minus-src-alpha' },
                  alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha' },
                }
              : undefined,
          },
        ],
      },
      primitive: { topology: 'triangle-list', cullMode: doubleSided ? 'none' : 'back' },
      depthStencil: {
        format: depthFormat,
        depthWriteEnabled: !isTransparent,
        depthCompare: 'less',
      },
      multisample: { count: 4 },
    });
  const pipelines = {
    solid: { single: createPipeline(false, false), double: createPipeline(false, true) },
    transparent: { single: createPipeline(true, false), double: createPipeline(true, true) },
  };
```

| 材質 | `cullMode` | ブレンド | 深度の書き込み |
|---|---|---|---|
| 不透明、切り抜き | 片面なら`'back'`、両面なら`'none'` | なし | する |
| 透明 | 同上 | あり（第16章） | **しない** |

透明なものが深度を書き込むと、後ろにある別の透明なものが描かれなくなります。

ファイル：`samples/ch33/main.ts`

```ts
    for (const item of solid) {
      draw(item, 'solid');
    }
    pass.setPipeline(backgroundPipeline);
    const first = materials[0];
    if (first) {
      pass.setBindGroup(1, first.bindGroup);
      pass.draw(3);
    }
    // 透明なものは、カメラから遠い順に描く
    const distance = (item: (typeof items)[number]): number =>
      vec3.distance(item.center, camera.position);
    for (const item of transparent.toSorted((a, b) => distance(b) - distance(a))) {
      draw(item, 'transparent');
    }
    pass.end();
```

描く順序は、不透明なもの、背景、透明なもの（遠い順）です。

### 段階7：わざとチャンネルを取り違える

「逆に読む」にします。金色の部分は、つや消しの塗料のようになります。青い塗装は、金属のように暗くなり、景色を映します。

粗さと金属度は、どちらも0から1の数なので、取り違えてもエラーになりません。**「金属らしくない」「つるつるしすぎる」**と感じたら、まずチャンネルを疑ってください。

## 動作確認

`http://localhost:5173/ch33/`を開き、次のことを確かめます。

1. 市松の球の、金色の部分が金属に、青い部分が塗料に見える
2. レンガの目地に、凹凸が見える
3. 葉は、裏から見ても表示される
4. ガラスの向こうに、葉と台が透けて見える
5. 「逆に読む」にすると、市松の球の見え方が変わる

```powershell
npm test
```

## うまくいかないとき

### 全体が、白っぽいか、暗すぎる

- **原因**：基本の色を、`-srgb`なしで読んでいます。または、数値のテクスチャを`-srgb`で読んでいます。
- **対処**：上の表のとおりに、形式を選びます。

### 切り抜いた葉の縁に、黒い線が出る

- **原因**：`premultiplyAlpha`が`'none'`でないか、ミップマップを作るときに、透明な部分の色が混ざっています。
- **対処**：画像の透明な部分にも、葉の色を塗っておきます。この章のモデルは、そのように作ってあります。

### 遠くから見ると、葉が細くなる

- **原因**：ミップマップでアルファが平均され、境目の値を下回る画素が増えます。
- **対処**：境目の値を小さくするか、アルファの縮小方法を工夫します。

### 両面のはずの板が、裏から見えない

- **原因**：`doubleSided`を見ずに、いつも`cullMode: 'back'`にしています。
- **対処**：材質に合わせてパイプラインを選びます。

### 透明なものの前後が、角度によって入れ替わる

- **原因**：物体の**中心**の距離で並べ替えているためです。大きな物体や、食い込んだ物体では、正しい順序になりません。
- **対処**：第16章と同じ限界です。モデルを小さく分けるか、`MASK`で済ませます。

## まとめ

- 材質は、全体の数と、場所ごとのテクスチャの掛け算です。
- 粗さは緑、金属度は青に入っています。
- 色と数値のどちらで読むかは、参照する項目で決まります。
- ない項目は、結果の変わらない1画素のテクスチャで補います。
- 切り抜きは`discard`、半透明は並べ替えとブレンドで描きます。

これで第6部は終わりです。第7部では、絵を描く以外の計算を、GPUにさせます。

## 練習問題

1. **基本**：ガラスの色を、コードから変えてください。
2. **応用**：`textureSample()`で読んだ粗さを、そのまま灰色で表示して、材質の中身を確かめられるようにしてください。
3. **発展**：法線マップを使わない材質でも、`readNormal()`の計算をしています。無駄を省くには、どのような方法がありますか。

解答は[answers/33.md](answers/33.md)にあります。

## 参考資料

- [glTF 2.0仕様：金属度と粗さの材質](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#metallic-roughness-material)
- [glTF 2.0仕様：アルファの扱い](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#alpha-coverage)
- [glTF 2.0仕様：画像](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#images)
- [createImageBitmap()（MDN）](https://developer.mozilla.org/docs/Web/API/Window/createImageBitmap)
- [WGSL仕様：front_facing](https://www.w3.org/TR/WGSL/#front-facing-builtin-value)
