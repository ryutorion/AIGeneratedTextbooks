# 第32章 glTFローダーを作る（1）形状と階層

## この章で作るもの

ファイルから、ロボットのモデルを読み込んで表示します。腕を振り、首を回します。腕を動かすと、ひじと手も一緒に付いてきます。

「親の変換」を「無視する」にすると、**すべての部品が、足元に集まって重なります**。

また、ローダーの単体テストを書き、画面を見なくても、読み取りが正しいことを確かめられるようにします。

## 前章からの続き

第5部までは、球と立方体をプログラムで作っていました。複雑な形は、Blenderなどのソフトウェアで作り、ファイルから読み込みます。この章では形と部品の並びを、次の第33章では材質とテクスチャを扱います。

## 概念の説明

### glTFとGLB

**glTF**は、3Dのモデルを受け渡すための標準的な形式です。Khronos Groupが仕様を決めていて、多くのソフトウェアが対応しています。データの並びがGPUに渡しやすく、材質の表し方が第28章と同じなので、本書の知識がそのまま使えます。

glTFには、2つの保存方法があります。

- `.gltf`：説明書きのJSONと、数値や画像が別々のファイル
- `.glb`：すべてを1つにまとめたファイル

この章では、扱いやすい`.glb`だけを読みます。

### GLBの中身

![GLBファイルの並びと、アクセサーがバッファービューを通してバイナリーを指す関係の図](images/32_glb.svg)

ファイルは、JSONとバイナリーの2つの部分に分かれています。JSONには、「位置の数値は、バイナリーのどこに、どんな型で、何個あるか」という説明が書かれています。

- **アクセサー**（accessor）：値の型、個数、並び方。第8章の`format`と`offset`に当たる
- **バッファービュー**（buffer view）：バイナリーの範囲と、要素の間隔。第8章の`arrayStride`に当たる

### ノードの階層

ロボットの手は、ひじに付き、ひじは肩に、肩は胴体に付いています。この関係を、親と子の**木**で表します。1つ1つを**ノード**（node）と呼びます。

```mermaid
flowchart TD
    A["胴体"] --> B["頭"] --> C["右目、左目"]
    A --> D["右肩"] --> E["右ひじ"] --> F["右手"]
    A --> G["左肩"] --> H["左ひじ"] --> I["左手"]
    A --> J["右足、左足"]
```

ノードの位置と向きは、**親から見た値**で書かれています。「手は、ひじから0.56だけ下」という具合です。ひじが動いても、この値は変わりません。

画面に描くには、世界の中での位置が必要です。根元から順に、親の行列を掛けていきます。

```text
手の行列 = 胴体 × 右肩 × 右ひじ × 手
```

第18章の公転と自転で、地球の行列に月の行列を掛けたのと、同じ考え方です。

## 実装

### 段階1：モデルを用意する

`samples/ch32/robot.glb`は、次のコマンドで作ったものです。初めから置いてあるので、実行しなくてもかまいません。

```powershell
node tools/make-robot.mjs
```

あとで自分のモデルに差し替えるときは、Blenderの「ファイル」→「エクスポート」→「glTF 2.0」で、形式を「glTF バイナリ（.glb）」にします。

### 段階2：GLBを、2つの部分に分ける

ファイル：`samples/ch32/gltf.ts`

