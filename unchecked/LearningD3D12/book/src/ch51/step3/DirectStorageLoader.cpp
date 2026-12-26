#include "DirectStorageLoader.h"

#include "Log.h"
#include "Text.h"

#include <format>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
constexpr UINT32 StagingSize = 64 * 1024 * 1024; // 途中の置き場。大きくすると、同時に多くを読める
constexpr UINT32 MaxFiles = 256;

DSTORAGE_COMPRESSION_FORMAT ToFormat(Compression compression)
{
    switch (compression)
    {
    case Compression::GDeflate:
        return DSTORAGE_COMPRESSION_FORMAT_GDEFLATE;
    case Compression::Zstd:
    case Compression::ZstdShuffled:
        return DSTORAGE_COMPRESSION_FORMAT_ZSTD;
    default:
        return DSTORAGE_COMPRESSION_FORMAT_NONE;
    }
}
const wchar_t* Extension(Compression compression)
{
    switch (compression)
    {
    case Compression::GDeflate:
        return L".gdeflate";
    case Compression::Zstd:
        return L".zstd";
    default:
        return L".gacl";
    }
}
} // namespace

DirectStorageLoader::DirectStorageLoader(const Device& device, Compression compression, Decompressor decompressor)
    : device_(device), compression_(compression), decompressor_(decompressor)
{
    // ファクトリを作る前に決める。前のファクトリが残っていると、失敗する。
    const DSTORAGE_CONFIGURATION1 configuration{.DisableGpuDecompression = decompressor == Decompressor::Cpu};
    device.Check(DStorageSetConfiguration1(&configuration), "DStorageSetConfiguration1");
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
        .CompressionFormat = ToFormat(compression),
        .UsesGaclShuffleTransform = compression == Compression::ZstdShuffled,
    };
    device.Check(factory_->CreateQueue1(&desc, IID_PPV_ARGS(&queue_)), "IDStorageFactory1::CreateQueue1");
    if (compression != Compression::None)
    {
        const DSTORAGE_COMPRESSION_SUPPORT support = queue_->GetCompressionSupport(desc.CompressionFormat);
        const char* place = (support & DSTORAGE_COMPRESSION_SUPPORT_GPU_OPTIMIZED)  ? "GPU、ドライバーの実装"
                            : (support & DSTORAGE_COMPRESSION_SUPPORT_GPU_FALLBACK) ? "GPU、DirectStorageのシェーダー"
                                                                                    : "CPU";
        Log("展開する場所  : {} (0x{:X})", place, static_cast<unsigned>(support));
    }
    device.Check(factory_->CreateStatusArray(MaxFiles, "Picture Status", IID_PPV_ARGS(&statuses_)),
                 "IDStorageFactory::CreateStatusArray");
    device.Check(device.Get()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");
    device.Check(fence_->SetName(L"DirectStorage Fence"), "ID3D12Fence::SetName");
}

DirectStorageLoader::~DirectStorageLoader()
{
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
    Source source;
    std::filesystem::path actualPath = path;
    if (compression_ == Compression::None)
    {
        source.texture.info = TextureFile(path).Info();
        for (const TextureChunk& range : SplitTexture(source.texture.info, TextureChunkSize))
        {
            source.texture.chunks.push_back({range, range.offset, static_cast<std::uint32_t>(range.size)});
        }
    }
    else
    {
        actualPath += Extension(compression_);
        source.texture = LoadPackedTexture(actualPath);
    }
    device_.Check(factory_->OpenFile(actualPath.c_str(), IID_PPV_ARGS(&source.file)), "IDStorageFactory::OpenFile");
    sources_.push_back(std::move(source));
}

