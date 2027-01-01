# 第6章 WGSLの基礎

## この章で作るもの

1つのページに、2つの絵を並べて描きます。

- 上：赤、緑、青の頂点の色が、内側で滑らかに混ざる三角形
- 下：市松模様の上に、色を反転させた円が重なる模様。頂点の色ではなく、画素の位置から計算します

どちらも、画像ファイルは使いません。短い計算だけで、画素ごとに違う色を作れることを確かめます。

## 前章からの続き

第5章では、頂点シェーダーとフラグメントシェーダーを1つずつ書き、単色の三角形を描きました。WGSLは読み方を1つずつ確認しただけだったので、この章で文法を整理します。TypeScript側の流れは第5章と同じです。

## 概念の説明

### なぜ、別の言語が必要なのか

シェーダーは、大量の画素に対して同時に動きます。そのため、GPUが苦手なことや、できないことは、初めから言語に含まれていません。

| TypeScriptにあってWGSLにないもの | 理由 |
|---|---|
| 文字列、オブジェクト、クラス | 数の計算に必要ない |
| 実行中に大きさの変わる配列 | 実行中にメモリを確保する仕組みがない |
| 関数が自分自身を呼ぶこと（再帰） | 使うメモリの量を事前に決められない |
| `console.log` | 同時に何百万個も動くため、表示する場所がない |

代わりに、2個から4個の数をまとめて扱う型や、色や位置の計算に便利な関数がそろっています。

### 型

WGSLでは、すべての値に型があります。まず覚えるのは、次の型です。

| 型 | 意味 | 例 |
|---|---|---|
| `f32` | 小数（32ビット浮動小数点数） | `0.5` |
| `i32` | 負の数も扱う整数 | `-3` |
| `u32` | 0以上の整数 | `7u` |
| `bool` | 真偽 | `true` |
| `vec2f`、`vec3f`、`vec4f` | `f32`を2、3、4個まとめた組 | `vec3f(1.0, 0.5, 0.0)` |
| `vec2u`、`vec2i`など | 整数の組 | `vec2u(3, 4)` |

小数の組を**ベクトル**（vector）と呼びます。位置にも、色にも使います。成分は、名前で取り出せます。

```wgsl
let color = vec4f(1.0, 0.5, 0.2, 1.0);
let red = color.r;        // 1.0。color.xと書いても同じ
let rgb = color.rgb;      // vec3f(1.0, 0.5, 0.2)
let swapped = color.bgr;  // vec3f(0.2, 0.5, 1.0)
```

`x`、`y`、`z`、`w`と、`r`、`g`、`b`、`a`は、同じ成分の別名です。位置には前者、色には後者を使うと読みやすくなります。`.rgb`のように並べて取り出す書き方を、スウィズル（swizzle）と呼びます。

ベクトルどうしの計算は、成分ごとに行われます。

```wgsl
vec3f(1.0, 2.0, 3.0) + vec3f(0.1, 0.2, 0.3)  // vec3f(1.1, 2.2, 3.3)
vec3f(1.0, 2.0, 3.0) * 2.0                   // vec3f(2.0, 4.0, 6.0)
1.0 - vec3f(0.2, 0.5, 1.0)                   // vec3f(0.8, 0.5, 0.0)
```

3つ目の式は、色の反転に使えます。

### 値に名前を付ける3つの方法

| 書き方 | 意味 | 使いどころ |
|---|---|---|
| `const` | 実行前に決まる値。変えられない | 大きさや色などの決まった値 |
| `let` | 計算結果に名前を付ける。変えられない | ほとんどの計算 |
| `var` | 変えられる変数 | あとから書き換えるもの |

TypeScriptの`let`は書き換えられますが、**WGSLの`let`は書き換えられません**。TypeScriptの`const`に近いものです。間違えると、次のエラーになります。

```text
error: cannot assign to 'let a'
```

まず`let`を使い、書き換えが必要になったときだけ`var`にします。

### ステージ間の受け渡し

頂点シェーダーからフラグメントシェーダーへ、位置以外の値も渡せます。その通り道に、番号を付けます。