```ts
// ファイルを、JSONの部分とバイナリーの部分に分ける
export function parseGlb(file: ArrayBuffer): Glb {
  const view = new DataView(file);
  if (view.byteLength < 20 || view.getUint32(0, true) !== 0x46546c67) {
    throw new Error('GLBファイルではありません。');
  }
  if (view.getUint32(4, true) !== 2) {
    throw new Error('対応しているのは、glTF 2.0のGLBだけです。');
  }
  let json: GltfJson | undefined;
  let binary = new DataView(new ArrayBuffer(0));
  let at = 12;
  while (at + 8 <= view.byteLength) {
    const length = view.getUint32(at, true);
    const type = view.getUint32(at + 4, true);
    const bytes = new Uint8Array(file, at + 8, length);
    if (type === 0x4e4f534a) {
      json = JSON.parse(new TextDecoder().decode(bytes));
    } else if (type === 0x004e4942) {
      binary = new DataView(file, at + 8, length);
    }
    at += 8 + length;
  }
  if (!json) {
    throw new Error('GLBの中にJSONがありません。');
  }
  if (json.extensionsRequired?.length) {
    throw new Error(`未対応の拡張が必要です：${json.extensionsRequired.join('、')}`);
  }
  return { json, binary };
}
```

`DataView`は、バイト列の好きな位置から、型を指定して値を読む道具です。2番目の引数の`true`は、**リトルエンディアン**（小さい桁が先）で読むという指定です。glTFの数値は、必ずこの並びです。

`0x46546c67`は、ファイルの先頭の4文字「glTF」を、数として読んだ値です。違うファイルを渡されたとき、意味の分からない失敗をする前に、理由を伝えて止められます。

`extensionsRequired`は、「この拡張に対応していないと、正しく表示できない」という一覧です。圧縮された形状などで使われます。対応していないものがあれば、エラーにします。

### 段階3：アクセサーの値を取り出す

ファイル：`samples/ch32/gltf.ts`

```ts
// componentTypeごとの、バイト数、読み方、正規化で割る数
type Reader = { bytes: number; read: (view: DataView, at: number) => number; max: number };
const readers: Record<number, Reader> = {
  5120: { bytes: 1, read: (view, at) => view.getInt8(at), max: 127 },
  5121: { bytes: 1, read: (view, at) => view.getUint8(at), max: 255 },
  5122: { bytes: 2, read: (view, at) => view.getInt16(at, true), max: 32767 },
  5123: { bytes: 2, read: (view, at) => view.getUint16(at, true), max: 65535 },
  5125: { bytes: 4, read: (view, at) => view.getUint32(at, true), max: 1 },
  5126: { bytes: 4, read: (view, at) => view.getFloat32(at, true), max: 1 },
};

// アクセサーが指す値を、詰めた配列に取り出す
```

ファイル：`samples/ch32/gltf.ts`

```ts
// アクセサーが指す値を、詰めた配列に取り出す
export function readAccessor(glb: Glb, index: number): { values: number[]; size: number } {
  const accessor = pick(glb.json.accessors, index, 'accessors');
  const reader = readers[accessor.componentType];
  const size = componentCounts[accessor.type];
  if (!reader || !size) {
    throw new Error(`未対応のアクセサーです：${accessor.componentType}、${accessor.type}`);
  }
  const values = new Array<number>(accessor.count * size).fill(0);
  if (accessor.bufferView === undefined) {
    return { values, size };
  }
  const bufferView = pick(glb.json.bufferViews, accessor.bufferView, 'bufferViews');
  const start = (bufferView.byteOffset ?? 0) + (accessor.byteOffset ?? 0);
  const stride = bufferView.byteStride ?? size * reader.bytes;
  for (let i = 0; i < accessor.count; i += 1) {
    for (let j = 0; j < size; j += 1) {
      const value = reader.read(glb.binary, start + i * stride + j * reader.bytes);
      values[i * size + j] = accessor.normalized ? Math.max(value / reader.max, -1) : value;
    }
  }
  return { values, size };
}
```

`componentType`は、数値の型を表す番号です。5126が`float32`、5123が`uint16`です。番号は、OpenGLから受け継いだものです。

気を付ける点が3つあります。

- **`byteOffset`は2つある**：バッファービューの開始位置と、アクセサーの中での位置を、足します。
- **`byteStride`があれば、それが間隔**：なければ、値が詰まって並んでいます。
- **`normalized`**：整数を、0から1（または-1から1）の小数として使うという印です。

