#include "ReadFileLoader.h"

#include "Buffer.h"
#include "TextureUpload.h"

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

ReadFileLoader::ReadFileLoader(const Device& device, GpuMemory& memory, std::size_t threadCount)
    : device_(device), memory_(memory)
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

void ReadFileLoader::Request(std::size_t index)
{
    {
        const std::scoped_lock lock(mutex_);
        jobs_.push_back(index);
    }
    requested_.notify_one();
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
        const std::size_t index = jobs_.front();
        const TextureFile& file = files_[index];
        jobs_.pop_front();
        lock.unlock(); // 読んでいる間は、ほかのスレッドが次を取れるようにする
        try
        {
            GpuResource texture = Load(worker, file);
            lock.lock();
            finished_.push_back({index, std::move(texture)});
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

GpuResource ReadFileLoader::Load(Worker& worker, const TextureFile& file) const
{
    const TextureInfo& info = file.Info();
    const UINT64 begin = info.mips[0].offset;
    GpuResource texture = CreateTexture(device_, memory_, info, 0, L"Picture");
    file.Read(begin, {worker.mapped, info.fileSize - begin});
    RecordTextureUpload(worker.commands.Begin(), texture.Get(), info, 0, worker.buffer.Get());
    worker.queue.Wait(worker.queue.Execute(worker.commands.End())); // 待つのは、このスレッドだけ
    return texture;
}
