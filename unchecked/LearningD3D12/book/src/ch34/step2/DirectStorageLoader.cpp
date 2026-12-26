#include "DirectStorageLoader.h"

#include "Text.h"
#include "TextureUpload.h"

#include <format>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
constexpr UINT32 StagingSize = 64 * 1024 * 1024; // 途中の置き場。大きくすると、同時に多くを読める
constexpr UINT64 RequestSize = 256 * 1024;       // 1回で読む量の上限
constexpr UINT32 MaxFiles = 256;
}

DirectStorageLoader::DirectStorageLoader(const Device& device, GpuMemory& memory) : device_(device), memory_(memory)
{
    device.Check(DStorageGetFactory(IID_PPV_ARGS(&factory_)), "DStorageGetFactory");
#ifdef _DEBUG
    factory_->SetDebugFlags(DSTORAGE_DEBUG_SHOW_ERRORS); // 使い方の間違いを、デバッガーの出力に書く
#endif
    device.Check(factory_->SetStagingBufferSize(StagingSize), "IDStorageFactory::SetStagingBufferSize");
    const DSTORAGE_QUEUE_DESC1 desc{
        .SourceType = DSTORAGE_REQUEST_SOURCE_FILE,
        .Capacity = DSTORAGE_MAX_QUEUE_CAPACITY,
        .Priority = DSTORAGE_PRIORITY_NORMAL,
        .Name = "Picture Queue",
        .Device = device.Get(),
        .CompressionFormat = DSTORAGE_COMPRESSION_FORMAT_NONE,
    };
    device.Check(factory_->CreateQueue1(&desc, IID_PPV_ARGS(&queue_)), "IDStorageFactory1::CreateQueue1");
    device.Check(factory_->CreateStatusArray(MaxFiles, "Picture Status", IID_PPV_ARGS(&statuses_)),
                 "IDStorageFactory::CreateStatusArray");
    device.Check(device.Get()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");
    device.Check(fence_->SetName(L"DirectStorage Fence"), "ID3D12Fence::SetName");
    thread_ = std::jthread([this] { Run(); });
}

DirectStorageLoader::~DirectStorageLoader()
{
    {
        const std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    requested_.notify_all();
    thread_.join();
    queue_->Submit();
    if (lastSignaled_ > 0)
    {
        fence_->SetEventOnCompletion(lastSignaled_, nullptr); // 書き込み先のテクスチャを壊す前に、終わりまで待つ
    }
}

void DirectStorageLoader::Add(const std::filesystem::path& path)
{
    if (sources_.size() == MaxFiles)
    {
        throw std::length_error("画像の数が多すぎます");
    }
    Source source{.info = TextureFile(path).Info()};
    device_.Check(factory_->OpenFile(path.c_str(), IID_PPV_ARGS(&source.file)), "IDStorageFactory::OpenFile");
    sources_.push_back(std::move(source));
}

void DirectStorageLoader::Request(std::size_t index)
{
    {
        const std::scoped_lock lock(mutex_);
        jobs_.push_back(index);
    }
    requested_.notify_one();
}

// 頼むだけのスレッド。テクスチャを作る時間で、描画を止めないために分けている。
void DirectStorageLoader::Run()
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
        jobs_.pop_front();
        const bool isLast = jobs_.empty();
        lock.unlock();
        try
        {
            GpuResource texture = Enqueue(index);
            if (isLast)
            {
                queue_->Submit(); // 続けて頼む物がなくなったら、始めてもらう
            }
            lock.lock();
            pending_.push_back({index, std::move(texture), lastSignaled_});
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

GpuResource DirectStorageLoader::Enqueue(std::size_t index)
{
    const Source& source = sources_[index];
    GpuResource texture = CreateTexture(device_, memory_, source.info, 0, L"Picture");
    for (const TextureChunk& chunk : SplitTexture(source.info, RequestSize))
    {
        DSTORAGE_REQUEST request{
            .Options = {.SourceType = DSTORAGE_REQUEST_SOURCE_FILE},
            .Source = {.File = {.Source = source.file.Get(),
                                .Offset = chunk.offset,
                                .Size = static_cast<UINT32>(chunk.size)}},
        };
        if (chunk.firstMip + chunk.mipCount == source.info.mipCount)
        {
            // 残りの段を、まとめて1回で書く。
            request.Options.DestinationType = DSTORAGE_REQUEST_DESTINATION_MULTIPLE_SUBRESOURCES;
            request.Destination.MultipleSubresources = {.Resource = texture.Get(), .FirstSubresource = chunk.firstMip};
        }
        else
        {
            request.Options.DestinationType = DSTORAGE_REQUEST_DESTINATION_TEXTURE_REGION;
            request.Destination.Texture = {
                .Resource = texture.Get(),
                .SubresourceIndex = chunk.firstMip,
                .Region = {.top = chunk.firstRow,
                           .right = source.info.mips[chunk.firstMip].width,
                           .bottom = chunk.firstRow + chunk.rowCount,
                           .back = 1},
            };
        }
        queue_->EnqueueRequest(&request);
    }
    queue_->EnqueueStatus(statuses_.Get(), static_cast<UINT32>(index)); // 成功したか
    queue_->EnqueueSignal(fence_.Get(), ++lastSignaled_);               // 終わったか
    return texture;
}

std::vector<TextureLoader::Result> DirectStorageLoader::TakeFinished()
{
    const std::scoped_lock lock(mutex_);
    if (const std::exception_ptr error = std::exchange(error_, nullptr))
    {
        std::rethrow_exception(error);
    }
    device_.CheckRemoved(); // デバイスが失われると、フェンスは最大の値になる
    const UINT64 completed = fence_->GetCompletedValue();
    std::vector<Result> finished;
    while (!pending_.empty() && pending_.front().fenceValue <= completed)
    {
        Pending& first = pending_.front();
        const HRESULT result = statuses_->GetHResult(static_cast<UINT32>(first.index));
        if (FAILED(result))
        {
            ThrowFailure(result);
        }
        finished.push_back({first.index, std::move(first.texture)});
        pending_.pop_front();
    }
    return finished;
}

void DirectStorageLoader::ThrowFailure(HRESULT result) const
{
    DSTORAGE_ERROR_RECORD record{};
    queue_->RetrieveErrorRecord(&record);
    std::string detail;
    if (record.FailureCount > 0 && record.FirstFailure.CommandType == DSTORAGE_COMMAND_TYPE_REQUEST)
    {
        const DSTORAGE_ERROR_PARAMETERS_REQUEST& failed = record.FirstFailure.Request;
        const DSTORAGE_SOURCE_FILE& file = failed.Request.Source.File;
        detail = std::format("、{}の{}バイト目から{}バイト", ToUtf8(failed.Filename), file.Offset, file.Size);
    }
    throw std::runtime_error(std::format("DirectStorageの読み込みに失敗しました: HRESULT=0x{:08X}{}",
                                         static_cast<unsigned>(result), detail));
}
