# 第36章 GPUパーティクル

## この章で作るもの

26万個の光の粒が、1枚の布のようにつながって波打ちます。マウスを動かすと、その場所の粒が押しのけられ、波が周りに広がっていきます。速く動いている粒は、オレンジ色に光ります。

「1つを読み書きする」にすると、**同じ計算なのに、波の形が段々に乱れます**。

## 前章からの続き

第34章では、計算の結果をCPUへ読み戻しました。第35章では、結果をそのままグラフに描きました。この章では、**計算と描画を毎フレーム繰り返し**、動きのある絵にします。粒の位置は、一度もCPUに戻りません。

## 概念の説明

### 力と速度と位置

たくさんの粒を動かす表現を、**パーティクル**（particle、粒子）と呼びます。1つ1つの粒は、位置と速度を持ち、次の順で少しずつ動きます。

1. 粒にかかる力を求める
2. 力の分だけ、速度を変える
3. 速度の分だけ、位置を変える

この章の粒には、3つの力がかかります。

- 隣の4つの粒と、決まった間隔を保とうとする力（ばね）
- 元の場所に戻ろうとする、弱い力
- マウスから逃げる力

### 読む場所と、書く場所を分ける

ばねの力を求めるには、**隣の粒の位置**が必要です。ここで問題が起きます。

たくさんの粒を同時に計算しているので、隣の粒が**もう動いた後なのか、まだなのか**が分かりません。動いた後の位置を読む粒と、動く前の位置を読む粒が混ざってしまいます。

そこで、バッファーを2つ用意します。片方からは読むだけ、もう片方には書くだけにします。次の回では、役割を入れ替えます。

![2つのバッファーの役割を、1回ごとに入れ替える様子を示した図](images/36_pingpong.svg)

卓球の球のように行き来するので、**ピンポンバッファー**と呼ばれます。どの粒も、必ず「1つ前の時刻の、そろった状態」を読むので、計算の順序に左右されません。

## 実装

### 段階1：粒のデータ

ファイル：`samples/ch36/update.wgsl`

```wgsl
struct Particle {
  position: vec3f,
  velocity: vec3f,
}
```

位置と速度が、それぞれ`vec3f`です。`vec3f`は16バイトごとに置かれるので（第11章）、1つの粒は32バイト、26万個で約8MBです。これを2つ用意します。

既定では、1つのストレージバッファーとして使える大きさは128MiBまでなので、十分に収まります。

### 段階2：力を求めて、動かす

ファイル：`samples/ch36/update.wgsl`

```wgsl
// 受けた力から、少し後の速度と位置を求める
fn advance(particle: Particle, pull: vec3f, cell: vec2i) -> Particle {
  var force = pull * 2500.0;
  force += (findHome(cell) - particle.position) * 1.5;
  let away = particle.position - settings.pointer;
  force += normalize(away + vec3f(0.0, 0.001, 0.0)) * settings.strength * exp(-dot(away, away) * 12.0);
  let velocity = (particle.velocity + force * timeStep) * 0.997;
  return Particle(particle.position + velocity * timeStep, velocity);
}
```

計算は、1回あたり1/120秒と決めています。フレームごとの時間をそのまま使うと、遅いPCでは1回の動きが大きくなり、ばねが行き過ぎて、粒が飛び散ってしまいます。

決まった時間ずつ進め、経過した時間に追い付くまで、繰り返します。

ファイル：`samples/ch36/main.ts`

```ts
    waiting += elapsed;
    while (waiting >= timeStep) {
      waiting -= timeStep;
      computePass.setBindGroup(0, useTwo ? twoGroups[steps % 2] : oneGroup);
      computePass.dispatchWorkgroups(Math.ceil(columns / 8), Math.ceil(rows / 8));
      steps += 1;
    }
```

1フレームに、2回ほど計算します。`dispatchWorkgroups()`を続けて呼ぶと、前の計算が終わってから、次が始まります。バッファーの書き込みが終わるのを待つ処理は、WebGPUが自動で入れます。

### 段階3：隣を読む

ファイル：`samples/ch36/update.wgsl`

