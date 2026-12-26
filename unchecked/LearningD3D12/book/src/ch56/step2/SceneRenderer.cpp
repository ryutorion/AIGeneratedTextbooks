#include "SceneRenderer.h"

#include "Barrier.h"
#include "Files.h"
#include "Geometry.h"
#include "Leaves.h"
#include "LinearMath.h"
#include "Log.h"
#include "ModelFile.h"
#include "ShadowMap.h"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace
{
constexpr UINT64 UploadBytesPerFrame = 1024 * 1024; // 1個100バイトなので、約1万個の物に足りる
constexpr UINT PictureTileLimit = 128; // 64KBずつで、8MB
constexpr DXGI_FORMAT SceneFormat = DXGI_FORMAT_R16G16B16A16_FLOAT; // 1を超える値も、そのまま書ける
constexpr DXGI_FORMAT SurfaceFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT ReflectanceFormat = DXGI_FORMAT_R8G8B8A8_UNORM; // 0から1まで
constexpr std::array SceneFormats{SceneFormat, SurfaceFormat, ReflectanceFormat};

// 画面と同じ大きさの、シーンの色。今のフレームと、前のフレームの2枚。
std::vector<RenderTexture> CreateSceneColors(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height)
{
    std::vector<RenderTexture> colors;
    for (const wchar_t* name : {L"Scene Color A", L"Scene Color B"})
    {
        const RenderTexture::Desc desc{width, height, RenderTexture::Kind::Color, SceneFormat, true};
        colors.emplace_back(device, descriptors, desc, name);
        colors.back().PlaceAlone(device);
    }
    return colors;
}

RenderTexture CreateSceneDepth(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height)
{
    return {device, descriptors, {width, height, RenderTexture::Kind::Depth}, L"Scene Depth"};
}

// カメラの周りに散らした、count個の箱の置き場所。乱数の代わりに、番号から決める。
std::vector<Float4x4> ScatterCrates(int count)
{
    std::vector<Float4x4> worlds;
    for (int i = 0; i < count; ++i)
    {
        const float number = static_cast<float>(i);
        const auto scatter = [number](float ratio) { return number * ratio - std::floor(number * ratio); }; // 0以上1未満
        const float size = 0.15f + 0.35f * scatter(0.4142f);
        const Float3 position{0.0f, 2.6f + 6.0f * scatter(0.7548f), 10.0f + 14.0f * scatter(0.6180f)};
        worlds.push_back(Scaling({size, size, size}) * RotationX(number) * Translation(position) *
                         RotationY(number * 2.39996f));
    }
    return worlds;
}
} // namespace

SceneRenderer::SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands, UINT width,
                             UINT height)
    : device_(device), memory_(device), descriptors_(device), mips_(device),
      meshes_(device, SceneFormats, RenderTexture::DepthFormat), toneMapper_(device, SwapChain::ViewFormat),
      environment_(device, memory_, queue, commands, descriptors_),
      sky_(device, SceneFormat, RenderTexture::DepthFormat),
      cube_(geometry_.Add(MakeCube())), sphere_(geometry_.Add(MakeSphere())),
      bushMesh_(geometry_.Add(MakeBush(48))),
      vase_(geometry_, device, memory_, queue, commands, descriptors_, mips_,
            LoadModel(ExecutableFolder() / L"Assets" / L"vase.model")),
      crate_(LoadTexture(queue, commands, L"crate.png")), floor_(LoadTexture(queue, commands, L"floor.png")),
      white_(device, memory_, queue, commands, descriptors_, mips_, WhiteImage(), L"White Texture"),
      leaf_(device, memory_, queue, commands, descriptors_, mips_, MakeLeafImage(), L"Leaf Texture"),
      rays_(device, queue, commands, descriptors_,
            geometry_.Upload(device, memory_, queue, commands)),
      bush_(device, memory_, queue, commands, geometry_, bushMesh_, MakeLeafImage()),
      reflections_(device, memory_, queue, commands),
      gallery_(device, queue, commands, descriptors_),
      uploads_(device, UploadBytesPerFrame, L"Upload Ring"), timer_(device, queue),
      async_(device), bloom_(device, descriptors_, width, height),
      sceneColors_(CreateSceneColors(device, descriptors_, width, height)),
      surface_(device, descriptors_, {width, height, RenderTexture::Kind::Color, SurfaceFormat}, L"Surface"),
      reflectance_(device, descriptors_, {width, height, RenderTexture::Kind::Color, ReflectanceFormat}, L"Reflectance"),
      depth_(CreateSceneDepth(device, descriptors_, width, height)),
      pyramid_(device, memory_, descriptors_, width, height),
      shadowMap_(device, descriptors_, {ShadowMapSize, ShadowMapSize, RenderTexture::Kind::Depth}, L"Shadow Map"),
      load_(device),
      scattered_(ScatterCrates(2000))
{
    memory_.LogUsage();
}