```mermaid
flowchart LR
    A["頂点シェーダー<br>@location(0) colorを出力"] --> B["ラスタライズ<br>頂点の値を混ぜる"] --> C["フラグメントシェーダー<br>@location(0) colorを入力"]
```

- `@builtin(...)`は、GPUが意味を決めている値です。`position`や`vertex_index`があります。
- `@location(番号)`は、自分で意味を決める値です。出す側と受け取る側を、番号で結びます。

`@location`は、第5章でも`-> @location(0) vec4f`の形で出てきました。フラグメントシェーダーの**出力**に付けると、書き込み先の番号になります。同じ書き方ですが、付ける場所で意味が違います。

### 補間

頂点は3つしかないのに、画素は何万個もあります。画素が受け取る`color`は、どの頂点の値でしょうか。

答えは「3つを混ぜた値」です。画素が頂点に近いほど、その頂点の値の割合が大きくなります。

![三角形の内側の点Pの色が、3つの頂点の色を50%、30%、20%の割合で足したものになる図](images/06_interpolation.svg)

これを**補間**（interpolation）と呼びます。計算はGPUがラスタライズのときに行うので、プログラムには書きません。

混ぜられるのは色だけではありません。第13章では画像のどこを貼るか、第23章では面の向きを、同じ仕組みで渡します。

## 実装

### 段階1：頂点ごとに色を付ける

`samples/ch06/gradient.wgsl`を作ります。まず、ステージ間で渡す値を、構造体にまとめます。**構造体**（struct）は、名前の付いた値の集まりです。

ファイル：`samples/ch06/gradient.wgsl`

```wgsl
struct VertexOutput {
  @builtin(position) position: vec4f,
  @location(0) color: vec3f,
}
```

頂点シェーダーは、この構造体を返します。

ファイル：`samples/ch06/gradient.wgsl`

```wgsl
@vertex
fn vertexMain(@builtin(vertex_index) index: u32) -> VertexOutput {
  let positions = array(
    vec2f(0.0, 0.8),
    vec2f(-0.8, -0.7),
    vec2f(0.8, -0.7),
  );
  let colors = array(
    vec3f(1.0, 0.0, 0.0),
    vec3f(0.0, 1.0, 0.0),
    vec3f(0.0, 0.0, 1.0),
  );

  var output: VertexOutput;
  output.position = vec4f(positions[index], 0.0, 1.0);
  output.color = colors[index];
  return output;
}
```

`output`は、宣言した後に中身を1つずつ入れるので、`var`にします。`VertexOutput`は型の名前です。

フラグメントシェーダーは、同じ構造体を受け取ります。

ファイル：`samples/ch06/gradient.wgsl`

```wgsl
@fragment
fn fragmentMain(input: VertexOutput) -> @location(0) vec4f {
  return vec4f(input.color, 1.0);
}
```

同じ構造体を使うと、番号の食い違いを防げます。ただし、値の意味は変わります。頂点シェーダーの`output.color`は1つの頂点の色で、フラグメントシェーダーの`input.color`は、混ぜたあとの色です。

### 段階2：2つの絵を描く関数を作る

`main.ts`では、絵ごとに違う部分だけを表にまとめます。

ファイル：`samples/ch06/main.ts`

```ts
type Drawing = {
  name: string;
  selector: string;
  code: string;
  vertexCount: number;
};

const drawings: Drawing[] = [
  { name: 'グラデーション', selector: '#gradient', code: gradientCode, vertexCount: 3 },
  { name: '模様', selector: '#pattern', code: patternCode, vertexCount: 6 },
];
```

`gradientCode`と`patternCode`は、第5章と同じく、`?raw`で読み込んだWGSLです。

ファイル：`samples/ch06/main.ts`

```ts
import gradientCode from './gradient.wgsl?raw';
import patternCode from './pattern.wgsl?raw';
```

`draw`関数の前半で、キャンバスの設定とパイプラインの作成を行います。

ファイル：`samples/ch06/main.ts`

