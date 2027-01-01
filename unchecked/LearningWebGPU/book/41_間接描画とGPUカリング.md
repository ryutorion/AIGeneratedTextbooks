# 第41章 間接描画とGPUカリング

## この章で作るもの

広い空間に、2万個の球をばらまきます。カメラに写るのは、その一部だけです。コンピュートシェーダーで**写る球だけを選び**、描いた数を画面に表示します。

「中心だけで調べる」にすると、**画面の端で、大きな球が突然消えます**。

## 前章からの続き

第40章では、描画命令を使い回しました。しかし、画面の外の物体も、すべてGPUに送っています。この章では、描く必要のないものを取り除きます。第35章のアトミック操作を使います。

## 概念の説明

### 視錐台カリング

カメラに写る範囲は、先を切り落としたピラミッドの形をしています。これを**視錐台**（しすいだい、view frustum）と呼びます。この外にある物体は、描いても画面に現れません。

GPUは、画面の外の三角形を、自動で捨ててくれます。ただし、**頂点シェーダーを動かした後**です。1つの球に頂点が300個ほどあれば、外にある1万5千個の球のために、450万回も計算することになります。

物体ごとに、あらかじめ外側かどうかを調べて省くことを、**カリング**（culling、間引き）と呼びます。

### 球で囲んで調べる

複雑な形の物体が写るかどうかを、正確に調べるのは大変です。そこで、物体をすっぽり囲む球を考えます。これを**境界球**（bounding sphere）と呼びます。

視錐台は、上下左右と手前と奥の、6枚の平面で囲まれています。球の中心が、どれか1枚の平面から、**半径より遠く外側にあれば**、絶対に写りません。

![カメラに写る範囲と、境界球の位置による判定の違いを示した図](images/41_sphere.svg)

この方法では、写らないのに「写るかもしれない」と判定することはあります。無駄に描くだけなので、見た目は変わりません。**その逆は、あってはいけません。**

### 間接描画

GPUで選ぶと、「いくつ残ったか」はGPUだけが知っています。CPUに読み戻してから`drawIndexed(..., 個数)`と書くと、第34章で見たように、待ち時間がかかります。

そこで、**個数をバッファーから読んで描く命令**を使います。これを**間接描画**（indirect draw）と呼びます。CPUは「あの紙に書いてある数だけ描いて」と頼むだけで、数を知る必要がありません。

```mermaid
flowchart LR
    A["全物体のデータ"] --> B["コンピュート：写るか調べる"]
    B --> C["写る物体の番号"]
    B --> D["描画の引数：個数"]
    C --> E["drawIndexedIndirect()"]
    D --> E
```

## 実装

### 段階1：6枚の平面を取り出す

ファイル：`samples/ch41/frustum.ts`

```ts
// 射影×ビューの行列から、写る範囲を囲む6枚の平面を取り出す。
// 平面は(x, y, z, w)で表し、点との内積が正なら内側になる
export function extractPlanes(matrix: ArrayLike<number>): Float32Array<ArrayBuffer> {
  const at = (index: number): number => matrix[index] ?? 0;
  const row = (i: number): number[] => [at(i), at(i + 4), at(i + 8), at(i + 12)];
  const [x, y, z, w] = [row(0), row(1), row(2), row(3)];
  const combine = (a: number[], b: number[], sign: number): number[] =>
    a.map((value, i) => value + sign * (b[i] ?? 0));
  const planes = [
    combine(w, x, 1), // 左：-w <= x
    combine(w, x, -1), // 右：x <= w
    combine(w, y, 1), // 下：-w <= y
    combine(w, y, -1), // 上：y <= w
    z, // 手前：0 <= z
    combine(w, z, -1), // 奥：z <= w
  ];
  // 法線の長さを1にすると、内積がそのまま平面までの距離になる
  return new Float32Array(
    planes.flatMap((plane) => {
      const length = Math.hypot(plane[0] ?? 0, plane[1] ?? 0, plane[2] ?? 0);
      return plane.map((value) => value / length);
    }),
  );
}
```

第18章で、射影とビューの行列を掛けた結果が、`-w <= x <= w`などの範囲に入れば、画面に写ると学びました。

