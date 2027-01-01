# 第28章 PBR

## この章で作るもの

7×7個の球を並べます。右へ行くほど粗く、上へ行くほど金属になります。1つの式に、**粗さ**と**金属度**という2つの数を入れるだけで、つるつるのプラスチックから、つや消しの金属まで表せることが分かります。

「拡散と鏡面」を「単純に足す」にすると、**金属が、光を受けた以上に返す、不自然な明るさになります**。

この章の終わりでも、左上の滑らかな金属は、ほとんど真っ黒です。映り込む景色がないためです。**第30章と第31章で直します。**

## 前章からの続き

第24章のBlinn-Phongモデルでは、ハイライトの鋭さと強さを、見た目で決めていました。そのままでは、明るい部屋に合わせた材質が、暗い部屋ではおかしく見えます。この章では、物理の法則に近い決まりを使います。この考え方を**PBR**（physically based rendering、物理ベースレンダリング）と呼びます。

描いた後の処理は、第27章と同じです。手順を`hdr.ts`にまとめました。

ファイル：`samples/ch28/hdr.ts`

```ts
import { createBuffer, createSizedTexture } from './gpu';
import code from './tone.wgsl?raw';

export const hdrFormat: GPUTextureFormat = 'rgba16float';
export const depthFormat: GPUTextureFormat = 'depth24plus';

// 第27章の手順をまとめたもの。beginScene()のパスに描き、finish()で画面に収める
export function createHdrStage(device: GPUDevice, viewFormat: GPUTextureFormat) {
  const module = device.createShaderModule({ label: 'トーンマッピングのシェーダー', code });
  const pipeline = device.createRenderPipeline({
    label: 'トーンマッピングのパイプライン',
    layout: 'auto',
    vertex: { module, entryPoint: 'fullscreenVertex' },
    fragment: { module, entryPoint: 'toneFragment', targets: [{ format: viewFormat }] },
  });
  const exposureData = new Float32Array(4);
  const exposureBuffer = createBuffer(device, '露出', GPUBufferUsage.UNIFORM, exposureData);

  const attachment = GPUTextureUsage.RENDER_ATTACHMENT;
  const readable = attachment | GPUTextureUsage.TEXTURE_BINDING;
  const getColor = createSizedTexture(device, '4サンプルの色', hdrFormat, attachment, 4);
  const getDepth = createSizedTexture(device, '深度バッファー', depthFormat, attachment, 4);
  const getHdr = createSizedTexture(device, 'HDRの色', hdrFormat, readable);
  let boundTexture: GPUTexture | undefined;
  let bindGroup: GPUBindGroup | undefined;

  const beginScene = (
    encoder: GPUCommandEncoder,
    width: number,
    height: number,
  ): GPURenderPassEncoder =>
    encoder.beginRenderPass({
      label: '場面のパス',
      colorAttachments: [
        {
          view: getColor(width, height).createView({ label: '4サンプルのビュー' }),
          resolveTarget: getHdr(width, height).createView({ label: 'HDRに書くビュー' }),
          loadOp: 'clear',
          clearValue: { r: 0.01, g: 0.01, b: 0.02, a: 1 },
          storeOp: 'discard',
        },
      ],
      depthStencilAttachment: {
        view: getDepth(width, height).createView({ label: '深度バッファーのビュー' }),
        depthLoadOp: 'clear',
        depthClearValue: 1,
        depthStoreOp: 'discard',
      },
    });

  const finish = (encoder: GPUCommandEncoder, canvas: GPUTexture, stops: number): void => {
    exposureData[0] = 2 ** stops;
    device.queue.writeBuffer(exposureBuffer, 0, exposureData);
    const texture = getHdr(canvas.width, canvas.height);
    if (!bindGroup || texture !== boundTexture) {
      boundTexture = texture;
      bindGroup = device.createBindGroup({
        label: 'トーンマッピングのバインドグループ',
        layout: pipeline.getBindGroupLayout(0),
        entries: [
          { binding: 0, resource: { buffer: exposureBuffer } },
          { binding: 1, resource: texture.createView({ label: 'HDRを読むビュー' }) },
        ],
      });
    }
    const pass = encoder.beginRenderPass({
      label: 'トーンマッピングのパス',
      colorAttachments: [
        {
          view: canvas.createView({ label: 'キャンバスのビュー', format: viewFormat }),
          loadOp: 'clear',
          clearValue: { r: 0, g: 0, b: 0, a: 1 },
          storeOp: 'store',
        },
      ],
    });
    pass.setPipeline(pipeline);
    pass.setBindGroup(0, bindGroup);
    pass.draw(3);
    pass.end();
  };

  return { beginScene, finish };
}
```

