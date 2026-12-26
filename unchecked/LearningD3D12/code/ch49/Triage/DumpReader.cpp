#include "DumpReader.h"

#include "Breadcrumbs.h"
#include "Error.h"
#include "Json.h"
#include "SymbolStore.h"
#include "Text.h"

#include <wrl/client.h>

#include <algorithm>
#include <exception>
#include <format>
#include <map>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT64 ContextBlob = 1; // RendererのBlobKind::Contextと同じ番号

std::string OrEmpty(LPCWSTR text)
{
    return text ? ToUtf8(text) : std::string();
}

// アプリが入れた状態から、EXEの番号を取り出す。
std::string ReadExecutable(IPixDxDumpFileDocument* document)
{
    ComPtr<IPixCollection> blobs;
    if (FAILED(document->GetApplicationBlobs(IID_PPV_ARGS(&blobs))))
    {
        return {};
    }
    for (UINT64 i = 0; i < blobs->GetCount(); ++i)
    {
        ComPtr<IPixApplicationBlob> blob;
        if (FAILED(blobs->Get(i, IID_PPV_ARGS(&blob))) || blob->GetMetadata() != ContextBlob)
        {
            continue;
        }
        std::string text(static_cast<std::size_t>(blob->GetSizeBytes()), '\0');
        ThrowIfFailed(blob->GetData(text.size(), reinterpret_cast<BYTE*>(text.data())), "IPixApplicationBlob::GetData");
        try
        {
            const Json context = Json::Parse(text);
            const Json* executable = context.Find("executable");
            return executable ? executable->String() : std::string();
        }
        catch (const std::exception&)
        {
            return {}; // ほかのアプリの情報かもしれない。残りの分類は続ける
        }
    }
    return {};
}

std::string HashText(IPixShader* shader)
{
    std::vector<BYTE> bytes(shader->GetHashSizeBytes());
    if (bytes.empty() || FAILED(shader->GetHash(static_cast<UINT32>(bytes.size()), bytes.data())))
    {
        return {};
    }
    if (std::ranges::all_of(bytes, [](BYTE byte) { return byte == 0; }))
    {
        return {}; // ドライバーが、シェーダーを特定できなかった
    }
    std::string text;
    for (const BYTE byte : bytes)
    {
        text += std::format("{:02x}", byte);
    }
    return text;
}

// 例外を起こしたウェーブを優先し、なければ、最も多くのウェーブが動いていたシェーダーを選ぶ。
std::string FindShader(IPixDxDumpFileDocument* document)
{
    ComPtr<IPixShaderDebuggingData> debugging;
    ComPtr<IPixCollection> waves;
    if (FAILED(document->GetShaderDebuggingData(IID_PPV_ARGS(&debugging))) || FAILED(debugging->GetWaves(IID_PPV_ARGS(&waves))))
    {
        return {};
    }
    std::map<std::string, int> counts;
    for (UINT64 i = 0; i < waves->GetCount(); ++i)
    {
        ComPtr<IPixShaderWave> wave;
        ComPtr<IPixShader> shader;
        if (FAILED(waves->Get(i, IID_PPV_ARGS(&wave))) || FAILED(wave->GetShader(nullptr, nullptr, IID_PPV_ARGS(&shader))))
        {
            continue;
        }
        const std::string hash = HashText(shader.Get());
        if (hash.empty())
        {
            continue;
        }
        PIX_SHADER_EXCEPTION exception = PIX_SHADER_EXCEPTION_NONE;
        if (SUCCEEDED(wave->GetExceptionsHit(&exception)) && exception != PIX_SHADER_EXCEPTION_NONE)
        {
            return hash;
        }
        ++counts[hash];
    }
    std::string most;
    int largest = 0;
    for (const auto& [hash, count] : counts)
    {
        if (count > largest)
        {
            most = hash;
            largest = count;
        }
    }
    return most;
}

// DREDの記録があれば、終わっていないコマンドリストの目印を返す。
std::string FindMarker(IPixDxDumpFileDocument* document)
{
    const D3D12_VERSIONED_DEVICE_REMOVED_EXTENDED_DATA data = document->GetDeviceRemovedExtendedData();
    const D3D12_AUTO_BREADCRUMB_NODE1* node = nullptr;
    if (data.Version == D3D12_DRED_VERSION_1_2) // 1.1より前の記録には、目印の文字がない
    {
        node = data.Dred_1_2.AutoBreadcrumbsOutput.pHeadAutoBreadcrumbNode;
    }
    else if (data.Version == D3D12_DRED_VERSION_1_3)
    {
        node = data.Dred_1_3.AutoBreadcrumbsOutput.pHeadAutoBreadcrumbNode;
    }
    for (; node; node = node->pNext)
    {
        const BreadcrumbTrail trail{
            .count = node->BreadcrumbCount,
            .completed = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0,
            .history = node->pCommandHistory,
            .contexts = {node->pBreadcrumbContexts, node->BreadcrumbContextsCount},
        };
        if (trail.completed < trail.count)
        {
            return FindMarkerPath(trail);
        }
    }
    return {};
}
} // namespace

DumpReport ReadDump(IPixFactory* factory, const std::filesystem::path& file, const std::filesystem::path& store)
{
    ComPtr<IPixDxDumpFileDocument> document;
    ThrowIfFailed(factory->OpenDxDumpFileDocument(file.c_str(), nullptr, nullptr, nullptr, IID_PPV_ARGS(&document)),
                  "OpenDxDumpFileDocument");

    DumpReport report;
    report.facts.errorCode = static_cast<unsigned>(document->GetDeviceErrorCode());
    report.facts.pixBucket = OrEmpty(document->GetDeviceErrorBucket());
    report.facts.marker = FindMarker(document.Get());
    report.executable = ReadExecutable(document.Get());

    report.facts.shader = FindShader(document.Get());
    const std::filesystem::path shaders = store / report.executable / L"Shaders";
    if (!report.executable.empty() && std::filesystem::exists(shaders))
    {
        const std::map<std::string, std::string> names = ReadShaderNames(shaders);
        if (const auto found = names.find(report.facts.shader); found != names.end())
        {
            report.facts.shader = found->second; // ビルドが変わっても、名前は同じ
        }
    }

    const UINT64 version = document->GetAdapterInfo().DriverVersion;
    report.driver = std::format("{}.{}.{}.{}", (version >> 48) & 0xFFFF, (version >> 32) & 0xFFFF, (version >> 16) & 0xFFFF,
                                version & 0xFFFF);
    ComPtr<IPixAnnotatedString> summary;
    if (SUCCEEDED(document->GetBriefSummary(IID_PPV_ARGS(&summary))))
    {
        report.summary = OrEmpty(summary->GetString());
    }
    return report;
}