void SceneRenderer::Resize(UINT width, UINT height)
{
    bloom_ = Bloom(device_, descriptors_, width, height);
    sceneColors_ = CreateSceneColors(device_, descriptors_, width, height);
    surface_ = {device_, descriptors_, {width, height, RenderTexture::Kind::Color, SurfaceFormat}, L"Surface"};
    reflectance_ = {
        device_, descriptors_, {width, height, RenderTexture::Kind::Color, ReflectanceFormat}, L"Reflectance"};
    depth_ = CreateSceneDepth(device_, descriptors_, width, height);
    pyramid_ = DepthPyramid(device_, memory_, descriptors_, width, height);
}

Texture SceneRenderer::LoadTexture(CommandQueue& queue, CommandContext& commands, const wchar_t* file)
{
    return {device_, memory_, queue, commands, descriptors_, mips_, LoadImageFile(file), file};
}

void SceneRenderer::ReloadTextures(CommandQueue& queue, CommandContext& commands, ReleaseQueue& releases)
{
    // 先に新しい画像を作る。読めなければ例外になり、古い画像のまま変わらない。
    Texture crate = LoadTexture(queue, commands, L"crate.png");
    Texture floor = LoadTexture(queue, commands, L"floor.png");
    releases.Retire(std::exchange(crate_, std::move(crate)));
    releases.Retire(std::exchange(floor_, std::move(floor)));
    Log("画像の再読込  : ディスクリプタの空き {}個", descriptors_.FreeCount());
    memory_.LogUsage();
}

