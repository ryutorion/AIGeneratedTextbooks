# 付録D WebGL、Direct3D 12との用語対応

ほかのAPIの経験がある人や、ほかのAPIの資料を読む人のための対応表です。1対1で同じとは限りません。「近いもの」として使ってください。

## 用語の対応

| WebGPU | WebGL 2 | Direct3D 12 |
|---|---|---|
| `GPUAdapter` | （なし） | `IDXGIAdapter` |
| `GPUDevice` | `WebGL2RenderingContext` | `ID3D12Device` |
| `GPUQueue` | （見えない） | `ID3D12CommandQueue` |
| `GPUCanvasContext` | キャンバスそのもの | `IDXGISwapChain` |
| コマンドエンコーダー、コマンドバッファー | （なし。命令はすぐ発行） | コマンドリスト |
| レンダーパス | フレームバッファーの設定と`clear()` | `OMSetRenderTargets`、またはレンダーパス |
| レンダーパイプライン | プログラムと、多数の状態の設定 | パイプラインステートオブジェクト（PSO） |
| シェーダーモジュール | `WebGLShader` | コンパイル済みのシェーダー |
| WGSL | GLSL ES | HLSL |
| バインドグループ | 個別の`uniform`、`bindTexture()` | ディスクリプターテーブル |
| パイプラインレイアウト | （なし） | ルートシグネチャ |
| 頂点レイアウト | `vertexAttribPointer()` | 入力レイアウト |
| ユニフォームバッファー | UBO | 定数バッファー（CBV） |
| ストレージバッファー | （なし） | 構造化バッファーなど（SRV、UAV） |
| ストレージテクスチャ | （なし） | UAVのテクスチャ |
| テクスチャビュー | （なし） | SRV、RTV、DSV |
| フラグメントシェーダー | フラグメントシェーダー | ピクセルシェーダー |
| コンピュートシェーダー | （なし） | コンピュートシェーダー |
| ワークグループ | （なし） | スレッドグループ |
| `@workgroup_size` | （なし） | `numthreads` |
| `var<workgroup>` | （なし） | `groupshared` |
| レンダーバンドル | （なし） | バンドル |
| `drawIndirect()` | （なし） | `ExecuteIndirect` |
| クエリセット | `WebGLQuery` | クエリヒープ |
| `writeBuffer()` | `bufferSubData()` | アップロードヒープからのコピー |
| `mapAsync()`で読む | `getBufferSubData()` | リードバックヒープ |
| `setImmediates()`（付録F） | （なし） | ルート定数 |

## WebGLから来た人へ

| 違い | WebGL | WebGPU |
|---|---|---|
| クリップ空間の奥行き | -1から1 | **0から1**（第18章） |
| フレームバッファーの座標の原点 | 左下 | **左上** |
| 状態の持ち方 | 1つの大きな状態を、少しずつ書き換える | パイプラインにまとめ、途中で変えない |
| `uniform`の渡し方 | 名前で1つずつ | バッファーにまとめ、番号で渡す |
| エラー | `getError()`で尋ねる | エラースコープと`uncapturederror`（第7章） |
| MSAA | `antialias: true`で自動 | テクスチャを自分で作る（第22章） |
| ミップマップ | `generateMipmap()` | 自分で作る（第14章） |
| キャンバスの大きさの変更 | 深度なども自動で変わる | 深度バッファーなどを自分で作り直す |

WebGL用の射影行列をそのまま使うと、手前側の半分が切り取られます。奥行きが0から1の版を使ってください。本書で使う`wgpu-matrix`は、0から1の版です。

## Direct3D 12から来た人へ

| 違い | Direct3D 12 | WebGPU |
|---|---|---|
| リソースの状態の切り替え | バリアを自分で書く | **ブラウザーが行う** |
| GPUの完了を待つ管理 | フェンスを自分で使う | 多くの場面で不要。必要なら`onSubmittedWorkDone()` |
| ディスクリプターヒープ | 自分で管理 | 見えない |
| メモリの種類 | ヒープを選ぶ | `usage`から決まる |
| 誤りの検査 | デバッグレイヤーを有効にする | 常に検査される |
| 複数のキュー | 使える | 1つだけ |
| 正規化デバイス座標、テクスチャの原点 | 奥行きは0から1、原点は左上 | 同じ |

Windows版のChromeは、WebGPUの命令を、Direct3D 12の命令に変えて実行します。そのため、付録Eのキャプチャには、右の列の名前が現れます。

WGSLの行列は、列を並べて作り、`行列 * 縦ベクトル`と掛けます。HLSLのコードを写すときは、`mul()`の引数の順序と、行列の並べ方を確かめてください。

## 参考資料

- [WebGPU仕様：座標系](https://www.w3.org/TR/webgpu/#coordinate-systems)
- [WebGPU Fundamentals：WebGPU from WebGL](https://webgpufundamentals.org/webgpu/lessons/webgpu-from-webgl.html)
- [Microsoft Learn：ルートシグネチャ](https://learn.microsoft.com/windows/win32/direct3d12/root-signatures)
- [Microsoft Learn：リソースバリア](https://learn.microsoft.com/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)