`Float32Array`を直接バイナリーに重ねれば速く読めますが、間隔が空いているデータや、型の違うデータを読めません。この章では、分かりやすさを優先して、1つずつ読みます。

### 段階4：頂点とインデックスを、GPUに渡せる形にする

ファイル：`samples/ch32/gltf.ts`

```ts
function readPrimitive(glb: Glb, primitive: Primitive): MeshData {
  const { POSITION, NORMAL } = primitive.attributes;
  if ((primitive.mode ?? 4) !== 4 || POSITION === undefined || NORMAL === undefined) {
    throw new Error('対応しているのは、位置と法線を持つ三角形のリストだけです。');
  }
  const positions = readAccessor(glb, POSITION).values;
  const normals = readAccessor(glb, NORMAL).values;
  const vertexCount = positions.length / 3;
  const vertices = new Float32Array(vertexCount * 6);
  for (let i = 0; i < vertexCount; i += 1) {
    vertices.set(positions.slice(i * 3, i * 3 + 3), i * 6);
    vertices.set(normals.slice(i * 3, i * 3 + 3), i * 6 + 3);
  }
  const order =
    primitive.indices === undefined
      ? Array.from({ length: vertexCount }, (_, i) => i)
      : readAccessor(glb, primitive.indices).values;
  const material =
    primitive.material === undefined ? {} : pick(glb.json.materials, primitive.material, 'materials');
  const pbr = material.pbrMetallicRoughness ?? {};
  return {
    vertices,
    ...packIndices(order, vertexCount),
    indexCount: order.length,
    baseColor: pbr.baseColorFactor ?? [1, 1, 1, 1],
    metallic: pbr.metallicFactor ?? 1,
    roughness: pbr.roughnessFactor ?? 1,
  };
}
```

glTFの1つの**メッシュ**（mesh）は、いくつかの**プリミティブ**（primitive）に分かれます。材質が変わるところで分けられていて、1つのプリミティブが、1回の描画に当たります。

項目が省略されているときの値は、仕様で決められています。たとえば、`metallicFactor`の既定値は、0ではなく**1**です。

ファイル：`samples/ch32/gltf.ts`

```ts
// 頂点が65535個以下なら16ビット、それより多ければ32ビットのインデックスにする
export function packIndices(values: number[], vertexCount: number) {
  if (vertexCount > 65535) {
    return { indices: new Uint32Array(values), indexFormat: 'uint32' as const };
  }
  const indices = new Uint16Array(values.length + (values.length % 2));
  indices.set(values);
  return { indices, indexFormat: 'uint16' as const };
}
```

第9章のとおり、`uint16`のほうが、データが半分で済みます。個数が奇数なら、4バイト単位で書けるように1つ分広げます。実際に使う個数は、`indexCount`で別に覚えます。

### 段階5：親から順に、行列を掛ける

ファイル：`samples/ch32/gltf.ts`

```ts
// ノード自身の、移動・回転・拡大を1つの行列にする
export function localMatrix(node: GltfNode): Float32Array {
  if (node.matrix) {
    return new Float32Array(node.matrix);
  }
  const matrix = new Float32Array(16);
  mat4.fromQuat(node.rotation ?? [0, 0, 0, 1], matrix);
  mat4.scale(matrix, node.scale ?? [1, 1, 1], matrix);
  mat4.setTranslation(matrix, node.translation ?? [0, 0, 0], matrix);
  return matrix;
}
```

ノードの変換は、移動（translation）、回転（rotation）、拡大（scale）に分けて書かれています。掛ける順は、仕様で「移動×回転×拡大」と決められています。

回転は、**クォータニオン**（quaternion）という、4つの数で書かれています。「ある軸の周りに、ある角度だけ回す」を、4つの数にしたものです。第20章で触れたように、真上を向いても破綻しません。回転の途中を滑らかにつなぐのも得意です。中身の計算は、ライブラリに任せます。

ファイル：`samples/ch32/gltf.ts`

