# 付録A WGSL早見表

本書で使った書き方を中心に、WGSLをまとめます。詳しい説明は、（ ）の章にあります。

## 型

| 型 | 意味 | 例 |
|---|---|---|
| `bool` | 真か偽 | `true` |
| `i32`、`u32` | 32ビットの整数（符号あり、なし） | `3i`、`3u` |
| `f32` | 32ビットの小数 | `1.0`、`1.0f` |
| `f16` | 16ビットの小数。`shader-f16`機能と`enable f16;`が必要 | `1.0h` |
| `vec2f`、`vec3f`、`vec4f` | 小数のベクトル（第6章） | `vec3f(1.0, 0.0, 0.0)` |
| `vec2i`、`vec2u`など | 整数のベクトル | `vec2u(3, 4)` |
| `mat4x4f` | 4列4行の行列（第17章）。`matCxR`のCが列、Rが行 | `m * v` |
| `array<f32, 4>` | 個数の決まった配列 | `array(1.0, 2.0)` |
| `array<Light>` | 個数を実行時に決める配列（第25章） | `arrayLength(&lights)` |
| `atomic<u32>`、`atomic<i32>` | アトミック操作用の整数（第35章） | `atomicAdd(&count, 1u)` |
| `struct` | 構造体（第6章） | `struct Light { color: vec3f, }` |

型は自動では変換されません。`f32(i)`のように書いて変換します。

## 変数と定数

| 書き方 | 意味 |
|---|---|
| `const x = 1.0;` | コンパイルするときに決まる値 |
| `override x = 1.0;` | パイプラインを作るときに決められる値（第29章） |
| `let x = f();` | 一度決めたら変えられない値 |
| `var x = 0.0;` | 変えられる値 |

## 変数を置く場所

| 書き方 | 読み書き | 使い道 | 章 |
|---|---|---|---|
| `var x`（関数の中） | 両方 | 関数の中だけ | 第6章 |
| `var<private>` | 両方 | 1つの呼び出しの中で共有 | ― |
| `var<workgroup>` | 両方 | 同じワークグループで共有。コンピュートだけ | 第35章 |
| `var<uniform>` | 読むだけ | 全員が同じ値を読む小さなデータ | 第10章 |
| `var<storage, read>` | 読むだけ | 大きなデータ | 第25章 |
| `var<storage, read_write>` | 両方 | 計算の結果 | 第34章 |

テクスチャとサンプラーは、`var t: texture_2d<f32>;`のように、`<...>`を付けずに書きます。

## 入口の関数と、組み込みの値

| 印 | 意味 |
|---|---|
| `@vertex`、`@fragment`、`@compute` | 入口になる関数 |
| `@workgroup_size(8, 8)` | ワークグループの大きさ |
| `@group(0) @binding(0)` | バインドグループとの対応 |
| `@location(0)` | 頂点の属性、段階の間で渡す値、色の出力の番号 |
| `@interpolate(flat)` | 補間しない。整数には必ず必要 |
| `@align(16)`、`@size(16)` | 構造体の中の位置を調整する（付録B） |

| `@builtin` | 型 | 使える場所 |
|---|---|---|
| `vertex_index`、`instance_index` | `u32` | 頂点の入力 |
| `position` | `vec4f` | 頂点の出力、フラグメントの入力（画素の位置） |
| `front_facing` | `bool` | フラグメントの入力 |
| `frag_depth` | `f32` | フラグメントの出力 |
| `sample_index`、`sample_mask` | `u32` | フラグメント |
| `global_invocation_id` | `vec3u` | コンピュート。全体での番号 |
| `local_invocation_id`、`local_invocation_index` | `vec3u`、`u32` | コンピュート。組の中での番号 |
| `workgroup_id`、`num_workgroups` | `vec3u` | コンピュート。組の番号と、組の数 |

## 制御

```wgsl
if (a > b) { } else { }
for (var i = 0; i < 4; i += 1) { }
while (x > 1.0) { }
switch (kind) {
  case 0, 1: { }
  default: { }
}
loop {
  if (done) { break; }
}
discard;
```

`discard`は、フラグメントシェーダーだけで使えます（第33章）。

## よく使う関数

| 種類 | 関数 |
|---|---|
| 範囲 | `min`、`max`、`clamp(x, 下, 上)`、`saturate(x)`（0から1に収める） |
| 混ぜる | `mix(a, b, t)`、`step(境目, x)`、`smoothstep(下, 上, x)`、`select(偽の値, 真の値, 条件)` |
| 丸める | `floor`、`ceil`、`round`、`fract`（小数の部分） |
| 計算 | `abs`、`sign`、`sqrt`、`pow`、`exp`、`exp2`、`log2` |
| 角度 | `sin`、`cos`、`atan2(y, x)`、`radians` |
| ベクトル | `length`、`distance`、`normalize`、`dot`、`cross`、`reflect` |
| 行列 | `transpose`、`determinant`。逆行列の関数はない |
| まとめて判定 | `all`、`any` |
| 隣との差 | `dpdx`、`dpdy`、`fwidth`。フラグメントだけ |
| アトミック | `atomicLoad`、`atomicStore`、`atomicAdd`、`atomicMax`、`atomicMin` |
| そろえる | `workgroupBarrier`、`storageBarrier` |

`pow(x, y)`は、`x`が負だと、結果が決まりません。

## テクスチャを読む関数

| 関数 | サンプラー | 使える場所 | 特徴 |
|---|---|---|---|
| `textureSample` | 必要 | フラグメントだけ | 段を自動で選ぶ。分岐の中では制限がある |
| `textureSampleLevel` | 必要 | どこでも | 段を自分で指定する |
| `textureSampleGrad` | 必要 | どこでも | 隣との差を自分で渡す |
| `textureSampleCompareLevel` | 比較用が必要 | どこでも | 深度を比べる（第38章） |
| `textureLoad` | いらない | どこでも | 画素の番号で読む |
| `textureStore` | いらない | フラグメント、コンピュート | 書き込む（第37章） |
| `textureDimensions`、`textureNumLevels` | いらない | どこでも | 大きさ、段の数 |

## ストレージテクスチャに使える形式

追加の機能を求めなくても、書き込みに使える主な形式です。

- `rgba8unorm`、`rgba8snorm`、`rgba8uint`、`rgba8sint`
- `rgba16uint`、`rgba16sint`、`rgba16float`
- `r32uint`、`r32sint`、`r32float`
- `rg32uint`、`rg32sint`、`rg32float`
- `rgba32uint`、`rgba32sint`、`rgba32float`

`-srgb`の付く形式は使えません。`bgra8unorm`には、`bgra8unorm-storage`機能が必要です。

同じテクスチャを読み書きする`read_write`は、`r32uint`、`r32sint`、`r32float`で使えます。

## ほかの言語から来た人が、間違えやすいところ

- `select()`は、**偽の値が先**です。
- `i++`は、文としてだけ使えます。`a[i++]`とは書けません。
- `a ? b : c`はありません。`select()`か`if`を使います。
- 型の違う数は、そのままでは計算できません。`f32(i) * 0.5`と書きます。
- 行列の`m[0]`は、1行目ではなく、**1列目**です。
- 構造体の区切りは、セミコロンではなくコンマです。
- 関数の引数には、代入できません。`var x = 引数;`と写してから使います。

## 参考資料

- [WGSL仕様](https://www.w3.org/TR/WGSL/)
- [WebGPU仕様：テクスチャの形式の機能](https://www.w3.org/TR/webgpu/#texture-format-caps)
