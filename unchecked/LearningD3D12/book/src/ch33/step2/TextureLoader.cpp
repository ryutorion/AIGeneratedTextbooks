#include "TextureLoader.h"

#include "Buffer.h"
#include "TextureFile.h"
#include "TextureUpload.h"

#include <stdexcept>
#include <utility>

namespace
{
constexpr UINT64 BufferSize = 24 * 1024 * 1024; // 2048×2048のRGBA8が、縮めた段も含めて収まる
constexpr bool UseFileCache = true;
}

TextureLoader::Worker::Worker(const Device& device)
    : queue(device, D3D12_COMMAND_LIST_TYPE_COPY, L"Loader Queue"),
      commands(device, D3D12_COMMAND_LIST_TYPE_COPY, L"Loader List"),
      buffer(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, BufferSize, L"Loader Buffer"))
{
    constexpr D3D12_RANGE noRead{};
    void* address = nullptr;
    device.Check(buffer->Map(0, &noRead, &address), "ID3D12Resource::Map"); // 壊すまで、つないだままにする
    mapped = static_cast<std::byte*>(address);
}

TextureLoader::TextureLoader(const Device& device, GpuMemory& memory, std::size_t threadCount)
    : device_(device), memory_(memory)
{
    for (std::size_t i = 0; i < threadCount; ++i)
    {
        Worker& worker = workers_.emplace_back(device);
        threads_.emplace_back([this, &worker] { Run(worker); });
    }
}

TextureLoader::~TextureLoader()
{
    {
        const std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    requested_.notify_all();
}

void TextureLoader::Request(std::size_t id, std::filesystem::path path)
{
    {
        const std::scoped_lock lock(mutex_);
        jobs_.push_back({id, std::move(path)});
    }
    requested_.notify_one();
}

std::vector<TextureLoader::Result> TextureLoader::TakeFinished()
{
    const std::scoped_lock lock(mutex_);
    if (const std::exception_ptr error = std::exchange(error_, nullptr))
    {
        std::rethrow_exception(error);
    }
    return std::exchange(finished_, {});
}

void TextureLoader::Run(Worker& worker)
{
    std::unique_lock lock(mutex_);
    while (true)
    {
        requested_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
        if (stopping_)
        {
            return;
        }
        const Job job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock(); // 読んでいる間は、ほかのスレッドが次を取れるようにする
        try
        {
            GpuResource texture = Load(worker, job.path);
            lock.lock();
            finished_.push_back({job.id, std::move(texture)});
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

GpuResource TextureLoader::Load(Worker& worker, const std::filesystem::path& path) const
{
    const TextureFile file(path, UseFileCache);
    const TextureInfo& info = file.Info();
    const UINT64 begin = info.mips[0].offset;
    const UINT64 size = info.fileSize - begin;
    if (size > BufferSize)
    {
        throw std::runtime_error("画像が、読み込み用のバッファーに入りません");
    }
    GpuResource texture = CreateTexture(device_, memory_, info, 0, path.stem().c_str());
    file.Read(begin, {worker.mapped, size});
    RecordTextureUpload(worker.commands.Begin(), texture.Get(), info, 0, worker.buffer.Get());
    worker.queue.Wait(worker.queue.Execute(worker.commands.End())); // 待つのは、このスレッドだけ
    return texture;
}
