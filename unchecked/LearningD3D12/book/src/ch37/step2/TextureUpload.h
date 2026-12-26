#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "TextureFile.h"

#include <windows.h>
#include <d3d12.h>

// ファイルのfirstMip段目からmipCount段分を、bufferからtextureの同じ段へ写す命令を記録する。
// bufferの先頭には、ファイルのbufferBegin番目のバイトがあること。
void RecordTextureUpload(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, const TextureInfo& info,
                         UINT firstMip, UINT mipCount, ID3D12Resource* buffer, UINT64 bufferBegin);

// ファイルのfirstMip段目から最後までを読み、textureの同じ段へ写す。終わるまで待つ。
void UploadTextureFile(const Device& device, CommandQueue& queue, CommandContext& commands, const TextureFile& file,
                       UINT firstMip, ID3D12Resource* texture);