```ts
// 場面の根元から順に、親の行列を掛けながら、全ノードの行列を求める
export function worldMatrices(glb: Glb, useParent = true): Map<number, Float32Array> {
  const result = new Map<number, Float32Array>();
  const visit = (index: number, parent: Float32Array): void => {
    const node = pick(glb.json.nodes, index, 'nodes');
    const world = new Float32Array(16);
    mat4.multiply(useParent ? parent : mat4.identity(), localMatrix(node), world);
    result.set(index, world);
    for (const child of node.children ?? []) {
      visit(child, world);
    }
  };
  const scene = pick(glb.json.scenes, glb.json.scene ?? 0, 'scenes');
  for (const root of scene.nodes ?? []) {
    visit(root, new Float32Array(mat4.identity()));
  }
  return result;
}
```

子を調べるときに、自分の行列を渡します。自分自身を呼ぶ関数（再帰）にすると、木の深さがどれだけあっても、同じコードで済みます。

### 段階6：描く

ファイル：`samples/ch32/main.ts`

```ts
  // ノードとメッシュの組を、描く順に並べる
  const draws = [...worldMatrices(glb).keys()].flatMap((node) => {
    const mesh = nodes[node]?.mesh;
    return mesh === undefined ? [] : (meshes[mesh] ?? []).map((part) => ({ node, part }));
  });
```

同じメッシュを、複数のノードが使うことがあります。ロボットでは、左右の腕や足が、同じ箱を使っています。頂点バッファーは1つだけ作り、行列だけを変えて描きます。

ファイル：`samples/ch32/main.ts`

```ts
    draws.forEach(({ part }, i) => {
      pass.setVertexBuffer(0, part.vertexBuffer);
      pass.setIndexBuffer(part.indexBuffer, part.indexFormat);
      pass.drawIndexed(part.indexCount, 1, 0, 0, i);
    });
```

`drawIndexed()`の5番目の引数（最初のインスタンスの番号）で、行列の番号を渡しています。シェーダーは、第25章と同じように、ストレージバッファーから自分の番号の行列を読みます。

動かすには、ノードの`rotation`を書き換えて、行列を計算し直すだけです。

ファイル：`samples/ch32/main.ts`

```ts
// 名前で選んだ部品を、時間に合わせて回す
function moveRobot(nodes: GltfNode[], time: number): void {
  const turn = (name: string, x: number, y: number): void => {
    const node = nodes.find((item) => item.name === name);
    if (node) {
      node.rotation = [...quat.fromEuler(x, y, 0, 'xyz')];
    }
  };
  turn('胴体', 0, Math.sin(time * 0.5) * 0.4);
  turn('頭', 0, Math.sin(time * 1.3) * 0.6);
  turn('右肩', Math.sin(time * 2) * 0.8, 0);
  turn('左肩', -Math.sin(time * 2) * 0.8, 0);
  turn('右ひじ', -0.6 - 0.4 * Math.sin(time * 2), 0);
  turn('左ひじ', -0.6 + 0.4 * Math.sin(time * 2), 0);
}
```

### 段階7：わざと親を無視する

「親の変換」を「無視する」にします。**腕も頭も、原点の近くに重なります。**

ノードに書かれた値は、親から見た位置だからです。「手は、ひじから0.56だけ下」という値を、世界の位置として使うと、原点から0.56だけ下になります。

部品が原点に集まっていたら、階層を無視しています。部品が離れた場所に飛んでいたら、掛ける順序が逆です。

### 段階8：テストで確かめる

ファイルを読むプログラムは、画面に出る結果だけを見ていると、どこで間違えたのか分かりにくいものです。小さなデータを作って、1つずつ確かめます。

ファイル：`tests/ch32-gltf.test.ts`