void SceneRenderer::AddObjects(float seconds, const Float4x4& viewProjection, const Float3& cameraPosition,
                               float pixelScale, ReleaseQueue& releases)
{
    // 1周しながら、互いの前と後ろを通る3つの立方体。
    constexpr float turn = 2.0f * std::numbers::pi_v<float>;
    for (const float start : {0.0f, turn / 3.0f, turn * 2.0f / 3.0f})
    {
        objects_.Add({.world = RotationX(seconds * 0.7f) * Translation({0.0f, 0.8f, 1.6f}) *
                               RotationY(start + seconds * 0.5f),
                      .texture = crate_.Index(),
                      .mesh = cube_});
    }

    // 中央に1つ、奥に64個の壺。
    vase_.AddTo(objects_, RotationY(seconds * 0.3f));
    for (int i = 0; i < 64; ++i)
    {
        const float x = static_cast<float>(i % 8) * 2.0f - 7.0f;
        const float z = static_cast<float>(i / 8) * 2.0f + 4.0f;
        vase_.AddTo(objects_, RotationY(static_cast<float>(i)) * Translation({x, 0.0f, z}));
    }

    // 周りに浮かぶ、動かない箱。
    for (const Float4x4& world : scattered_)
    {
        objects_.Add({.world = world, .texture = crate_.Index(), .mesh = cube_});
    }

    // 縦に伸ばして傾けた球。法線の変換の間違いに、気づけるようにする。
    objects_.Add({.world = Scaling({0.5f, 1.0f, 0.5f}) * RotationZ(0.5f) * RotationY(seconds) *
                           Translation({2.8f, 0.7f, 0.0f}),
                  .uvScale = 2.0f,
                  .roughness = 0.2f,
                  .texture = floor_.Index(),
                  .mesh = sphere_});

    // 材質の見本。奥の列が金属で、右へ行くほど粗い。
    constexpr int columns = 7;
    for (int i = 0; i < columns; ++i)
    {
        const float roughness = static_cast<float>(i) / static_cast<float>(columns - 1);
        const float x = -8.6f + static_cast<float>(i) * 0.9f;
        objects_.Add({.world = Scaling({0.4f, 0.4f, 0.4f}) * Translation({x, 0.4f, 0.0f}),
                      .color = {0.55f, 0.03f, 0.03f, 1.0f},
                      .roughness = roughness,
                      .texture = white_.Index(),
                      .mesh = sphere_});
        objects_.Add({.world = Scaling({0.4f, 0.4f, 0.4f}) * Translation({x, 1.3f, 0.6f}),
                      .color = {1.0f, 0.77f, 0.34f, 1.0f}, // 金
                      .metallic = 1.0f,
                      .roughness = roughness,
                      .texture = white_.Index(),
                      .mesh = sphere_});
    }

    gallery_.AddTo(objects_, cube_, viewProjection, cameraPosition, pixelScale,
                   pictureLimitEnabled_ ? PictureTileLimit : Gallery::PoolTileCount, releases);

    // 床。薄く広げた立方体で代用する。
    objects_.Add({.world = Scaling({100.0f, 0.1f, 100.0f}) * Translation({0.0f, -0.05f, 0.0f}),
                  .uvScale = 20.0f,
                  .texture = floor_.Index(),
                  .mesh = cube_});

    // 壺の間に置く、64個の茂み。
    for (int i = 0; i < 64; ++i)
    {
        const float x = static_cast<float>(i % 8) * 2.0f - 6.0f;
        const float z = static_cast<float>(i / 8) * 2.0f + 3.0f;
        objects_.AddBush({.world = Scaling({1.6f, 1.6f, 1.6f}) * RotationY(static_cast<float>(i)) *
                                   Translation({x, 0.7f, z}),
                          .roughness = 0.7f,
                          .texture = leaf_.Index(),
                          .mesh = bushMesh_});
    }
}

