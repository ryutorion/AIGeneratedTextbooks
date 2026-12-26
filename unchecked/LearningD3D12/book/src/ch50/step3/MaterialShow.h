#pragma once

#include "Mesh.h"
#include "MeshRenderer.h"
#include "PipelineBuilder.h"
#include "PipelineLibrary.h"
#include "ReleaseQueue.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <future>
#include <vector>

// 材質の見本。32種類の球が、1つずつ現れる。種類ごとに、違うPSOが要る。
class MaterialShow
{
public:
    // PSOを、いつ作るか。
    enum class Timing
    {
        AtDraw,     // 初めて描くとき。できるまで待つ
        Background, // 初めて描くときに、裏で作り始める。できるまで、共通のPSOで描く
        Before,     // 見せる前に、手分けしてすべて作る
        Library,    // Beforeと同じ。ただし、ファイルに残っている物は、取り出して使う
    };
    static constexpr std::array Names{"描くときに作る", "裏で作る", "見せる前に作る", "ファイルから取り出す"};

    static constexpr std::size_t Count = 32; // FEATURESの組み合わせの数

    MaterialShow(const Device& device, const MeshRenderer& meshes);

    // 最初から見せ直す。PSOも作り直す。
    void Start(Timing timing, ReleaseQueue& releases);

    // フレームごとに1回、Drawの前に呼ぶ。textureは、球に貼る画像の番号。
    void Update(UploadRing& uploads, UINT texture);

    // すべてのPSOを、builderで手分けして作り、終わるまで待つ。libraryを渡すと、残してある物を使う。
    void CreateAll(PipelineBuilder& builder, PipelineLibrary* library);
    // CreateAllで作った物を手放す。GPUが使っていないときに限る。
    void RemoveAll();

    // MeshRendererのBeginと、GeometryPoolのBindの後で呼ぶ。
    void Draw(ID3D12GraphicsCommandList* list, const MeshInfo& sphere) const;

private:
    struct Material
    {
        std::vector<std::byte> shader;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline; // まだできていなければ、空
        std::future<PipelineBuilder::Pipeline> request;       // 裏で作っている物
    };

    PipelineBuilder::Pipeline Create(std::size_t index, PipelineLibrary* library) const;

    const Device& device_;
    const MeshRenderer& meshes_;
    std::array<Material, Count> materials_;
    std::size_t visible_ = 0; // 現れた数
    unsigned frame_ = 0;
    bool running_ = false;
    Timing timing_ = Timing::AtDraw;
    D3D12_GPU_VIRTUAL_ADDRESS objects_ = 0;
    PipelineBuilder builder_{4}; // 最後に宣言し、先に終わらせる
};