```ts
test('交互に並んだデータを、間隔に従って読む', () => {
  const binary = new Float32Array([1, 2, 3, 0, 0, 1, 4, 5, 6, 0, 1, 0]).buffer;
  const accessor = { bufferView: 0, componentType: 5126, count: 2, type: 'VEC3' };
  const json = {
    asset,
    bufferViews: [{ buffer: 0, byteLength: 48, byteStride: 24 }],
    accessors: [accessor, { ...accessor, byteOffset: 12 }],
  };
  const glb = parseGlb(buildGlb(json, binary));
  expect(readAccessor(glb, 0).values).toEqual([1, 2, 3, 4, 5, 6]);
  expect(readAccessor(glb, 1).values).toEqual([0, 0, 1, 0, 1, 0]);
});
```

ファイル：`tests/ch32-gltf.test.ts`

```ts
test('子の位置には、親の拡大と移動が効く', () => {
  const json = {
    asset,
    scenes: [{ nodes: [0] }],
    nodes: [
      { translation: [10, 0, 0], scale: [2, 2, 2], children: [1] },
      { translation: [1, 0, 0] },
    ],
  };
  const glb = parseGlb(buildGlb(json, new ArrayBuffer(0)));
  expect(worldMatrices(glb).get(1)?.[12]).toBe(12);
  expect(worldMatrices(glb, false).get(1)?.[12]).toBe(1);
});
```

親が10の位置にあり、2倍に拡大されているとき、親から1の位置にある子は、`10 + 2 × 1`で12に来ます。

GPUを使わない部分を、GPUから切り離しておくと、このようにテストできます。`gltf.ts`には、`device`が一度も出てきません。

## 動作確認

`http://localhost:5173/ch32/`を開き、次のことを確かめます。

1. ロボットが表示され、腕と首が動く
2. 腕が動くと、ひじと手も一緒に動く
3. 画面に「ノード24個、メッシュ5個、描画18回」と表示される
4. 「無視する」にすると、部品が足元に集まる

```powershell
npm test
```

## うまくいかないとき

### 「GLBファイルではありません」と表示される

- **原因**：`.gltf`を渡しているか、ファイルが見つからず、代わりにHTMLが返っています。
- **対処**：開発者ツールの「ネットワーク」で、URLと応答の中身を確かめます。

### 形が、とげのように飛び出す

- **原因**：`byteStride`を無視しているか、インデックスの型を間違えています。
- **対処**：初めの数個の位置を`console.log()`で表示し、Blenderで見た大きさと比べます。

### 「未対応の拡張が必要です」と表示される

- **原因**：DracoやMeshoptで圧縮されたモデルなどです。
- **対処**：書き出すときに、圧縮を外します。

### モデルが、とても大きいか、小さくて見えない

- **原因**：モデルを作ったときの単位が違います。glTFの単位はメートルです。
- **対処**：書き出すときの拡大率を確かめます。第44章では、大きさに合わせてカメラを動かします。

## まとめ

- GLBは、JSONとバイナリーを1つにまとめたファイルです。
- アクセサーとバッファービューから、数値の場所と読み方を調べます。
- ノードの位置は親から見た値なので、根元から順に行列を掛けます。
- 同じメッシュを、複数のノードで使い回せます。
- ファイルを読む部分は、GPUから切り離してテストします。

次の章では、テクスチャと材質を読み込みます。

## 練習問題

1. **基本**：ロボットの腕を、もっと大きく振らせてください。
2. **応用**：ロボットを3体並べてください。頂点バッファーを増やさずに済みますか。
3. **発展**：全部品の頂点を調べ、モデル全体を囲む箱（最小と最大の位置）を求めてください。

解答は[answers/32.md](answers/32.md)にあります。

## 参考資料

- [glTF 2.0仕様：GLBファイル形式](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#glb-file-format-specification)
- [glTF 2.0仕様：アクセサー](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#accessors)
- [glTF 2.0仕様：変換](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#transformations)
- [DataView（MDN）](https://developer.mozilla.org/docs/Web/JavaScript/Reference/Global_Objects/DataView)