```wgsl
@compute @workgroup_size(8, 8)
fn updateTwo(@builtin(global_invocation_id) id: vec3u) {
  let cell = vec2i(id.xy);
  if (!isInside(cell)) {
    return;
  }
  let particle = before[findIndex(cell)];
  var pull = vec3f(0.0);
  for (var i = 0; i < 4; i += 1) {
    let next = cell + neighbors[i];
    if (isInside(next)) {
      // 隣との間が、決まった間隔より離れていれば引き、近ければ押す
      let gap = before[findIndex(next)].position - particle.position;
      pull += gap - (findHome(next) - findHome(cell));
    }
  }
  after[findIndex(cell)] = advance(particle, pull, cell);
}
```

粒は、縦512、横512に並んでいます。自分の位置から、左右と上下の番号を計算します。端の粒には、隣がないことがあるので、`isInside()`で確かめます。

読むのは`before`、書くのは`after`です。

### 段階4：2つのバインドグループを作る

ファイル：`samples/ch36/main.ts`

```ts
  // 偶数回目は0から1へ、奇数回目は1から0へ
  const createTwoGroup = (from: GPUBuffer, to: GPUBuffer): GPUBindGroup =>
    device.createBindGroup({
      label: `${from.label}から${to.label}へ`,
      layout: updateTwo.getBindGroupLayout(0),
      entries: [
        { binding: 0, resource: { buffer: settingsBuffer } },
        { binding: 1, resource: { buffer: from } },
        { binding: 2, resource: { buffer: to } },
      ],
    });
  const twoGroups = [createTwoGroup(first, second), createTwoGroup(second, first)];
```

バッファーの中身をコピーするのではなく、**どちらを読む側にするか**を切り替えます。バインドグループを2つ作っておき、`steps % 2`で選びます。

入れ替えを忘れて、同じバッファーを両方に渡すと、次のエラーになります（Chrome 159）。

```text
[Buffer "粒子0"] usage (Storage(read-write)|Storage(read-only)) includes writable usage and another usage in the same synchronization scope.
```

「同じ範囲の中で、書き込みと、ほかの使い方が混ざっている」という意味です。1回のディスパッチの中で、1つのバッファーを`read`と`read_write`の両方に使うことはできません。

### 段階5：そのまま描く

ファイル：`samples/ch36/draw.wgsl`

```wgsl
@vertex
fn pointVertex(
  @builtin(vertex_index) vertex: u32,
  @builtin(instance_index) index: u32,
) -> Output {
  let corners = array<vec2f, 6>(
    vec2f(-1.0, -1.0), vec2f(1.0, -1.0), vec2f(-1.0, 1.0),
    vec2f(-1.0, 1.0), vec2f(1.0, -1.0), vec2f(1.0, 1.0),
  );
  let corner = corners[vertex];
  let particle = particles[index];
  var position = view.viewProjection * vec4f(particle.position, 1.0);
  // wを掛けておくと、遠近にかかわらず、画面で1.5画素の半径になる
  position += vec4f(corner * 1.5 * view.pixelSize * position.w, 0.0, 0.0);
  let heat = clamp(length(particle.velocity) * 0.9, 0.0, 1.0);
  let color = mix(vec3f(0.01, 0.05, 0.14), vec3f(0.9, 0.35, 0.08), heat);
  return Output(position, corner, color);
}
```

計算で書いたバッファーを、頂点シェーダーが直接読みます。粒ごとに四角形を1つ作るので、`draw(6, count)`です。頂点バッファーはありません。

位置に`position.w`を掛けているのは、後で`w`で割られる分を打ち消すためです（第18章）。遠くの粒も近くの粒も、画面で同じ大きさになります。

ブレンドは、第16章で触れた**加算ブレンド**です。

```ts
            color: { srcFactor: 'one', dstFactor: 'one' },
```

描いた色を、そのまま足していきます。粒が重なるほど明るくなるので、光の表現に向いています。足し算は順序を変えても結果が同じなので、**並べ替えも、深度バッファーもいりません**。

### 段階6：マウスの位置を、空間の位置に直す

ファイル：`samples/ch36/main.ts`

```ts
    const angle = steps * timeStep * 1.5;
    let target: ArrayLike<number> = [Math.cos(angle) * 0.9, 0, Math.sin(angle) * 0.9];
    if (pointer) {
      const far = vec3.transformMat4([...pointer, 1], mat4.inverse(viewProjection));
      const direction = vec3.subtract(far, eye);
      if ((direction[1] ?? 0) < 0) {
        target = vec3.addScaled(eye, direction, -(eye[1] ?? 0) / (direction[1] ?? -1));
      }
    }
    settingsFloats.set(target, 0);
```

