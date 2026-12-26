#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "GpuMemory.h"
#include "TextureFile.h"

#include <windows.h>
#include <d3d12.h>

#include <filesystem>

// firstMip段目から最後までの段を持つテクスチャを、VRAMに作る。中身はまだない。使い方はCommon。
GpuResource CreateTexture(const Device& device, GpuMemory& memory, const TextureInfo& info, UINT firstMip,
                          const wchar_t* name);

// ファイルのfirstMip段目から最後までの中身を、bufferからtextureへ写す命令を記録する。
// bufferの先頭には、firstMip段目の先頭があること。
void RecordTextureUpload(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, const TextureInfo& info,
                         UINT firstMip, ID3D12Resource* buffer);

// ファイルから読んで、転送が終わるまで待つ。読めた後は、どのシェーダーからも読める。
GpuResource LoadTextureFile(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                            const std::filesystem::path& path, UINT firstMip);