void DirectStorageLoader::Request(const Job& job)
{
    const Source& source = sources_[job.index];
    const TextureInfo& info = source.texture.info;
    const UINT block = GetFormatBlock(info.format).pixels;
    ++lastSignaled_;
    requests_.clear();
    for (const PackedChunk& chunk : source.texture.chunks)
    {
        const TextureChunk& range = chunk.range;
        if (range.firstMip < job.firstMip || range.firstMip >= job.firstMip + job.mipCount)
        {
            continue;
        }
        if (range.firstMip + range.mipCount > job.firstMip + job.mipCount)
        {
            throw std::invalid_argument("まとめて圧縮した段の、一部だけは読めません");
        }
        DSTORAGE_REQUEST& request = requests_.emplace_back(DSTORAGE_REQUEST{
            .Options = {.CompressionFormat = ToFormat(chunk.compression),
                        .GaclTransformType = chunk.compression == Compression::ZstdShuffled
                                                 ? DSTORAGE_GACL_SHUFFLE_TRANSFORM_BC7
                                                 : DSTORAGE_GACL_SHUFFLE_TRANSFORM_NONE,
                        .SourceType = DSTORAGE_REQUEST_SOURCE_FILE},
            .Source = {.File = {.Source = source.file.Get(), .Offset = chunk.offset, .Size = chunk.size}},
            .UncompressedSize = static_cast<UINT32>(range.size),
            .CancellationTag = lastSignaled_,
        });
        if (range.firstMip + range.mipCount == info.mipCount)
        {
            // 残りの段を、まとめて1回で書く。
            request.Options.DestinationType = DSTORAGE_REQUEST_DESTINATION_MULTIPLE_SUBRESOURCES;
            request.Destination.MultipleSubresources = {.Resource = job.texture, .FirstSubresource = range.firstMip};
        }
        else
        {
            request.Options.DestinationType = DSTORAGE_REQUEST_DESTINATION_TEXTURE_REGION;
            request.Destination.Texture = {
                .Resource = job.texture,
                .SubresourceIndex = range.firstMip,
                .Region = {.top = range.firstRow * block,
                           .right = info.mips[range.firstMip].width,
                           .bottom = (range.firstRow + range.rowCount) * block,
                           .back = 1},
            };
        }
    }
    // ディスクから読むのは先に始め、テクスチャに書く前にだけ、印を待つ。
    queue_->EnqueueRequests(requests_.data(), static_cast<UINT>(requests_.size()), job.fence, job.fenceValue,
                            DSTORAGE_ENQUEUE_REQUEST_FLAG_NONE);
    queue_->EnqueueStatus(statuses_.Get(), static_cast<UINT32>(job.index)); // 成功したか
    queue_->EnqueueSignal(fence_.Get(), lastSignaled_);                     // 終わったか
    pending_.push_back({job.index, lastSignaled_});
}

void DirectStorageLoader::Cancel(std::size_t index)
{
    for (Pending& pending : pending_)
    {
        if (pending.index == index && !pending.isCancelled)
        {
            queue_->CancelRequestsWithTag(UINT64_MAX, pending.fenceValue);
            pending.isCancelled = true; // 中身が書かれたかは分からないので、自分で覚えておく
        }
    }
}

const char* DirectStorageLoader::Name() const
{
    const bool onCpu = decompressor_ == Decompressor::Cpu;
    switch (compression_)
    {
    case Compression::GDeflate:
        return onCpu ? "GDeflate、CPU" : "GDeflate";
    case Compression::Zstd:
        return onCpu ? "Zstd、CPU" : "Zstd";
    case Compression::ZstdShuffled:
        return onCpu ? "GACL＋Zstd、CPU" : "GACL＋Zstd";
    default:
        return "DirectStorage";
    }
}

std::vector<TextureLoader::Result> DirectStorageLoader::TakeFinished()
{
    device_.CheckRemoved(); // デバイスが失われると、フェンスは最大の値になる
    const UINT64 completed = fence_->GetCompletedValue();
    std::vector<Result> finished;
    while (!pending_.empty() && pending_.front().fenceValue <= completed)
    {
        const Pending& first = pending_.front();
        const HRESULT result = statuses_->GetHResult(static_cast<UINT32>(first.index));
        if (FAILED(result) && first.isCancelled) // 取り消すと、HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED)になる
        {
            DSTORAGE_ERROR_RECORD cancelled{};
            queue_->RetrieveErrorRecord(&cancelled); // 後の本当の失敗と混ざらないように、消しておく
        }
        else if (FAILED(result))
        {
            ThrowFailure(result);
        }
        finished.push_back({first.index, first.isCancelled});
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