`beginScene()`で始めたパスに物体を描き、`finish()`でトーンマッピングをします。次の章からも、このファイルを写して使います。

## 概念の説明

### エネルギー保存

面が返す光は、受けた光を超えません。これが**エネルギー保存**（energy conservation）です。自分で光る物でない限り、必ず成り立ちます。

第23章で面の色をπで割ったのも、この決まりを守るためでした。拡散反射に鏡面反射を足すときは、**鏡面反射で返した分を、拡散反射から引かなければなりません**。

### 細かい鏡の集まり

つや消しの面も、うんと拡大すると、小さな鏡が、いろいろな向きに並んでいると考えます。この小さな鏡を**マイクロファセット**（microfacet）と呼びます。

![滑らかな面では反射の向きがそろい、粗い面ではばらばらになって広がることを示した図](images/28_microfacet.svg)

向きがそろっていれば、鋭いハイライトになります。ばらばらなら、広くぼやけます。この度合いが**粗さ**（roughness）です。

鏡面反射の強さは、次の3つの掛け算で決まります。

| 記号 | 意味 | 何で決まるか |
|---|---|---|
| D（distribution） | 光をカメラへ返す向きの小さな鏡が、どれだけあるか | 粗さ |
| G（geometry） | 小さな鏡が、互いに光や視線をさえぎる割合 | 粗さと、見る角度 |
| F（fresnel） | 当たった光のうち、鏡のように返る割合 | 材質と、見る角度 |

Dが主役です。第24章の「ハーフベクトルと法線の内積の累乗」に代わるものです。

Fは、**フレネル反射**と呼ばれます。水面を真上から見ると底が見え、遠くの水面は鏡のように空を映します。どんな材質でも、斜めから見るほど、強く反射します。

### 金属と、そうでないもの

| | 金属でない（木、石、プラスチック） | 金属（金、銅、鉄） |
|---|---|---|
| 拡散反射 | ある。材質の色になる | **ない** |
| 正面からの鏡面反射 | 約4%。光の色のまま | 50%から100%。**材質の色が付く** |

金の色は、鏡面反射の色です。金属には拡散反射がないので、映り込むものがなければ黒く見えます。

この2種類を1つの式で扱うために、**金属度**（metallic）を使います。0なら金属でなく、1なら金属です。本当は途中の値はありませんが、さびや汚れの境目を滑らかにつなぐために、0から1の数にしています。

こうして、材質は「色」「金属度」「粗さ」の3つで表せます。この表し方は、第32章と第33章のglTFでも使われています。

## 実装

### 段階1：D、G、Fを書く

ファイル：`samples/ch28/pbr.wgsl`

```wgsl
// D：細かい面のうち、中間の向きを向いているものの多さ
fn distribution(nDotH: f32, alpha: f32) -> f32 {
  let a2 = alpha * alpha;
  let d = nDotH * nDotH * (a2 - 1.0) + 1.0;
  return a2 / (pi * d * d);
}

// G：細かい面が互いに隠し合う割合。分母の4(n・l)(n・v)も含めてある
fn visibility(nDotL: f32, nDotV: f32, alpha: f32) -> f32 {
  let a2 = alpha * alpha;
  let fromView = nDotL * sqrt(nDotV * nDotV * (1.0 - a2) + a2);
  let fromLight = nDotV * sqrt(nDotL * nDotL * (1.0 - a2) + a2);
  return 0.5 / max(fromView + fromLight, 0.00001);
}

// F：見る角度による反射の強さ
fn fresnel(f0: vec3f, vDotH: f32) -> vec3f {
  return f0 + (1.0 - f0) * pow(1.0 - vDotH, 5.0);
}

// 光の向きlから来た光のうち、カメラの向きvへ返す割合
```

