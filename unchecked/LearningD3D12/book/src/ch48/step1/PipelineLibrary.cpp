#include "PipelineLibrary.h"

#include "Files.h"
#include "Log.h"

#include <fstream>
#include <stdexcept>
#include <utility>

using Microsoft::WRL::ComPtr;

PipelineLibrary::PipelineLibrary(const Device& device, std::filesystem::path path)
    : device_(device), path_(std::move(path))
{
    if (std::filesystem::exists(path_))
    {
        bytes_ = ReadFileBytes(path_);
        const HRESULT hr = device_.Get()->CreatePipelineLibrary(bytes_.data(), bytes_.size(), IID_PPV_ARGS(&library_));
        if (SUCCEEDED(hr))
        {
            Log("PSOのファイル : {:.1f}KB", static_cast<double>(bytes_.size()) / 1024.0);
        }
        else // ドライバーやGPUが変わったか、壊れている。作り直せば済む
        {
            Log("PSOのファイル : 使えないので、作り直します (0x{:08X})", static_cast<unsigned>(hr));
            bytes_.clear();
        }
    }
    if (!library_)
    {
        device_.Check(device_.Get()->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&library_)), "CreatePipelineLibrary");
    }
    device_.Check(library_->SetName(L"Pipeline Library"), "ID3D12PipelineLibrary::SetName");
}

ComPtr<ID3D12PipelineState> PipelineLibrary::Get(const std::wstring& name,
                                                 const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc)
{
    ComPtr<ID3D12PipelineState> pipeline;
    const HRESULT hr = library_->LoadGraphicsPipeline(name.c_str(), &desc, IID_PPV_ARGS(&pipeline));
    if (hr == E_INVALIDARG) // その名前の物がない
    {
        device_.Check(device_.Get()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)),
                      "CreateGraphicsPipelineState");
        device_.Check(library_->StorePipeline(name.c_str(), pipeline.Get()), "ID3D12PipelineLibrary::StorePipeline");
        ++created_;
        return pipeline;
    }
    device_.Check(hr, "ID3D12PipelineLibrary::LoadGraphicsPipeline");
    return pipeline;
}

void PipelineLibrary::Save()
{
    if (created_ == 0)
    {
        return;
    }
    std::vector<std::byte> bytes(library_->GetSerializedSize());
    device_.Check(library_->Serialize(bytes.data(), bytes.size()), "ID3D12PipelineLibrary::Serialize");

    // 書く途中で止まっても、前のファイルが残るようにする。
    const std::filesystem::path temporary = path_.wstring() + L".tmp";
    std::ofstream file(temporary, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (!file)
    {
        throw std::runtime_error("PSOのファイルを書けません");
    }
    std::filesystem::rename(temporary, path_);
    Log("PSOのファイル : {}個を加え、{:.1f}KBを保存", created_.load(), static_cast<double>(bytes.size()) / 1024.0);
    created_ = 0;
}