```ts
function draw(device: GPUDevice, drawing: Drawing): void {
  const canvas = document.querySelector<HTMLCanvasElement>(drawing.selector);
  const context = canvas?.getContext('webgpu');
  if (!context) {
    throw new Error(`${drawing.selector}のキャンバスを使えません。`);
  }
  const format = navigator.gpu.getPreferredCanvasFormat();
  context.configure({ device, format, alphaMode: 'opaque' });

  const module = device.createShaderModule({
    label: `${drawing.name}のシェーダー`,
    code: drawing.code,
  });
  const pipeline = device.createRenderPipeline({
    label: `${drawing.name}のパイプライン`,
    layout: 'auto',
    vertex: { module, entryPoint: 'vertexMain' },
    fragment: { module, entryPoint: 'fragmentMain', targets: [{ format }] },
    primitive: { topology: 'triangle-list' },
  });
```

`label`に絵の名前を入れました。同じ形のオブジェクトが2組あるので、名前がないと、エラーがどちらのものか分かりません。

後半は、第5章と同じ記録と送信です。

ファイル：`samples/ch06/main.ts`

```ts
  const encoder = device.createCommandEncoder({ label: `${drawing.name}のエンコーダー` });
  const pass = encoder.beginRenderPass({
    label: `${drawing.name}のパス`,
    colorAttachments: [
      {
        view: context.getCurrentTexture().createView({ label: `${drawing.name}のビュー` }),
        loadOp: 'clear',
        clearValue: { r: 0.1, g: 0.1, b: 0.15, a: 1 },
        storeOp: 'store',
      },
    ],
  });
  pass.setPipeline(pipeline);
  pass.draw(drawing.vertexCount);
  pass.end();
  device.queue.submit([encoder.finish({ label: `${drawing.name}のコマンド` })]);
}
```

`main`では、デバイスを1つ作り、2つの絵で共有します。

ファイル：`samples/ch06/main.ts`

```ts
  const device = await adapter.requestDevice({ label: '第6章のデバイス' });

  for (const drawing of drawings) {
    draw(device, drawing);
  }
```

`index.html`には、`id`が`gradient`と`pattern`の、256×256のキャンバスを置きます。

ここで`pattern.wgsl`を空のファイルとして作っておけば、上の三角形は表示されます。下の絵はまだ動かず、コンソールにエラーが出ますが、次の段階で直ります。

### 段階3：キャンバス全体を覆う

ここから`pattern.wgsl`です。模様はフラグメントシェーダーだけで作るので、頂点シェーダーは、キャンバス全体を覆う四角形を用意するだけです。四角形は、三角形2つで作ります。

ファイル：`samples/ch06/pattern.wgsl`

```wgsl
@vertex
fn vertexMain(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
  let positions = array(
    vec2f(-1.0, 1.0),
    vec2f(-1.0, -1.0),
    vec2f(1.0, 1.0),
    vec2f(1.0, 1.0),
    vec2f(-1.0, -1.0),
    vec2f(1.0, -1.0),
  );
  return vec4f(positions[index], 0.0, 1.0);
}
```

クリップ空間の四隅が、キャンバスの四隅に当たります。頂点が6個なので、`drawings`の`vertexCount`は6です。

### 段階4：画素の位置を受け取る

フラグメントシェーダーでも、`@builtin(position)`を受け取れます。ただし、**中身は頂点シェーダーが返した値とは別物です**。

| 場所 | `@builtin(position)`の意味 | 範囲（256×256の場合） |
|---|---|---|
| 頂点シェーダーの出力 | クリップ空間の位置 | `x`、`y`とも-1から1。上が正 |
| フラグメントシェーダーの入力 | 画素の位置 | `x`、`y`とも0.5から255.5。**下が正** |

画素の位置は、左上の画素が`(0.5, 0.5)`です。整数ではないのは、画素の中心を指すからです。

### 段階5：市松模様を作る

ファイルの先頭に、大きさなどの決まった値を置きます。

ファイル：`samples/ch06/pattern.wgsl`

```wgsl
const cellSize = 32.0;
const center = vec2f(128.0, 128.0);
const radius = 90.0;
```

画素の位置から、0か1を返す関数を作ります。