式を暗記する必要はありません。次の性質を押さえてください。

- **D**：`alpha`が小さいほど、`nDotH`が1の近くだけで大きな値になります。この形は**GGX**と呼ばれます。中心の周りに、なだらかな裾が残るのが特徴です。
- **G**：光か視線が面すれすれのとき、小さくなります。本来の式には、全体を`4 × nDotL × nDotV`で割る部分があります。Gと打ち消し合う部分が多いので、まとめて計算しています。
- **F**：`f0`は、正面から見たときの反射率です。90度に近づくと1になります。5乗は、正確な式を簡単な形で近似したもので、Schlickの近似と呼ばれます。

`alpha`は、粗さの2乗です。人の目には、2乗したほうが、0から1へ均等に変わって見えます。

### 段階2：1つの光の反射をまとめる

ファイル：`samples/ch28/pbr.wgsl`

```wgsl
// 光の向きlから来た光のうち、カメラの向きvへ返す割合
fn reflectance(material: Material, n: vec3f, v: vec3f, l: vec3f) -> vec3f {
  let h = normalize(v + l);
  let nDotL = max(dot(n, l), 0.0);
  let nDotV = max(dot(n, v), 0.0001);
  let nDotH = max(dot(n, h), 0.0);
  let vDotH = max(dot(v, h), 0.0);
  let alpha = max(material.roughness * material.roughness, 0.002);

  let f0 = mix(vec3f(0.04), material.baseColor, material.metallic);
  let f = fresnel(f0, vDotH);
  let specular = distribution(nDotH, alpha) * visibility(nDotL, nDotV, alpha) * f;
  let diffuse = (1.0 - f) * (1.0 - material.metallic) * material.baseColor / pi;
  return (diffuse + specular) * nDotL;
}
```

- `f0`は、金属でなければ0.04、金属なら材質の色です。`mix()`で、金属度に応じて混ぜます。
- 拡散反射には、`(1 - f)`と`(1 - metallic)`を掛けます。鏡面反射で返した残りだけが、拡散反射になります。
- `alpha`の下限は0.002です。0にすると、Dが無限大になります。
- `nDotV`の下限は、輪郭の近くで0の割り算になるのを防ぎます。

### 段階3：49個の球を描く

ファイル：`samples/ch28/pbr.wgsl`

```wgsl
@vertex
fn vertexMain(input: VertexInput) -> VertexOutput {
  let cell = vec2f(f32(input.instance % columns), f32(input.instance / columns));
  let last = vec2f(f32(columns - 1u), f32(rows - 1u));
  let world = input.position + vec3f((cell - last / 2.0) * 1.15, 0.0);
  var output: VertexOutput;
  output.position = scene.viewProjection * vec4f(world, 1.0);
  output.worldPosition = world;
  output.normal = input.normal;
  output.material = vec2f(cell.y / last.y, mix(0.08, 1.0, cell.x / last.x));
  return output;
}
```

インスタンスの番号から、位置と材質を計算しています。バッファーは必要ありません。

### 段階4：わざと単純に足す

「拡散と鏡面」を「単純に足す」にします。上の段の金属が、明るくなり、プラスチックに色を塗ったような見え方になります。金属の特徴だった、暗い部分との強い差がなくなります。

見た目だけでは、どちらが正しいか迷うかもしれません。計算で確かめられます。**すべての方向から、明るさ1の光が来る場所に、真っ白な物体を置く**とします。返す明るさは、必ず1以下のはずです。

シェーダーと同じ計算をTypeScriptで行い、合計した結果です（粗さ0.3、斜め約45度から見た場合）。