void SceneRenderer::Render(FrameRing& ring, const SwapChain& swapChain, const Camera& camera, float seconds)
{
    const UINT frameIndex = ring.CurrentIndex();
    ring.WaitForFreeSlot(); // この枠のメモリに書く前に、GPUが読み終わるのを待つ

    const D3D12_VIEWPORT viewport{
        .Width = static_cast<float>(swapChain.Width()),
        .Height = static_cast<float>(swapChain.Height()),
        .MinDepth = 0.0f,
        .MaxDepth = 1.0f,
    };
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(swapChain.Width()), static_cast<LONG>(swapChain.Height())};

    constexpr float fovY = std::numbers::pi_v<float> / 3.0f; // 縦に60度
    const Float4x4 viewProjection = camera.View() * Perspective(fovY, viewport.Width / viewport.Height, 0.1f);
    const Float3 toLight = Normalize({0.5f, 0.8f, -0.6f});

    uploads_.BeginFrame(frameIndex);
    timer_.BeginFrame(frameIndex);
    culling_.BeginFrame(frameIndex);
    reflections_.BeginFrame(frameIndex);
    counter_.BeginFrame(frameIndex);
    async_.BeginFrame(frameIndex);
    const D3D12_GPU_VIRTUAL_ADDRESS frame = uploads_.Write(FrameConstants{
        .viewProjection = viewProjection,
        .lightViewProjection = LightViewProjection(toLight, {0.0f, 4.0f, 0.0f}, 26.0f), // すべての箱を囲む球
        .cameraPosition = camera.Position(),
        .environmentPower = 1.0f,
        .toLight = toLight,
        .lightPower = 19.0f, // 6π。白い面が返す光は、πで割って約6になる
        .shadowMap = shadowMap_.Index(),
        .irradiance = environment_.IrradianceIndex(),
        .blurredSky = environment_.BlurredSkyIndex(),
        .brdfTable = environment_.BrdfTableIndex(),
        .rayScene = rays_.Index(),
        .usesRays = rayShadowsEnabled_ ? 1u : 0u,
        .usesReflections = reflectionsEnabled_ ? 1u : 0u,
    });

    const UINT frameScope = timer_.Reserve("フレーム");

    graph_.Clear();
    objects_.Clear();
    // 距離1にある長さ1の物が、画面で何画素になるか。
    const float pixelScale = viewport.Height / (2.0f * std::tan(fovY / 2.0f));
    AddObjects(seconds, viewProjection, camera.Position(), pixelScale, ring.Releases());
    const Culling::Input input{
        .frame = frame,
        .objects = objects_.Write(uploads_),
        .meshes = geometry_.Infos(),
        .meshlets = geometry_.Meshlets(),
        .objectCount = objects_.SolidCount(),
        .path = geometryPath_,
        .pyramid = occlusionEnabled_ ? &pyramid_ : nullptr,
    };
    Culling::Input shadowInput = input;
    if (shadowInput.path != GeometryPath::Vertex)
    {
        shadowInput.path = GeometryPath::Mesh; // 影では、一覧を使わない
    }
    materials_.Update(uploads_, white_.Index());

    // パスと、読み書きするテクスチャを並べる。バリアは、ここから自動で決まる。
    const RenderGraph::TextureId shadow = graph_.Use(shadowMap_);
    const RenderGraph::TextureId depth = graph_.Use(depth_);
    const RenderGraph::TextureId surface = graph_.Use(surface_);
    const RenderGraph::TextureId reflectance = graph_.Use(reflectance_);
    const RenderTexture& previousColor = sceneColors_[sceneIndex_];
    sceneIndex_ = 1 - sceneIndex_;
    const RenderTexture& sceneColor = sceneColors_[sceneIndex_];
    const RenderGraph::TextureId scene = graph_.Import(sceneColor.Get(), ComputeRead, true); // 次のフレームでも使う
    const RenderGraph::TextureId screen = graph_.Import(swapChain.CurrentBuffer(), Presentation, true);

    if (loadAmount_ > 0)
    {
        graph_.AddPass("負荷", {},
                       [this](ID3D12GraphicsCommandList* list) { load_.Record(list, loadKind_, loadAmount_); });
    }

    graph_.AddPass("加速構造", {},
                   [this, instances = rays_.Write(uploads_, objects_, bush_.Address(bushDetail_),
                                                  bush_.Address(BushShape::Finest))](ID3D12GraphicsCommandList10* list)
                   { rays_.Build(list, instances); });

    graph_.AddPass("間引き", {},
                   [this, input, shadowInput](ID3D12GraphicsCommandList10* list)
                   {
                       if (!rayShadowsEnabled_)
                       {
                           culling_.Select(list, Culling::Shadow, shadowInput);
                       }
                       culling_.Select(list, Culling::First, input);
                   });

    graph_.AddPass("影", {{shadow, DepthWrite}},
                   [this, input = shadowInput](ID3D12GraphicsCommandList* list)
                   {
                       const D3D12_CPU_DESCRIPTOR_HANDLE target = shadowMap_.Target();
                       constexpr D3D12_VIEWPORT shadowViewport{
                           .Width = ShadowMapSize, .Height = ShadowMapSize, .MaxDepth = 1.0f};
                       constexpr D3D12_RECT shadowScissor{0, 0, ShadowMapSize, ShadowMapSize};
                       list->OMSetRenderTargets(0, nullptr, FALSE, &target); // 色は描かない
                       list->RSSetViewports(1, &shadowViewport);
                       list->RSSetScissorRects(1, &shadowScissor);
                       shadowMap_.Clear(list);
                       if (rayShadowsEnabled_)
                       {
                           return; // 読まれない。使う時期を変えないため、消すことだけはする
                       }
                       meshes_.BeginShadow(list, geometry_, {input.frame, input.objects}, input.path);
                       culling_.Draw(list, Culling::Shadow, input.path);
                   });

    graph_.StartList();
    const auto drawScene = [=, this, &sceneColor](ID3D12GraphicsCommandList* list, Culling::Pass pass)
    {
        const std::array targets{sceneColor.Target(), surface_.Target(), reflectance_.Target()}; // SceneFormatsの順
        const D3D12_CPU_DESCRIPTOR_HANDLE depthTarget = depth_.Target();
        list->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), FALSE, &depthTarget);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        if (pass == Culling::First)
        {
            sceneColor.Clear(list);
            surface_.Clear(list);
            reflectance_.Clear(list);
            depth_.Clear(list);
        }
        meshes_.Begin(list, geometry_, {input.frame, input.objects}, input.path);
        const UINT scope = pass == Culling::First ? 0 : 1;
        counter_.Begin(list, scope);
        culling_.Draw(list, pass, input.path);
        counter_.End(list, scope);
    };
    // 間引かない物。最後に描く。
    const auto drawRest = [=, this, &camera, &sceneColor](ID3D12GraphicsCommandList* list)
    {
        materials_.Draw(list, geometry_.Info(sphere_));
        // 空には、面がない。色だけを描く。
        const D3D12_CPU_DESCRIPTOR_HANDLE target = sceneColor.Target();
        const D3D12_CPU_DESCRIPTOR_HANDLE depthTarget = depth_.Target();
        list->OMSetRenderTargets(1, &target, FALSE, &depthTarget);
        sky_.Draw(list, camera, fovY, viewport.Width / viewport.Height, environment_.SkyView(), toLight);
    };
    graph_.AddPass("シーン",
                   {{shadow, PixelShaderRead},
                    {scene, RenderTarget},
                    {surface, RenderTarget},
                    {reflectance, RenderTarget},
                    {depth, DepthWrite}},
                   [=, this](ID3D12GraphicsCommandList* list)
                   {
                       drawScene(list, Culling::First);
                       if (!occlusionEnabled_)
                       {
                           drawRest(list);
                       }
                   });
    if (occlusionEnabled_)
    {
        const RenderGraph::TextureId pyramid = graph_.Import(pyramid_.Get(), ComputeWrite, true);
        graph_.AddPass("間引き2", {{depth, ComputeRead}, {pyramid, ComputeWrite}},
                       [=, this](ID3D12GraphicsCommandList10* list)
                       {
                           pyramid_.Build(list, depth_.Index());
                           culling_.Select(list, Culling::Second, input);
                       });
        graph_.AddPass("シーン2",
                       {{shadow, PixelShaderRead},
                        {scene, RenderTarget},
                        {surface, RenderTarget},
                        {reflectance, RenderTarget},
                        {depth, DepthWrite}},
                       [=](ID3D12GraphicsCommandList* list)
                       {
                           drawScene(list, Culling::Second);
                           drawRest(list);
                       });
    }

    const D3D12_GPU_VIRTUAL_ADDRESS view = reflections_.WriteView(
        uploads_, camera, fovY, swapChain.Width(), swapChain.Height(), {sceneColor, depth_, surface_, reflectance_});
    if (reflectionsEnabled_)
    {
        graph_.AddPass("映り込み",
                       {{shadow, RayTracingRead},
                        {depth, RayTracingRead},
                        {surface, RayTracingRead},
                        {reflectance, RayTracingRead},
                        {scene, RayTracingWrite}},
                       [=, this, &swapChain](ID3D12GraphicsCommandList10* list)
                       {
                           reflections_.Draw(list, geometry_, {input.frame, input.objects}, view, swapChain.Width(),
                                             swapChain.Height(), traceOrder_);
                       });
    }
    graph_.AddPass("茂み", {{shadow, RayTracingRead}, {depth, RayTracingRead}, {scene, RayTracingWrite}},
                   [=, this, &swapChain](ID3D12GraphicsCommandList10* list)
                   {
                       reflections_.DrawBushes(list, geometry_, {input.frame, input.objects}, view, swapChain.Width(),
                                               swapChain.Height());
                       reflections_.CopyWaves(list);
                   });

    graph_.StartList();
    const auto toneMap = [=, this, &swapChain, &sceneColor](ID3D12GraphicsCommandList* list)
    {
        const D3D12_CPU_DESCRIPTOR_HANDLE target = swapChain.CurrentRenderTarget(); // 全体に描くので、消さなくてよい
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        toneMapper_.Draw(list, sceneColor.View(), bloomEnabled_ ? bloom_.Result().View() : sceneColor.View(),
                         std::exp2(exposureStops_), bloomEnabled_ ? 0.08f : 0.0f);
    };
    if (bloomEnabled_)
    {
        const RenderGraph::TextureId bloom = graph_.Import(bloom_.Result().Get(), ComputeRead);
        graph_.AddPass("トーン", {{scene, PixelShaderRead}, {bloom, PixelShaderRead}, {screen, RenderTarget}}, toneMap);
    }
    else
    {
        graph_.AddPass("トーン", {{scene, PixelShaderRead}, {screen, RenderTarget}}, toneMap);
    }
    graph_.Compile(device_, timer_);

    // ブルームは、前のフレームの絵から作る。今のフレームの影やシーンを待たずに始められる。
    bloomGraph_.Clear();
    if (bloomEnabled_)
    {
        const RenderGraph::TextureId previous = bloomGraph_.Import(previousColor.Get(), ComputeRead);
        bloom_.AddPasses(bloomGraph_, previous, previousColor.View());
        bloomGraph_.Compile(device_, asyncEnabled_ ? async_.Timer() : timer_);
    }

    // ここから先は、共有する値を読むだけにする。
    ring.BeginFrame(graph_.ListCount());
    workers_.Run(graph_.ListCount(),
                 [&](std::size_t index)
                 {
                     ring.Record(index,
                                 [&](ID3D12GraphicsCommandList10* list)
                                 {
                                     // テーブルを使う前に、どのヒープの番地かを教える。設定は、リストごとに要る。
                                     ID3D12DescriptorHeap* heap = descriptors_.Get();
                                     list->SetDescriptorHeaps(1, &heap);
                                     if (index == 0)
                                     {
                                         timer_.Begin(list, frameScope);
                                         if (bloomEnabled_ && !asyncEnabled_)
                                         {
                                             bloomGraph_.Record(0, list, timer_);
                                         }
                                     }
                                     graph_.Record(index, list, timer_);
                                     if (index + 1 == graph_.ListCount())
                                     {
                                         timer_.End(list, frameScope);
                                         timer_.EndFrame(list);
                                         culling_.EndFrame(list);
                                         counter_.EndFrame(list, occlusionEnabled_ ? 2 : 1);
                                     }
                                 });
                 });

    if (bloomEnabled_ && asyncEnabled_)
    {
        // 前のフレームの絵が描き終わったら始める。今のフレームの、影とシーンに重なる。
        const UINT64 finished = async_.Submit(ring.Queue(), ring.LastSubmitted(),
                                              [this](ID3D12GraphicsCommandList10* list)
                                              {
                                                  ID3D12DescriptorHeap* heap = descriptors_.Get();
                                                  list->SetDescriptorHeaps(1, &heap);
                                                  bloomGraph_.Record(0, list, async_.Timer());
                                              });
        ring.WaitBefore(graph_.ListCount() - 1, async_.Queue(), finished); // 最後のリストの、トーンの前で待つ
    }
}

std::vector<GpuTimer::Result> SceneRenderer::GpuTimes() const
{
    std::vector<GpuTimer::Result> times;
    for (const GpuTimer::Result& time : timer_.Results())
    {
        if (time.name != "ブルーム")
        {
            times.push_back(time);
        }
    }
    if (bloomEnabled_)
    {
        for (const GpuTimer::Result& time : asyncEnabled_ ? async_.Timer().Results() : timer_.Results())
        {
            if (time.name == "ブルーム")
            {
                times.push_back(time);
            }
        }
    }
    return times;
}
