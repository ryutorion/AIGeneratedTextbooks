#pragma once

#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>

#ifdef _DEBUG
inline constexpr bool UseDebugLayer = true;
#else
inline constexpr bool UseDebugLayer = false;
#endif

// シェーダーの中まで調べる。とても遅いので、章の終わりなどにtrueにして確かめる。
inline constexpr bool UseGpuValidation = false;

// デバイスを作る前に呼ぶ。後から呼ぶと、作ったデバイスが使えなくなる。
void EnableDebugLayer();

// デバイスを作った直後に呼ぶ。警告以上のメッセージを、発生した時点でコンソールに出す。
// 戻り値は、FinishDebugLayerに渡す登録番号。
DWORD StartDebugMessages(ID3D12Device* device);

// デバイスへの参照がlastだけになってから呼ぶ。解放し忘れたオブジェクトと、メッセージの数を表示する。
void FinishDebugLayer(ID3D12DebugDevice* last, DWORD cookie);
