# 付録E WindowsでのGPUキャプチャ

**GPUキャプチャ**は、ある1フレームでGPUに送った命令と、そのときのデータを、まるごと記録することです。後から1命令ずつ進めて、途中の画像やバッファーの中身を見られます。

> この付録の手順は、末尾の資料をもとにまとめたものです。筆者の環境では、PIXを導入しての確認をしていません。画面の文言は、版によって異なることがあります。

## いつ使うか

先に、第7章と付録Cの方法を試してください。エラーがなく、色で値を見る方法でも分からないときに、キャプチャが役立ちます。

| 知りたいこと | 道具 |
|---|---|
| 何が間違った設定か | 開発者ツールのコンソール（第7章） |
| どのパスが遅いか | `timestamp-query`（第42章） |
| ある描画の直前と直後の画像、バッファーの中身 | **GPUキャプチャ** |
| JavaScriptのどこが遅いか | 開発者ツールの「パフォーマンス」 |

## PIXとは

PIXは、Microsoftが配布している、Direct3D 12用の調査ツールです。Windows版のChromeとEdgeは、WebGPUの命令をDirect3D 12に変えて実行するので、PIXで記録できます。

## 準備

1. [PIXの配布ページ](https://devblogs.microsoft.com/pix/download/)から、PIXを入手して導入します。
2. Chromeをすべて終了します。ウィンドウを閉じても裏で動き続けることがあるので、タスクマネージャーに`chrome.exe`が残っていないことを確かめます。
3. 調べるサンプルを、`npm run dev`で起動しておきます。

## 記録する

1. PIXを、**管理者として実行**します。時間の情報を取るために必要です。
2. 起動するプログラムを選ぶ画面で、「Launch Win32」のタブを開き、次のように入力します。

| 欄 | 内容 |
|---|---|
| Path to Executable | `C:\Program Files\Google\Chrome\Application\chrome.exe` |
| Working Directory | `C:\Program Files\Google\Chrome\Application` |
| Command Line Arguments | 下の1行 |

```text
--disable-gpu-sandbox --disable-gpu-watchdog --enable-dawn-features=emit_hlsl_debug_symbols,disable_symbol_renaming http://localhost:5173/
```

3. 「Launch for GPU capture」にチェックを入れ、「Launch」を押します。
4. 開いたChromeで、調べるサンプルを表示します。
5. PIXの「GPU Capture」の欄で、記録するフレームの数を2から4にします。ブラウザー自身の描画も一緒に記録されるため、1では、目的の描画が入らないことがあるからです。
6. 記録のボタンを押し、現れた画像を選ぶと、内容が開きます。

| 引数 | 意味 |
|---|---|
| `--disable-gpu-sandbox` | GPUを扱うプロセスの隔離を外し、PIXが入れるようにする |
| `--disable-gpu-watchdog` | 調査中に止まったGPUのプロセスを、異常とみなして終了させない |
| `--enable-dawn-features=...` | シェーダーの変数名を、読める形で残す |

> **注意**：`--disable-gpu-sandbox`は、安全のための仕組みを外します。このChromeでは自分のサンプルだけを開き、調査が終わったら閉じて、いつもの方法で起動し直してください。

## 中身を読む

記録されているのは、WebGPUの命令ではなく、**変換された後のDirect3D 12の命令**です。付録Dの表で読み替えてください。

| 見たいもの | 探す命令 |
|---|---|
| `draw()`、`drawIndexed()` | `DrawInstanced`、`DrawIndexedInstanced` |
| `dispatchWorkgroups()` | `Dispatch` |
| `drawIndirect()` | `ExecuteIndirect` |

自分では書いていない命令も混ざります。リソースの状態の切り替えなど、ブラウザーが補ったものです。

調べる順序の例です。

1. 問題のフレームを開き、書き込み先の画像が、どの描画で崩れたかを探す
2. その描画で使った頂点バッファーとユニフォームバッファーの中身を見る
3. 数値が想定と違えば、TypeScript側の書き込みを疑う
4. 数値が正しければ、シェーダーを疑う

## 印を付けて、探しやすくする

命令が何百もあると、目的の描画を見つけるのが大変です。命令のまとまりに、名前を付けられます。

```ts
const encoder = device.createCommandEncoder({ label: '毎フレームの命令' });
encoder.pushDebugGroup('影');
// 影のパスを記録する
encoder.popDebugGroup();
encoder.pushDebugGroup('ブルーム');
// ブルームのパスを記録する
encoder.popDebugGroup();
```

`pushDebugGroup()`と`popDebugGroup()`の数は、必ずそろえます。パスの中でも使えます。

この名前をPIXに表示するには、`WinPixEventRuntime.dll`を、Chromeの版のフォルダーに置く必要があります。手順は、末尾の資料にあります。Chromeが更新されるたびに、置き直しが必要です。

## うまくいかないとき

| 症状 | 確かめること |
|---|---|
| 「No target process has been selected」と出る | Chromeが裏で動いたままになっている。すべて終了してから、PIXで起動し直す |
| 時間の情報が出ず、権限のエラーになる | PIXを管理者として実行しているか |
| 自分の描画が見つからない | 記録するフレームの数を増やす。サンプルを、動き続ける状態にする |

## 参考資料

- [Toji.dev：Profiling WebGPU with PIX](https://toji.dev/webgpu-profiling/pix)
- [PIX on Windows：GPU Captures](https://devblogs.microsoft.com/pix/gpu-captures/)
