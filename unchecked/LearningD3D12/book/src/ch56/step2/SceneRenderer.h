#pragma once

#include "AsyncCompute.h"
#include "Bloom.h"
#include "BushShape.h"
#include "Camera.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "Culling.h"
#include "DebugLayer.h"
#include "DepthPyramid.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "EnvironmentLight.h"
#include "FrameRing.h"
#include "Gallery.h"
#include "GeometryCounter.h"
#include "GpuMemory.h"
#include "GpuModel.h"
#include "GpuTimer.h"
#include "MaterialShow.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "MipGenerator.h"
#include "ObjectList.h"
#include "RayScene.h"
#include "Reflections.h"
#include "ReleaseQueue.h"
#include "RenderGraph.h"
#include "RenderTexture.h"
#include "SkyRenderer.h"
#include "SwapChain.h"
#include "Texture.h"
#include "ToneMapper.h"
#include "UnitLoad.h"
#include "UploadRing.h"
#include "WorkerPool.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <cstddef>
#include <vector>

// 1フレーム分の描画を組み立てる。何をどの順に描くかは、ここに集める。
class SceneRenderer
{
public:
    SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands, UINT width, UINT height);

    // 描画先の大きさが変わったら呼ぶ。GPUが何も使っていないときに限る。
    void Resize(UINT width, UINT height);

    // 画像をファイルから読み直す。古い画像は、描き終わるまでreleasesに預ける。Renderの前に呼ぶ。
    void ReloadTextures(CommandQueue& queue, CommandContext& commands, ReleaseQueue& releases);

    // バックバッファーへの描画を記録する。送るのは、FrameRing::EndFrame。secondsは始めてからの秒数。
    void Render(FrameRing& ring, const SwapChain& swapChain, const Camera& camera, float seconds);

    // 露出を変える。1段上げると、明るさが2倍になる。
    void AdjustExposure(float stops) { exposureStops_ = std::clamp(exposureStops_ + stops, -10.0f, 6.0f); }
    float ExposureStops() const { return exposureStops_; }

    // 絵に使うVRAMを、64MBから8MBに減らすかどうか。
    void TogglePictureLimit() { pictureLimitEnabled_ = !pictureLimitEnabled_; }
    // 絵を、ファイルから読み直す。
    void ReloadPictures() { gallery_.Reload(); }
    // 絵を読む方法を、次の物に切り替える。
    void NextPictureLoader() { gallery_.NextLoader(); }
    // 絵に、置いてある段の色を付けるかどうか。
    void ToggleMipColors() { gallery_.ToggleMipColors(); }
    const Gallery::Usage& PictureUsage() const { return gallery_.LastUsage(); }

    // 三角形の作り方を、次の物に変える。
    void NextGeometryPath()
    {
        // GPU側の検証と一覧を組み合わせると、GPUが止まる環境があった。検証の間は、選べないようにする。
        const GeometryPath end = UseDebugLayer && UseGpuValidation ? GeometryPath::List
                                 : culling_.HasGraph()             ? GeometryPath::Count
                                                                   : GeometryPath::Graph;
        geometryPath_ = static_cast<GeometryPath>((static_cast<int>(geometryPath_) + 1) % static_cast<int>(end));
    }
    GeometryPath Path() const { return geometryPath_; }
    // 影を、レイで調べるか、シャドウマップで調べるか。
    void ToggleRayShadows() { rayShadowsEnabled_ = !rayShadowsEnabled_; }
    bool RayShadowsEnabled() const { return rayShadowsEnabled_; }
    // 映り込みのレイの、進め方。
    void NextTraceOrder()
    {
        traceOrder_ = static_cast<TraceOrder>((static_cast<UINT>(traceOrder_) + 1) % static_cast<UINT>(TraceOrder::Count));
    }
    TraceOrder CurrentTraceOrder() const { return traceOrder_; }
    const Reflections::WaveCounts& ReflectionWaves() const { return reflections_.LatestWaves(); }
    // 茂みに使う、不透明度の地図の細かさ。0なら使わない。
    void NextBushDetail() { bushDetail_ = (bushDetail_ + 1) % BushShape::Count; }
    UINT BushDetail() const { return bushDetail_; }
    // なめらかな面に、ほかの物を映すかどうか。
    void ToggleReflections() { reflectionsEnabled_ = !reflectionsEnabled_; }
    bool ReflectionsEnabled() const { return reflectionsEnabled_; }
    // ほかの物に隠れた物を、省くかどうか。
    void ToggleOcclusion() { occlusionEnabled_ = !occlusionEnabled_; }
    bool OcclusionEnabled() const { return occlusionEnabled_; }
    // ブルームの有無を切り替える。
    void ToggleBloom() { bloomEnabled_ = !bloomEnabled_; }
    // ブルームを、計算のキューで動かすかどうか。
    void ToggleAsync() { asyncEnabled_ = !asyncEnabled_; }
    bool AsyncEnabled() const { return asyncEnabled_; }

    // 毎フレーム、GPUに余分な仕事をさせる。amountが0なら、させない。
    void SetLoad(UnitLoad::Kind kind, UINT amount)
    {
        loadKind_ = kind;
        loadAmount_ = amount;
    }

    // 材質の見本を、1つずつ現れさせる。Renderの前に呼ぶ。
    void ShowMaterials(MaterialShow::Timing timing, ReleaseQueue& releases) { materials_.Start(timing, releases); }

    // GPUが、写ると判断した物の数と、すべての物の数。
    const Culling& DrawnObjects() const { return culling_; }
    UINT ObjectCount() const { return objects_.Count(); }

    // シーンを描くのに使った、三角形とシェーダーの回数。影は含まない。
    const GeometryCounter::Counts& GeometryCounts() const { return counter_.Latest(); }

    // GPUの時間。
    std::vector<GpuTimer::Result> GpuTimes() const;
    // FrameRing::Count枚前のフレームの、全体の時間。まだなければ0。
    double LatestGpuFrameTime() const
    {
        const auto found = std::ranges::find(timer_.Results(), "フレーム", &GpuTimer::Result::name);
        return found == timer_.Results().end() ? 0.0 : found->latest;
    }