| 材質 | 配分する | 単純に足す |
|---|---|---|
| 金属でない | 1.001 | 1.043 |
| 金属 | 0.985 | 1.985 |

単純に足すと、金属は受けた光の約2倍を返します。あり得ない結果です。

配分した場合も、金属でない材質で1をわずかに超えています。`(1 - f)`で残りを求める方法が、近似だからです。光が入るときの向きだけを考え、面の中から出てくるときの反射を省いています。差は0.1%ほどで、目には見えません。

ファイル：`tests/ch28-brdf.test.ts`

```ts
test.each([0.3, 0.6, 1])('配分すると、受けた光をほぼ超えない（粗さ%f）', (roughness) => {
  for (const metallic of [0, 0.5, 1]) {
    expect(reflectedLight(roughness, metallic, 0.7, true)).toBeLessThan(1.005);
  }
});
```

`reflectedLight()`の中身は、`samples/ch28/brdf.ts`にあります。このような調べ方は、白い炉の中に物を置くことにたとえて、ファーネステスト（furnace test）と呼ばれます。

配分しても、粗い金属では1より小さくなります（粗さ1で約0.38）。小さな鏡の間で何度も跳ね返った光を、計算に入れていないためです。実用上は、そのまま使うことも多く、本書でも補正しません。

### 段階5：残る問題を確かめる

左上の、粗さが小さい金属の球を見てください。光の点のほかは、ほぼ真っ黒です。

計算は正しく動いています。現実の金属が黒く見えないのは、周りの景色を映しているからです。この場面には、3つの光のほかに何もありません。次の章から、周りの景色を用意します。

## 動作確認

`http://localhost:5173/ch28/`を開き、次のことを確かめます。

1. 右へ行くほど、ハイライトが広くぼやける
2. 上へ行くほど、ハイライトに材質の色が付き、ほかの部分は暗くなる
3. 「単純に足す」にすると、上の段が明るくなる
4. 材質の色を変えると、下の段は面の色が、上の段はハイライトの色が変わる

```powershell
npm test
```

## うまくいかないとき

### 球の輪郭に、黒い点や白い点が出る

- **原因**：`nDotV`が0以下になり、0で割っています。計算できない値（NaN）になると、画面に黒や白の点が残ります。
- **対処**：`max(dot(n, v), 0.0001)`のように、下限を付けます。

### 粗さを0にすると、ハイライトが消える

- **原因**：光が、大きさのない点や向きだからです。完全な鏡には、点の光は1点にしか映りません。
- **対処**：粗さに下限を付けます。

### 金属の色が、ハイライトに付かない

- **原因**：`f0`を、いつも0.04にしています。
- **対処**：`mix(vec3f(0.04), baseColor, metallic)`にします。

### 材質の色が、選んだ色より薄く見える

- **原因**：色の選択欄の値を、sRGBのまま計算に使っています。
- **対処**：第15章のとおり、リニアに直してから渡します。

## まとめ

- PBRでは、返す光が受けた光を超えないようにします。
- 鏡面反射は、D、G、Fの3つの掛け算です。
- 金属には拡散反射がなく、鏡面反射に材質の色が付きます。
- 材質は、色、金属度、粗さで表します。
- 映り込む景色がないと、滑らかな金属は黒く見えます。

次の章では、映り込ませる景色を用意します。

## 練習問題

1. **基本**：材質の色を、金（`#ffe29b`あたり）と、銅（`#fabea6`あたり）にして比べてください。
2. **応用**：第25章の部屋の箱を、この章の`reflectance()`で描いてください。減衰はどこに掛けますか。
3. **発展**：F0は、光の屈折のしやすさ（屈折率）から計算できます。`((n - 1) / (n + 1))`の2乗です。ガラス（1.5）、水（1.33）、ダイヤモンド（2.42）のF0を求めてください。

解答は[answers/28.md](answers/28.md)にあります。

## 参考資料

- [glTF 2.0仕様：付録B BRDFの実装](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#appendix-b-brdf-implementation)
- [Physically Based Rendering in Filament](https://google.github.io/filament/Filament.md.html)