ファイル：`samples/ch06/pattern.wgsl`

```wgsl
fn checker(pixel: vec2f) -> f32 {
  let cell = vec2u(pixel / cellSize);
  if ((cell.x + cell.y) % 2 == 0) {
    return 1.0;
  }
  return 0.0;
}
```

- `pixel / cellSize`で、左上から何マス目かを、小数で求めます。
- `vec2u(...)`で整数に変えると、小数点以下が切り捨てられ、マスの番号になります。
- 横と縦の番号を足して、2で割った余りが0なら明るいマスです。`%`は余りを求める演算子です。

`@vertex`や`@fragment`の付かない関数は、ほかの関数から呼ぶための、普通の関数です。

### 段階6：わざと型を混ぜる

`checker`の中で、`cell`を使って少しずつ明るくしようとして、次のように書いたとします。

途中の段階：`samples/ch06/pattern.wgsl`（試したら元に戻す）

```wgsl
  let brightness = cell.x * 0.1;
```

模様の絵が表示されなくなり、コンソールに次のエラーが出ます。

```text
error: no matching overload for 'operator * (u32, abstract-float)'
```

「`u32`と小数を掛ける計算は用意されていません」という意味です。`cell.x`は整数（`u32`）で、`0.1`は小数です。TypeScriptの数は`number`の1種類ですが、**WGSLは、整数と小数を自動では混ぜません**。

エラーの下には、`9 candidate operators:`に続けて長い一覧が出ます。使える組み合わせの候補なので、初めは読み飛ばしてかまいません。最初の1行で十分です。

直すには、型を明示して変えます。

```wgsl
  let brightness = f32(cell.x) * 0.1;
```

`f32(...)`、`u32(...)`、`i32(...)`で、数の型を変えられます。

なぜ、自動で変えてくれないのでしょうか。整数と小数では、計算の結果が変わるからです。`u32`どうしの`7 / 2`は3ですが、`f32`どうしなら3.5です。どちらのつもりかを、書く人に決めさせています。

なお、`cell.x + 1`のように、直接書いた整数は、相手の型に合わせて扱われます。エラーになるのは、型の決まった値どうしを混ぜた場合や、小数を整数に合わせようとした場合です。

確かめたら、元に戻します。

### 段階7：色を混ぜ、円を重ねる

ファイル：`samples/ch06/pattern.wgsl`

```wgsl
@fragment
fn fragmentMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let dark = vec3f(0.15, 0.2, 0.35);
  let light = vec3f(0.85, 0.9, 1.0);
  var color = mix(dark, light, checker(position.xy));

  if (distance(position.xy, center) < radius) {
    color = 1.0 - color;
  }
  return vec4f(color, 1.0);
}
```

- `mix(a, b, t)`は、`t`が0なら`a`、1なら`b`、その間なら混ぜた値を返します。
- `distance(p, q)`は、2点の間の距離です。中心からの距離が半径より小さければ、円の内側です。
- 円の内側では、`1.0 - color`で色を反転します。`color`を書き換えるので、`var`で宣言しています。

「円を描く」のではなく、「この画素は円の内側か」を、画素ごとに調べている点に注目してください。フラグメントシェーダーでは、いつも画素の側から考えます。

### 覚えておくと便利な関数

WGSLには、ほかにも多くの関数があります。本書でよく使うものを挙げます。

| 関数 | 働き |
|---|---|
| `clamp(x, a, b)` | `x`を`a`から`b`までの範囲に収める |
| `step(a, x)` | `x`が`a`以上なら1、そうでなければ0 |
| `smoothstep(a, b, x)` | `a`から`b`にかけて、0から1へ滑らかに変わる |
| `fract(x)` | 小数点以下だけを取り出す |
| `length(v)` | ベクトルの長さ |
| `normalize(v)` | 向きを変えずに、長さを1にする |
| `dot(a, b)` | 内積（第17章で説明） |
| `select(a, b, 条件)` | 条件が偽なら`a`、真なら`b`。順序に注意 |

全体は付録Aの早見表にまとめます。

## 動作確認

```powershell
npm run dev
```

