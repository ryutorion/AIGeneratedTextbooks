#include "ReadFileLoader.h"

#include "Buffer.h"
#include "TextureUpload.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace
{
constexpr UINT64 BufferSize = 24 * 1024 * 1024; // 2048×2048のRGBA8が、縮めた段も含めて収まる
}

ReadFileLoader::Worker::Worker(const Device& device)
    : queue(device, D3D12_COMMAND_LIST_TYPE_COPY, L"Loader Queue"),
      commands(device, D3D12_COMMAND_LIST_TYPE_COPY, L"Loader List"),
      buffer(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, BufferSize, L"Loader Buffer"))
{
    constexpr D3D12_RANGE noRead{};
    void* address = nullptr;
    device.Check(buffer->Map(0, &noRead, &address), "ID3D12Resource::Map"); // 壊すまで、つないだままにする
    mapped = static_cast<std::byte*>(address);
}

ReadFileLoader::ReadFileLoader(const Device& device, std::size_t threadCount) : device_(device)
{
    for (std::size_t i = 0; i < threadCount; ++i)
    {
        Worker& worker = workers_.emplace_back(device);
        threads_.emplace_back([this, &worker] { Run(worker); });
    }
}

ReadFileLoader::~ReadFileLoader()
{
    {
        const std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    requested_.notify_all();
}

void ReadFileLoader::Add(const std::filesystem::path& path)
{
    const TextureFile& file = files_.emplace_back(path, false);
    if (file.Info().fileSize - file.Info().mips[0].offset > BufferSize)
    {
        throw std::runtime_error("画像が、読み込み用のバッファーに入りません");
    }
}

void ReadFileLoader::Request(const Job& job)
{
    const std::scoped_lock lock(mutex_);
    jobs_.push_back(job);
}

void ReadFileLoader::Cancel(std::size_t index)
{
    const std::scoped_lock lock(mutex_);
    const auto job = std::ranges::find(jobs_, index, &Job::index);
    if (job != jobs_.end()) // 始めた物は、最後まで読む
    {
        jobs_.erase(job);
        finished_.push_back({index, true});
    }
}

std::vector<ReadFileLoader::Result> ReadFileLoader::TakeFinished()
{
    const std::scoped_lock lock(mutex_);
    if (const std::exception_ptr error = std::exchange(error_, nullptr))
    {
        std::rethrow_exception(error);
    }
    return std::exchange(finished_, {});
}

void ReadFileLoader::Run(Worker& worker)
{
    std::unique_lock lock(mutex_);
    while (true)
    {
        requested_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
        if (stopping_)
        {
            return;
        }
        const Job job = jobs_.front();
        jobs_.pop_front();
        lock.unlock(); // 読んでいる間は、ほかのスレッドが次を取れるようにする
        try
        {
            Load(worker, job);
            lock.lock();
            finished_.push_back({job.index, false});
        }
        catch (...)
        {
            if (!lock.owns_lock())
            {
                lock.lock();
            }
            error_ = std::current_exception();
        }
    }
}

void ReadFileLoader::Load(Worker& worker, const Job& job) const
{
    const TextureFile& file = files_[job.index];
    const TextureInfo& info = file.Info();
    const TextureMip& last = info.mips[job.firstMip + job.mipCount - 1];
    // キャッシュを通さないので、4096の倍数の位置から、4096の倍数だけ読む。
    const UINT64 begin = info.mips[job.firstMip].offset / TextureFile::Alignment * TextureFile::Alignment;
    const UINT64 end = (last.offset + last.size + TextureFile::Alignment - 1) / TextureFile::Alignment * TextureFile::Alignment;
    file.Read(begin, {worker.mapped, end - begin});
    RecordTextureUpload(worker.commands.Begin(), job.texture, info, job.firstMip, job.mipCount, worker.buffer.Get(), begin);
    device_.Check(worker.queue.Get()->Wait(job.fence, job.fenceValue), "ID3D12CommandQueue::Wait"); // GPUの側で待つ
    worker.queue.Wait(worker.queue.Execute(worker.commands.End())); // 待つのは、このスレッドだけ
}