この条件を、元の位置の式に書き直すと、平面になります。たとえば`-w <= x`は、`x + w >= 0`です。`x`と`w`は、行列の1行目と4行目から計算されるので、**1行目と4行目を足したもの**が、左の平面を表します。

最後に、法線の長さを1にします。こうしないと、半径と比べられる「距離」になりません。

計算を間違えると、写るはずの物体が消えます。GPUを使わない部分なので、単体テストで確かめます。

ファイル：`tests/ch41-frustum.test.ts`

```ts
test('内積は、平面までの距離になる', () => {
  expect(distances(0, 0, -10)[4]).toBeCloseTo(9, 4);
  expect(distances(0, 0, -10)[5]).toBeCloseTo(90, 2);
  // 45度に傾いた左の平面までの距離
  expect(distances(0, 0, -10)[0]).toBeCloseTo(10 / Math.SQRT2, 4);
});
```

### 段階2：写る物体だけを選ぶ

ファイル：`samples/ch41/cull.wgsl`

```wgsl
fn isVisible(object: Object) -> bool {
  if (settings.mode == 0u) {
    return true;
  }
  // 中心だけで調べる場合は、大きさを0とみなす（わざと壊れた例）
  let radius = select(object.radius, 0.0, settings.mode == 2u);
  for (var i = 0u; i < 6u; i += 1u) {
    let plane = settings.planes[i];
    if (dot(plane.xyz, object.position) + plane.w < -radius) {
      return false;
    }
  }
  return true;
}
```

1枚でも外側にあれば、写りません。6枚すべてを通ったものだけが残ります。

ファイル：`samples/ch41/cull.wgsl`

```wgsl
@compute @workgroup_size(64)
fn cull(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= arrayLength(&objects) || !isVisible(objects[id.x])) {
    return;
  }
  // 足す前の値が返るので、それが自分の書く場所になる
  let place = atomicAdd(&arguments.instanceCount, 1u);
  visible[place] = id.x;
}
```

残った物体の番号を、配列に**隙間なく詰めて**いきます。

`atomicAdd()`は、足す**前**の値を返します。3つの呼び出しが同時に足しても、0、1、2と、必ず違う値を受け取ります。それを自分の書く場所にすれば、重なりません。アトミックでなければ、同じ場所に書いてしまいます（第35章）。

並ぶ順序は、毎回変わるかもしれません。不透明な物体なら、どの順に描いても結果は同じです。

### 段階3：描画の引数

ファイル：`samples/ch41/cull.wgsl`

```wgsl
// drawIndexedIndirect()が読む並び。個数だけを、シェーダーで数える
struct DrawArguments {
  indexCount: u32,
  instanceCount: atomic<u32>,
  firstIndex: u32,
  baseVertex: i32,
  firstInstance: u32,
}
```

ファイル：`samples/ch41/main.ts`

```ts
  // 番号の数、個数、最初の番号、頂点のずらし、最初のインスタンス
  const argumentsData = new Uint32Array([sphere.indices.length, 0, 0, 0, 0]);
  const argumentsBuffer = createBuffer(
    device,
    '描画の引数',
    GPUBufferUsage.INDIRECT | GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_SRC,
    argumentsData,
  );
```

5つの数の並びは、仕様で決められています。`drawIndexed()`の引数と同じ順です。バッファーには、`INDIRECT`の用途が必要です。

2番目の個数だけを、シェーダーが数えます。毎フレーム、0に戻してから始めます。

5番目の「最初のインスタンス」を0以外にするには、`indirect-first-instance`という機能が必要です。この章では、いつも0です。

### 段階4：描く

ファイル：`samples/ch41/main.ts`

```ts
    const cullPass = encoder.beginComputePass({ label: 'カリングのパス' });
    cullPass.setPipeline(cullPipeline);
    cullPass.setBindGroup(0, cullGroup);
    cullPass.dispatchWorkgroups(Math.ceil(objectCount / 64));
    cullPass.end();

    const pass = stage.beginScene(encoder, width, height);
    pass.setPipeline(scenePipeline);
    pass.setBindGroup(0, sceneGroup);
    pass.setVertexBuffer(0, vertexBuffer);
    pass.setIndexBuffer(indexBuffer, 'uint16');
    pass.drawIndexedIndirect(argumentsBuffer, 0);
    pass.end();
```

