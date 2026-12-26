#pragma once

#include <windows.h>
#include <d3d12.h>

#include <string_view>

// Nsight Aftermathで、GPUが止まったときの記録を作る。SDKがない環境でビルドすると、どの関数も何もしない。

// デバイスを作る前に呼ぶ。
void EnableAftermath();

// デバイスを作った直後に呼ぶ。EnableAftermathを呼んでいなければ、何もしない。使えればtrueを返す。
bool StartAftermath(ID3D12Device* device);

// リソースに名前を付けた後に呼ぶ。止まった番地から、名前を引けるようになる。
void NameForAftermath(ID3D12Resource* resource);

// デバイスが失われた後に呼ぶ。記録ができるまで待つ。
void WaitForAftermath();