`http://localhost:5173/ch06/`を開き、次のことを確かめます。

1. 上の三角形の頂点が、上から赤、左下が緑、右下が青になっている
2. 三角形の内側で、色が滑らかに変わる
3. 下の絵に、明るい青と暗い青の市松模様が出る
4. 円の内側だけ、明るいベージュと暗い茶色になる

WGSLだけを検証することもできます。

```powershell
npm run check:wgsl
```

## うまくいかないとき

### `cannot assign to 'let ...'`と表示される

- **原因**：`let`で作った値を書き換えています。
- **対処**：書き換えが必要なら`var`にします。

### `no matching overload for 'operator ...'`と表示される

- **原因**：型の違う値を組み合わせています。かっこの中に、実際の2つの型が出ます。
- **対処**：`u32`と小数なら、`f32(...)`で変えます。`vec2<f32>`と`vec3<f32>`のように成分の数が違うときは、`.xy`で減らすか、`vec3f(v, 0.0)`のように足します。エラーの文では、`vec2f`が`vec2<f32>`という正式な名前で表示されます。

### `The fragment input at location 1 doesn't have a corresponding vertex output.`と表示される

- **原因**：フラグメントシェーダーが受け取る`@location`の番号を、頂点シェーダーが出力していません。
- **対処**：両方で同じ構造体を使うか、番号をそろえます。

### 計算した色が真っ黒になる

- **原因の例**：整数どうしの割り算になっています。`1 / 2`は整数の割り算なので、0です。
- **対処**：小数のつもりなら、`1.0 / 2.0`と書きます。

### 円や模様の位置が、上下逆になる

- **原因**：画素の位置は、下へ行くほど`y`が増えます。クリップ空間のつもりで計算しています。
- **対処**：段階4の表を見て、どちらの座標かを確かめます。

## Windowsの裏側

Direct3DのシェーダーはHLSLという言語で書きます。Chromeは、WGSLをHLSLに変換してからコンパイルします。

| WGSL | HLSL |
|---|---|
| `vec4f` | `float4` |
| `@builtin(position)`（頂点の出力、フラグメントの入力） | `SV_Position` |
| `@builtin(vertex_index)` | `SV_VertexID` |
| フラグメントの出力の`@location(0)` | `SV_Target0` |
| `mix` | `lerp` |
| `fract` | `frac` |

DirectXの資料で見つけた計算を試すときは、この対応が手がかりになります。

## まとめ

- WGSLの`let`は書き換えられません。書き換える変数は`var`で宣言します。
- 整数と小数は、自動では混ざりません。`f32(...)`などで型を変えます。
- 頂点シェーダーの出力は、補間されてフラグメントシェーダーに届きます。
- フラグメントシェーダーの`@builtin(position)`は画素の位置で、左上が`(0.5, 0.5)`です。
- フラグメントシェーダーでは、「この画素は何色か」を画素の側から考えます。

ここまでで、エラーの文をいくつか見てきました。次の章では、エラーを読む手順を整理し、真っ黒な画面の原因を突き止める練習をします。

## 練習問題

1. **基本**：三角形の3つの頂点の色を、黄色、水色、赤紫に変えてください。中央は何色になりますか。
2. **応用**：円の縁を、2画素の幅で滑らかにぼかしてください。`if`の代わりに、`smoothstep`と`mix`を使います。
3. **発展**：市松模様の代わりに、各マスの中央に丸が1つずつ並ぶ水玉模様を作ってください。`fract`を使うと、マスの中での位置が分かります。

解答は[answers/06.md](answers/06.md)にあります。

## 参考資料

- [WGSL仕様：型](https://www.w3.org/TR/WGSL/#types)
- [WGSL仕様：変数と値の宣言](https://www.w3.org/TR/WGSL/#var-and-value)
- [WGSL仕様：組み込み関数](https://www.w3.org/TR/WGSL/#builtin-functions)
- [WebGPU仕様：座標系](https://www.w3.org/TR/webgpu/#coordinate-systems)
- [WebGPU仕様：ラスタライズ](https://www.w3.org/TR/webgpu/#rasterization)
