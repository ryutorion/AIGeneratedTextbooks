#pragma once

#include "Device.h"
#include "GpuMemory.h"
#include "PackedTexture.h"
#include "TextureLoader.h"

#include <windows.h>
#include <d3d12.h>
#include <dstorage.h>
#include <wrl/client.h>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

// 圧縮したデータを展開する場所。GPUが苦手とする形式では、Gpuを選んでもCPUになることがある。
enum class Decompressor
{
    Gpu,
    Cpu,
};

// DirectStorageで読む。ディスクからVRAMまでの受け渡しと展開は、すべて任せる。
class DirectStorageLoader : public TextureLoader
{
public:
    // 設定はプロセスに1つなので、このクラスの物は、同時に1つだけ作ること。
    DirectStorageLoader(const Device& device, GpuMemory& memory, Compression compression, Decompressor decompressor);
    ~DirectStorageLoader() override;

    const char* Name() const override;
    void Add(const std::filesystem::path& path) override;
    void Request(std::size_t index) override;
    std::vector<Result> TakeFinished() override;

private:
    struct Source
    {
        PackedTexture texture;
        Microsoft::WRL::ComPtr<IDStorageFile> file;
    };
    // 送り終わり、完了を待っている物。
    struct Pending
    {
        std::size_t index = 0;
        GpuResource texture;
        UINT64 fenceValue = 0;
    };
    void Run();
    GpuResource Enqueue(std::size_t index);
    [[noreturn]] void ThrowFailure(HRESULT result) const;

    const Device& device_;
    GpuMemory& memory_;
    Compression compression_;
    Decompressor decompressor_;
    Microsoft::WRL::ComPtr<IDStorageFactory1> factory_;
    Microsoft::WRL::ComPtr<IDStorageQueue4> queue_;
    Microsoft::WRL::ComPtr<IDStorageStatusArray> statuses_; // 画像の番号ごとに1つ
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    UINT64 lastSignaled_ = 0;    // 頼むスレッドだけが使う
    std::deque<Source> sources_; // 読んでいる間に増やしても、番地が変わらない

    std::mutex mutex_; // 以下のすべてを守る
    std::condition_variable requested_;
    std::deque<std::size_t> jobs_;
    std::deque<Pending> pending_; // 送った順
    std::exception_ptr error_;
    bool stopping_ = false;

    std::jthread thread_; // 最後に宣言し、上の値がそろってから始める
};