画面の点は、空間では、カメラから伸びる1本の線に当たります。線の向きは、射影とビューの**逆行列**で求められます。その線が、高さ0の面と交わる場所が、マウスの指す位置です。

カメラの高さを、線の下がる速さで割ると、交わるまでの長さが分かります。

### 段階7：わざと1つのバッファーにする

「1つを読み書きする」にして、しばらく待ってください。滑らかだった波の縁が、**段々に乱れます**。

ファイル：`samples/ch36/update.wgsl`

```wgsl
// わざと壊れた例：読む場所と書く場所が同じ
@compute @workgroup_size(8, 8)
fn updateOne(@builtin(global_invocation_id) id: vec3u) {
  let cell = vec2i(id.xy);
  if (!isInside(cell)) {
    return;
  }
  let particle = after[findIndex(cell)];
  var pull = vec3f(0.0);
  for (var i = 0; i < 4; i += 1) {
    let next = cell + neighbors[i];
    if (isInside(next)) {
      let gap = after[findIndex(next)].position - particle.position;
      pull += gap - (findHome(next) - findHome(cell));
    }
  }
  after[findIndex(cell)] = advance(particle, pull, cell);
}
```

`var<storage, read_write>`は1つだけなので、エラーにはなりません。しかし、隣の粒が動いた後か前かが、ばらばらです。

段々になるのは、ワークグループが8×8の粒をまとめて計算し、その中と外で、隣の状態が違いやすいためと考えられます。乱れ方はGPUによって変わります。仕様では、ワークグループの実行の順序は決まっていません。

隣を見ない計算、たとえば「それぞれの粒が、自分の位置と速度だけで動く」なら、バッファーは1つで大丈夫です。

## 動作確認

`http://localhost:5173/ch36/`を開き、次のことを確かめます。

1. 粒の面に、円を描いて動く穴が開き、波が広がる
2. マウスを乗せると、マウスの場所から粒が逃げる
3. 「最初から」を押すと、平らな状態に戻る
4. 「1つを読み書きする」にすると、波の縁が乱れる

## うまくいかないとき

### 粒が、あっという間に飛び散る

- **原因**：ばねが強すぎるか、1回の時間が長すぎます。
- **対処**：`2500.0`を小さくするか、1回の時間を短くして回数を増やします。目安として、「ばねの強さ×時間の2乗×8」が4を超えると、飛び散ります。この章では約1.4です。

### 動きが、1フレームおきに行ったり来たりする

- **原因**：描くバッファーの選び方が、計算と食い違っています。最後に書いたほうを描く必要があります。
- **対処**：`drawGroups[steps % 2]`の`steps`が、計算の後の値になっているかを確かめます。

### `'move' is a reserved keyword`と表示される

- **原因**：`move`は、WGSLの予約語です。今は使われていなくても、名前に使えません。
- **対処**：`advance`など、別の名前にします。

### タブを切り替えて戻ると、しばらく止まる

- **原因**：経過した時間の分を、まとめて計算しようとしています。
- **対処**：`Math.min(..., 0.05)`のように、1フレームで進める時間に上限を付けます。

## まとめ

- 粒の位置と速度をGPUに置き、計算も描画もGPUの中で済ませます。
- 隣を読む計算では、読む場所と書く場所を分け、交互に入れ替えます。
- 決まった時間ずつ進めると、フレームレートが変わっても動きが安定します。
- 加算ブレンドなら、並べ替えずに光を重ねられます。

次の章では、テクスチャに書き込むコンピュートシェーダーで、画像を加工します。

## 練習問題

1. **基本**：マウスの力の符号を変えて、粒を引き寄せるようにしてください。
2. **応用**：布の左右の端を、動かないように固定してください。
3. **発展**：隣との力をなくし、マウスに引き寄せられるだけの、自由に飛ぶ粒にしてください。バッファーはいくつ必要ですか。

解答は[answers/36.md](answers/36.md)にあります。

## 参考資料

- [WebGPU仕様：同期の範囲](https://www.w3.org/TR/webgpu/#programming-model-synchronization)
- [GPUComputePassEncoder.dispatchWorkgroups()（MDN）](https://developer.mozilla.org/docs/Web/API/GPUComputePassEncoder/dispatchWorkgroups)
- [WGSL仕様：予約語](https://www.w3.org/TR/WGSL/#reserved-words)
