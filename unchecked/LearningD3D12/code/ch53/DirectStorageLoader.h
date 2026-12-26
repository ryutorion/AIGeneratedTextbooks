#pragma once

#include "Device.h"
#include "PackedTexture.h"
#include "TextureLoader.h"

#include <windows.h>
#include <d3d12.h>
#include <dstorage.h>
#include <wrl/client.h>

#include <cstddef>
#include <deque>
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
    DirectStorageLoader(const Device& device, Compression compression, Decompressor decompressor);
    ~DirectStorageLoader() override;

    const char* Name() const override;
    void Add(const std::filesystem::path& path) override;
    void Request(const Job& job) override;
    void Submit() override { queue_->Submit(); }
    void Cancel(std::size_t index) override;
    std::vector<Result> TakeFinished() override;

private:
    struct Source
    {
        PackedTexture texture;
        Microsoft::WRL::ComPtr<IDStorageFile> file;
    };
    // 頼み終わり、完了を待っている物。
    struct Pending
    {
        std::size_t index = 0;
        UINT64 fenceValue = 0; // 取り消すときの目印にも使う
        bool isCancelled = false;
    };
    [[noreturn]] void ThrowFailure(HRESULT result) const;

    const Device& device_;
    Compression compression_;
    Decompressor decompressor_;
    Microsoft::WRL::ComPtr<IDStorageFactory1> factory_;
    Microsoft::WRL::ComPtr<IDStorageQueue4> queue_;
    Microsoft::WRL::ComPtr<IDStorageStatusArray> statuses_; // 画像の番号ごとに1つ
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    UINT64 lastSignaled_ = 0;
    std::vector<Source> sources_;
    std::vector<DSTORAGE_REQUEST> requests_; // 頼む間だけ使う。確保したメモリは残る
    std::deque<Pending> pending_;            // 頼んだ順
};