カリングのパスが終わってから、場面のパスが始まります。シェーダーが書き終えるのを待つ処理は、WebGPUが自動で入れます。

ファイル：`samples/ch41/scene.wgsl`

```wgsl
@vertex
fn vertexMain(
  @location(0) position: vec3f,
  @location(1) normal: vec3f,
  @builtin(instance_index) index: u32,
) -> VertexOutput {
  let object = objects[visible[index]];
  // 球の直径は1なので、2倍すると半径の分の大きさになる
  let world = position * object.radius * 2.0 + object.position;
  return VertexOutput(viewProjection * vec4f(world, 1.0), normal, object.color);
}
```

`instance_index`は、**選ばれた中での**通し番号です。`visible`を見て、本当の物体の番号に直します。

### 段階5：わざと中心だけで調べる

「中心だけで調べる」にして、「カメラを回す」のまま、画面の左右の端を見てください。大きな球が、端に触れたところで**急に消えたり、現れたり**します。

「カメラを回す」のチェックを外して切り替えると、描いた数の差が分かります。筆者の環境では、ある向きで、4684個と4641個でした。43個の球が、写っているのに消えたことになります。

半径を考えに入れれば、直ります。

### 段階6：個数を表示する

描いた数は、確認のために読み戻しています。描くためには必要ありません。

ファイル：`samples/ch41/main.ts`

```ts
  // 描いた個数を、表示のためだけに読み戻す
  const readCount = async (): Promise<void> => {
    await readBuffer.mapAsync(GPUMapMode.READ);
    const count = new Uint32Array(readBuffer.getMappedRange())[1] ?? 0;
    readBuffer.unmap();
    showMessage(`全体：${objectCount}個、描いた数：${count}個`);
    isReading = false;
  };
```

前の読み戻しが終わるまで、次のコピーをしないように、`isReading`で管理しています。マップを待っているバッファーは、コピー先に使えないためです。表示は数フレーム遅れますが、人が見る分には困りません。

## 動作確認

`http://localhost:5173/ch41/`を開き、次のことを確かめます。

1. 球が並び、描いた数が、全体の数よりずっと少ない
2. カメラを回すと、描いた数が変わる
3. 「境界球で調べる」と「すべて描く」で、見た目が変わらない
4. 「中心だけで調べる」にすると、端で大きな球が消える

```powershell
npm test
```

## うまくいかないとき

### 何も表示されない

- **原因1**：`indexCount`を0のままにしています。
- **原因2**：平面の向きが逆で、すべてが外側と判定されています。
- **対処**：「すべて描く」で表示されるなら、平面の計算を疑います。

### 描いた数が、毎フレーム増えていく

- **原因**：個数を0に戻していません。
- **対処**：カリングの前に、引数のバッファーを書き直します。

### 物体が、別の物体の位置に表示される

- **原因**：`visible[index]`を通さずに、`objects[index]`を読んでいます。
- **対処**：番号を読み替えます。

### `indirect`の用途がないというエラーになる

- **原因**：バッファーの`usage`に、`INDIRECT`がありません。
- **対処**：`GPUBufferUsage.INDIRECT`を加えます。

## まとめ

- 写らない物体を省くと、頂点シェーダーの仕事が減ります。
- 境界球と6枚の平面の距離を比べて、写るかどうかを調べます。
- アトミック操作で、残った番号を隙間なく詰めます。
- 間接描画なら、個数をCPUに読み戻さずに描けます。

次の章では、こうした工夫が本当に効いているかを、時間を測って確かめます。

## 練習問題

1. **基本**：大きな球の半径を変えて、「中心だけで調べる」との数の差がどう変わるか見てください。
2. **応用**：カメラから80より遠い球を、描かないようにしてください。
3. **発展**：遠い球を、頂点の少ない形で描くには、何が必要ですか。

解答は[answers/41.md](answers/41.md)にあります。

## 参考資料

- [WebGPU仕様：描画の命令](https://www.w3.org/TR/webgpu/#render-pass-encoder-drawing)
- [GPURenderPassEncoder.drawIndexedIndirect()（MDN）](https://developer.mozilla.org/docs/Web/API/GPURenderPassEncoder/drawIndexedIndirect)
- [WGSL仕様：atomicAdd](https://www.w3.org/TR/WGSL/#atomic-rmw)