private:
    // 描く物を、すべて一覧に加える。
    void AddObjects(float seconds, const Float4x4& viewProjection, const Float3& cameraPosition,
                    float pixelScale, ReleaseQueue& releases);

    // Assetsフォルダーの画像を読む。
    Texture LoadTexture(CommandQueue& queue, CommandContext& commands, const wchar_t* file);

    const Device& device_;
    GpuMemory memory_;
    DescriptorHeap descriptors_;
    MipGenerator mips_;
    MeshRenderer meshes_;
    Culling culling_{device_, meshes_};
    MaterialShow materials_{device_, meshes_};
    ToneMapper toneMapper_;
    EnvironmentLight environment_;
    SkyRenderer sky_;
    GeometryPool geometry_;
    UINT cube_;   // 形の番号
    UINT sphere_; // 同じ
    UINT bushMesh_; // 同じ
    GpuModel vase_;
    Texture crate_;
    Texture floor_;
    Texture white_;
    Texture leaf_;
    RayScene rays_;
    BushShape bush_;
    Reflections reflections_;
    WorkerPool workers_{2}; // 呼び出し側と合わせて、3つのスレッドで記録する
    Gallery gallery_;
    UploadRing uploads_;
    GpuTimer timer_;
    GeometryCounter counter_{device_};
    RenderGraph graph_;
    RenderGraph bloomGraph_;
    AsyncCompute async_;
    Bloom bloom_;
    std::vector<RenderTexture> sceneColors_; // シーンの光の量。1を超えてもよい。2枚を交互に使う
    std::size_t sceneIndex_ = 0;             // 今のフレームで使うほう
    RenderTexture surface_;     // 面の法線と粗さ
    RenderTexture reflectance_; // 映った物の色に掛ける割合
    RenderTexture depth_;
    DepthPyramid pyramid_; // 1回目に描いた深度を、縮めた物
    RenderTexture shadowMap_; // 光の側から見た奥行き
    ObjectList objects_;
    UnitLoad load_;
    UnitLoad::Kind loadKind_ = UnitLoad::Kind::Math;
    UINT loadAmount_ = 0;
    GeometryPath geometryPath_ = GeometryPath::Mesh;
    TraceOrder traceOrder_ = TraceOrder::Together;
    UINT bushDetail_ = BushShape::Finest;
    bool reflectionsEnabled_ = true;
    bool rayShadowsEnabled_ = true;
    bool occlusionEnabled_ = true;
    bool bloomEnabled_ = true;
    bool asyncEnabled_ = true;
    bool pictureLimitEnabled_ = false;
    float exposureStops_ = -2.3f; // 2の-2.3乗で、約0.2倍
    std::vector<Float4x4> scattered_;
};
