#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "GpuMemory.h"
#include "TextureFile.h"
#include "TextureLoader.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

// ReadFileと、自分で持つスレッドとコピーキューで読む。OSのキャッシュは通さない。
class ReadFileLoader : public TextureLoader
{
public:
    // threadCount枚までを、同時に読む。1つにつき、24MBのバッファーを使う。
    ReadFileLoader(const Device& device, GpuMemory& memory, std::size_t threadCount);
    ~ReadFileLoader() override;

    const char* Name() const override { return "ReadFile"; }
    void Add(const std::filesystem::path& path) override;
    void Request(std::size_t index) override;
    std::vector<Result> TakeFinished() override;

private:
    // スレッドごとに1つ。すべての物を自分だけで持ち、ほかのスレッドと取り合わない。
    struct Worker
    {
        explicit Worker(const Device& device);

        CommandQueue queue;
        CommandContext commands;
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        std::byte* mapped = nullptr;
    };
    void Run(Worker& worker);
    GpuResource Load(Worker& worker, const TextureFile& file) const;

    const Device& device_;
    GpuMemory& memory_;
    std::deque<Worker> workers_; // 増やしても、番地が変わらない

    std::deque<TextureFile> files_; // 読んでいる間に増やしても、番地が変わらない

    std::mutex mutex_; // 以下のすべてを守る
    std::condition_variable requested_;
    std::deque<std::size_t> jobs_; // 画像の番号
    std::vector<Result> finished_;
    std::exception_ptr error_;
    bool stopping_ = false;

    std::vector<std::jthread> threads_; // 最後に宣言し、上の値より先に終わらせる
};
