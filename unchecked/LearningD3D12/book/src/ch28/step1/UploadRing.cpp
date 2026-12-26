#include "UploadRing.h"

#include "Buffer.h"

#include <cstring>
#include <format>
#include <stdexcept>

UploadRing::UploadRing(const Device& device, UINT64 bytesPerFrame, const wchar_t* name)
    : buffer_(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, bytesPerFrame * FrameRing::Count, name)),
      bytesPerFrame_(bytesPerFrame)
{
    constexpr D3D12_RANGE noRead{}; // CPUからは読まない
    void* data = nullptr;
    device.Check(buffer_->Map(0, &noRead, &data), "ID3D12Resource::Map");
    mapped_ = static_cast<std::byte*>(data); // UPLOADヒープは、対応付けたまま使ってよい
}

void UploadRing::BeginFrame(UINT frameIndex)
{
    position_ = bytesPerFrame_ * frameIndex;
    end_ = position_ + bytesPerFrame_;
}

UploadRing::Block UploadRing::Allocate(UINT64 size, UINT64 alignment)
{
    const UINT64 begin = (position_ + alignment - 1) / alignment * alignment;
    if (begin + size > end_) // はみ出すと、GPUが読んでいる最中の区画を壊す
    {
        throw std::runtime_error(std::format("UploadRing: 1フレームの上限{}バイトを超えました", bytesPerFrame_));
    }
    position_ = begin + size;
    return {mapped_ + begin, buffer_->GetGPUVirtualAddress() + begin};
}

D3D12_GPU_VIRTUAL_ADDRESS UploadRing::WriteBytes(std::span<const std::byte> bytes, UINT64 alignment)
{
    const Block block = Allocate(bytes.size(), alignment);
    std::memcpy(block.cpu, bytes.data(), bytes.size());
    return block.gpu;
}
