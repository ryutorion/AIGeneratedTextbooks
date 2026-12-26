# 現在の状態（全57章、2026年12月25日時点）

`code/ch57`（完成形）の状態です。一覧とシグネチャは、完成コードから機械的に抜き出しました。

## 1. ファイルと主要なシグネチャ

| ファイル | 役割 |
|---|---|
| `Aftermath.h/.cpp` | デバイスを作る前に呼ぶ |
| `AsyncCompute.h/.cpp` | 描画のキューと並んで進む、計算のキュー |
| `Barrier.h/.cpp` | リソースの使い方 |
| `BarrierPlan.h/.cpp` | pass番目のパスが、texture番目のテクスチャを、useの使い方をする |
| `Bloom.h/.cpp` | 強い光が、周りへにじむ様子を作る |
| `Breadcrumbs.h/.cpp` | DREDが残した、1つのコマンドリストの記録 |
| `Budget.h/.cpp` | 設計書で決めた、上限の一覧 |
| `BudgetRun.h/.cpp` | 決まった場所を順に回り、予算を守れているかを調べる |
| `Buffer.h/.cpp` | 指定した種類のヒープに、sizeバイトのバッファーを作る |
| `BushShape.h/.cpp` | 茂みのBLAS |
| `BusyLoad.h/.cpp` | 生きている間、GPUを短い計算で埋め続ける |
| `BusyWork.h/.cpp` | GPUを忙しくするための、意味のない計算 |
| `Camera.h` | 位置と向きを持つカメラ |
| `CommandContext.h/.cpp` | 命令を記録するコマンドリストと、その置き場所になるアロケーターの組 |
| `CommandQueue.h/.cpp` | GPUへ仕事を送る列と、どこまで終わったかを知るフェンス |
| `CrashBucket.h/.cpp` | 1つのダンプから取り出した、分類に使う事実 |
| `CrashContext.h/.cpp` | GPUが止まったときに知りたい、アプリの状態 |
| `CrashDrill.h/.cpp` | クラッシュ解析の練習 |
| `CrashOutbox.h/.cpp` | ダンプとログを、outboxの中の新しいフォルダーへ写す |
| `CrashReport.h/.cpp` | デバイスを作る前に呼ぶ |
| `Culling.h/.cpp` | 見える物を、コンピュートシェーダーで選び、描く命令をGPUの中で作る |
| `DebugLayer.h/.cpp` | シェーダーの中まで調べる |
| `DepthPyramid.h/.cpp` | 深度を、半分ずつ縮めた画像 |
| `DescriptorHeap.h/.cpp` | ヒープから借りている、続いた番号の範囲 |
| `Device.h/.cpp` | 機能ごとの対応 |
| `DirectStorageLoader.h/.cpp` | 圧縮したデータを展開する場所 |
| `DrillGate.h/.cpp` | 前の演習からの時間を渡す |
| `DumpFile.h/.cpp` | GPUが止まったときの、.dxdmpの作成を準備する |
| `DumpOptions.h/.cpp` | ダンプのために、ドライバーに何を集めさせるか |
| `EnvironmentLight.h/.cpp` | 周りの景色 |
| `Error.h` | HRESULTを例外にする |
| `Files.h/.cpp` | EXEがあるフォルダー |
| `FrameReport.h/.cpp` | 1フレームの記録 |
| `FrameRing.h/.cpp` | 同時に進めるフレームの置き場所 |
| `Gallery.h/.cpp` | 場面の手前側にある、大きな絵が両側に並ぶ通路 |
| `Geometry.h/.cpp` | 頂点バッファーに並べる、1頂点分の値 |
| `GeometryCounter.h/.cpp` | 三角形とシェーダーの回数を、GPUに数えさせる |
| `Gltf.h/.cpp` | glTF 2.0の.gltfファイルを読む |
| `GpuMemory.h/.cpp` | VRAMの大きなヒープを、分けて貸し出す |
| `GpuModel.h/.cpp` | VRAMに置いたモデル |
| `GpuTimer.h/.cpp` | GPUの時間を、区間ごとに測る |
| `Image.h/.cpp` | COMを使う間、生かしておく |
| `ImageQuality.h/.cpp` | 元の画像と、非可逆の変換をした後の画像の近さ |
| `IndexAllocator.h` | 0から並ぶ番号を、続けて何個かまとめて貸し出す |
| `Json.h/.cpp` | JSONの値1つ |
| `Leaves.h/.cpp` | 葉の付いた小枝の画像 |
| `LinearMath.h` | 3つの値の組 |
| `LoadComparison.h/.cpp` | すべての方法を、同じ絵と同じ書き込み先で、rounds回ずつ測り、表をログに書く |
| `LoadMethod.h/.cpp` | 絵を読む方法 |
| `Log.h/.cpp` | 1行を、コンソールとログファイルの両方に書く |
| `Markers.h` | PIXの区間と目印 |
| `MaterialShow.h/.cpp` | 材質の見本 |
| `MemoryPlan.h/.cpp` | 寿命の重ならないテクスチャを、同じ場所に置く計画 |
| `Mesh.h/.cpp` | 1つの形が、大きなバッファーのどこにあるか |
| `Meshlet.h/.cpp` | 1つのメッシュレット |
| `MeshOptimizer.h/.cpp` | 頂点シェーダーの結果を使い回しやすい順に、三角形と頂点を並べ替える |
| `MeshRenderer.h/.cpp` | 物ごとに違う値 |
| `MipGenerator.h/.cpp` | テクスチャの0段目から、残りの段をコンピュートシェーダーで作る |
| `Model.h` | 表面の性質 |
| `ModelFile.h/.cpp` | 本書の独自形式 |
| `ObjectList.h` | 1フレームで場面にある、すべての物 |
| `OpacityMap.h/.cpp` | 画像の中の位置 |
| `OverlapReport.h/.cpp` | 描画のキューと計算のキューの仕事を組み合わせ、続けて動かす場合と、重ねる場合の時間を比べて、ログに書く |
| `PackedTexture.h/.cpp` | 見出しだけを読む |
| `Picture.h/.cpp` | 番号を大きく描いた、正方形の絵を作る |
| `Pipeline.h/.cpp` | 中身を指定して、ルートシグネチャを作る |
| `PipelineBuilder.h/.cpp` | PSOを、裏のスレッドで作る |
| `PipelineLibrary.h/.cpp` | ドライバーが変換したPSOを、アプリのファイルに残す |
| `PipelineReport.h/.cpp` | 32種類のPSOを用意する時間を、スレッドの数と、キャッシュの条件を変えて比べる |
| `PrivateText.h/.cpp` | 隠したい文字と、代わりに書く文字 |
| `RayScene.h/.cpp` | レイを当てるための場面 |
| `ReadFileLoader.h/.cpp` | ReadFileと、自分で持つスレッドとコピーキューで読む |
| `Reflections.h/.cpp` | レイを飛ばしてから、色を決めるまでの進め方 |
| `ReleaseQueue.h/.cpp` | GPUがまだ使っているかもしれない物を預かり、使い終わってから壊す |
| `RenderGraph.h/.cpp` | 1フレームのパスの一覧 |
| `RenderTexture.h/.cpp` | GPUが書き、その後でシェーダーから読むテクスチャ |
| `SceneRenderer.h/.cpp` | 1フレーム分の描画を組み立てる |
| `Shader.h/.cpp` | EXEの隣のShadersフォルダーから、コンパイル済みのシェーダーを読む |
| `ShadowMap.h/.cpp` | 光の側から見た奥行きを描く、テクスチャの大きさ |
| `SkyRenderer.h/.cpp` | 何も描かれていない画素に、空を描く |
| `Statistics.h/.cpp` | くり返し測った値の要約 |
| `StreamingPlan.h/.cpp` | 画面の1画素に、画像の1画素が当たる段 |
| `StreamingTexture.h/.cpp` | すべての段の番地だけを持つ画像（予約リソース） |
| `StructureBuffer.h/.cpp` | 加速構造の置き場所の区切り（256バイト）に、切り上げる |
| `SwapChain.h/.cpp` | ウィンドウに見せる絵の置き場所 |
| `Text.h` | UTF-8とワイド文字の変換 |
| `Texture.h/.cpp` | シェーダーから読む画像 |
| `TextureFile.h/.cpp` | 形式の最小単位 |
| `TextureLoader.h` | 画像の一部の段を、描画と並行に読み込む係 |
| `TextureUpload.h/.cpp` | ファイルのfirstMip段目からmipCount段分を、bufferからtextureの同じ段へ写す命令を記録する |
| `TilePool.h/.cpp` | 借りているタイルの番号 |
| `TimeoutReport.h/.cpp` | GPUを途中で止められる細かさと、TDRの待ち時間の設定を調べて、ログに書く |
| `ToneMapper.h/.cpp` | 広い範囲の明るさを、画面に出せる0〜1に収める |
| `UnitLoad.h/.cpp` | GPUの、狙ったユニットだけを忙しくする負荷 |
| `UnitReport.h/.cpp` | 狙ったユニットの負荷を1つずつ動かし、1秒あたりの仕事の量をログに書く |
| `UploadRing.h/.cpp` | 1フレームだけ使う値を、GPUへ渡す場所 |
| `Visibility.h` | 球が、画面に写る範囲に少しでも入っているか |
| `Window.h/.cpp` | ウィンドウと入力 |
| `WorkerPool.h/.cpp` | 仕事を手分けする、待機中のスレッドの集まり |
| `WorkGraph.h/.cpp` | 始まりのノードが1つだけの、ワークグラフ |
| `main.cpp` | 起動、引数の処理、フレームのくり返し |
| `budget.json` | GPU、CPU、VRAMの予算 |
| `Converter/` | 画像とモデルを変換する道具 |
| `Triage/` | ダンプの分類と、記号ファイルの保管 |
| `Tests/` | 単体テスト110個 |
| `Shaders/` | HLSLが50個 |

### 公開されている関数

```cpp
// Aftermath.h
void EnableAftermath()
bool StartAftermath(ID3D12Device* device)
void MarkForAftermath(ID3D12GraphicsCommandList* list, std::string_view text)
void NameForAftermath(ID3D12Resource* resource)
void WaitForAftermath()

// AsyncCompute.h
AsyncCompute: explicit AsyncCompute(const Device& device)
AsyncCompute: void BeginFrame(UINT frameIndex)
AsyncCompute: GpuTimer& Timer()
AsyncCompute: const GpuTimer& Timer() const
AsyncCompute: template <typename Function> UINT64 Submit(const CommandQueue& other, UINT64 value, Function&& record)
AsyncCompute: const CommandQueue& Queue() const

// Barrier.h
void BufferBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* buffer, const ResourceUse& before, const ResourceUse& after)
D3D12_TEXTURE_BARRIER MakeTextureBarrier(ID3D12Resource* texture, const ResourceUse& before, const ResourceUse& after, UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES)
void TextureBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* texture, const ResourceUse& before, const ResourceUse& after, UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES)

// BarrierPlan.h
bool IsWrite(const ResourceUse& use)
std::vector<bool> FindNeededPasses(const std::vector<bool>& keep, std::span<const TextureAccess> accesses, std::uint32_t passCount)
std::vector<PlannedBarrier> PlanBarriers(std::span<const ResourceUse> outside, std::span<const TextureAccess> accesses, std::uint32_t passCount)

// Bloom.h
Bloom: Bloom(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height)
Bloom: void AddPasses(RenderGraph& graph, RenderGraph::TextureId scene, D3D12_GPU_DESCRIPTOR_HANDLE sceneView)
Bloom: const RenderTexture& Result() const

// Breadcrumbs.h
std::string FindMarkerPath(const BreadcrumbTrail& trail)
std::vector<std::string> DescribeBreadcrumbs(const BreadcrumbTrail& trail, UINT around)

// Budget.h
Budget: static Budget Parse(std::string_view text)
BudgetLine: bool IsMet() const
BudgetMeter: void Add(std::string_view name, double value)
BudgetMeter: std::vector<BudgetLine> Compare(const Budget& budget) const
bool AllMet(std::span<const BudgetLine> lines)

// BudgetRun.h
BudgetRun: explicit BudgetRun(Budget budget)
BudgetRun: Camera View() const
BudgetRun: bool Add(std::span<const GpuTimer::Result> gpuTimes, double cpu, double vram)
BudgetRun: bool Report() const

// Buffer.h
Microsoft::WRL::ComPtr<ID3D12Resource> CreateBuffer(const Device& device, D3D12_HEAP_TYPE heapType, UINT64 size, const wchar_t* name, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
GpuResource CreateStaticBuffer(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands, std::span<const std::byte> data, const wchar_t* name)

// BushShape.h
BushShape: BushShape(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands, const GeometryPool& geometry, UINT mesh, const Image& leaf)
BushShape: D3D12_GPU_VIRTUAL_ADDRESS Address(UINT detail) const

// BusyLoad.h
GpuLoad: explicit GpuLoad(const Device& device)
GpuLoad: std::uint64_t Completed() const
CpuLoad: explicit CpuLoad(std::size_t threadCount)

// BusyWork.h
BusyWork: explicit BusyWork(const Device& device)
BusyWork: void Record(ID3D12GraphicsCommandList* list, UINT groupCount) const

// Camera.h
Camera: Camera(const Float3& position, float yaw, float pitch)
Camera: void Turn(float yaw, float pitch)
Camera: void Move(const Float3& amount)
Camera: Float4x4 View() const
Camera: const Float3& Position() const
Camera: Float3 Forward() const
Camera: Float4x4 Rotation() const

// CommandContext.h
CommandContext: CommandContext(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name)
CommandContext: ID3D12GraphicsCommandList10* Begin()
CommandContext: ID3D12CommandList* End()

// CommandQueue.h
CommandQueue: CommandQueue(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name)
CommandQueue: UINT64 Execute(std::span<ID3D12CommandList* const> lists)
CommandQueue: UINT64 Execute(ID3D12CommandList* list)
CommandQueue: UINT64 Signal()
CommandQueue: bool IsComplete(UINT64 value) const
CommandQueue: void Wait(UINT64 value) const
CommandQueue: void WaitFor(const CommandQueue& other, UINT64 value) const
CommandQueue: void WaitIdle() noexcept
CommandQueue: ID3D12CommandQueue* Get() const
CommandQueue: ID3D12Fence* Fence() const

// CrashBucket.h
std::string MakeBucketKey(const CrashFacts& facts)
std::string RemoveChangingNumbers(std::string_view text)

// CrashContext.h
void UpdateCrashContext(const CrashContext& context)
CrashContext LatestCrashContext()
std::string DescribeContext(const CrashContext& context, std::string_view executable)
std::string ExecutableId()
std::string ExecutableIdOf(std::span<const std::byte> file)

// CrashDrill.h
void RunCrashDrill(const Device& device, std::span<const std::string_view> arguments)

// CrashOutbox.h
std::filesystem::path KeepCrashFiles(const std::filesystem::path& outbox, const std::filesystem::path& dump, std::string_view log, std::size_t keep)
SessionMark: explicit SessionMark(const std::filesystem::path& file)
SessionMark: bool PreviousFailed() const
SessionMark: void Finish()

// CrashReport.h
void EnableDred()
void ReportDeviceRemoved(ID3D12Device* device)

// Culling.h
Culling: Culling(const Device& device, const MeshRenderer& meshes)
Culling: void BeginFrame(UINT frameIndex)
Culling: void Select(ID3D12GraphicsCommandList10* list, Pass pass, const Input& input)
Culling: bool HasGraph() const
Culling: void Draw(ID3D12GraphicsCommandList* list, Pass pass, GeometryPath path) const
Culling: void EndFrame(ID3D12GraphicsCommandList7* list) const
Culling: const std::array<UINT, PassCount>& Counts() const
Culling: const std::array<UINT, PassCount>& ListCounts() const

// DebugLayer.h
void EnableDebugLayer()
DWORD StartDebugMessages(ID3D12Device* device)
void FinishDebugLayer(ID3D12DebugDevice* last, DWORD cookie)

// DepthPyramid.h
DepthPyramid: DepthPyramid(const Device& device, GpuMemory& memory, DescriptorHeap& descriptors, UINT width, UINT height)
DepthPyramid: void Build(ID3D12GraphicsCommandList7* list, UINT depth) const
DepthPyramid: ID3D12Resource* Get() const
DepthPyramid: UINT Width() const
DepthPyramid: UINT Height() const
DepthPyramid: UINT FirstLevel() const
DepthPyramid: UINT LevelCount() const

// DescriptorHeap.h
DescriptorRange: DescriptorRange() = default
DescriptorRange: DescriptorRange(DescriptorHeap& heap, UINT first, UINT count)
DescriptorRange: DescriptorRange(DescriptorRange&& other) noexcept
DescriptorRange: : heap_(std::exchange(other.heap_, nullptr)), first_(other.first_), count_(other.count_)
DescriptorRange: D3D12_CPU_DESCRIPTOR_HANDLE Cpu(UINT index = 0) const
DescriptorRange: D3D12_GPU_DESCRIPTOR_HANDLE Gpu(UINT index = 0) const
DescriptorRange: UINT Index(UINT index = 0) const
DescriptorHeap: explicit DescriptorHeap(const Device& device)
DescriptorHeap: DescriptorRange Allocate(UINT count = 1)
DescriptorHeap: ID3D12DescriptorHeap* Get() const
DescriptorHeap: UINT FreeCount() const

// Device.h
Device: explicit Device(const DeviceOptions& options =
Device: ID3D12Device16* Get() const
Device: const DeviceFeatures& Features() const
Device: IDXGIFactory6* Factory() const
Device: VideoMemory QueryVideoMemory() const
Device: bool HoldClocks() const
Device: bool DisableShaderCaches() const
Device: void Check(HRESULT hr, std::string_view api, const std::source_location& where = std::source_location::current()) const
Device: void Remove() const
Device: void CheckRemoved(const std::source_location& where = std::source_location::current()) const

// DirectStorageLoader.h
DirectStorageLoader: DirectStorageLoader(const Device& device, Compression compression, Decompressor decompressor)
DirectStorageLoader: const char* Name() const override
DirectStorageLoader: void Add(const std::filesystem::path& path) override
DirectStorageLoader: void Request(const Job& job) override
DirectStorageLoader: void Submit() override
DirectStorageLoader: void Cancel(std::size_t index) override
DirectStorageLoader: std::vector<Result> TakeFinished() override

// DrillGate.h
std::chrono::seconds RemainingWait(std::chrono::seconds sinceLast)
bool ConfirmGpuHang()

// DumpFile.h
void StartDumpFile(ID3D12Device* device, const D3D12_FEATURE_DATA_DUMP_FILE& support, const DumpOptions& options)
void WaitForDump()

// DumpOptions.h
DumpOptions ParseDumpOptions(std::span<const std::string_view> arguments)
D3D12_DUMP_FILE_DRIVER_OPTIONS SupportedOptions(D3D12_DUMP_FILE_DRIVER_OPTIONS options, UINT mask)
std::string DescribeOptions(D3D12_DUMP_FILE_DRIVER_OPTIONS options)

// EnvironmentLight.h
EnvironmentLight: EnvironmentLight(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors)
EnvironmentLight: UINT IrradianceIndex() const
EnvironmentLight: UINT BlurredSkyIndex() const
EnvironmentLight: UINT BrdfTableIndex() const
EnvironmentLight: D3D12_GPU_DESCRIPTOR_HANDLE SkyView() const

// Error.h
throw std::runtime_error(std::format("
inline void ThrowIfFailed(HRESULT hr, std::string_view api, const std::source_location& where = std::source_location::current())
const DWORD error = GetLastError()
ThrowError(error == ERROR_SUCCESS ? E_FAIL

// Files.h
std::filesystem::path ExecutableFolder()
std::filesystem::path UserDataFolder()
std::vector<std::byte> ReadFileBytes(const std::filesystem::path& path)

// FrameReport.h
FrameLimit FindFrameLimit(const FrameSample& sample)
FrameRecorder: void Start(std::size_t frameCount)
FrameRecorder: bool Add(double interval, double cpu, double gpu, std::size_t delay)
FrameRecorder: std::span<const FrameSample> Samples() const
std::vector<std::string> DescribeFrames(std::span<const FrameSample> samples)
void SaveFrames(const std::filesystem::path& path, std::span<const FrameSample> samples)

// FrameRing.h
FrameRing: FrameRing(const Device& device, CommandQueue& queue)
FrameRing: UINT CurrentIndex() const
FrameRing: ReleaseQueue& Releases()
FrameRing: void WaitForFreeSlot() const
FrameRing: void BeginFrame(std::size_t listCount)
FrameRing: template <typename Function> void Record(std::size_t index, Function&& record)
FrameRing: const CommandQueue& Queue() const
FrameRing: UINT64 LastSubmitted() const
FrameRing: void WaitBefore(std::size_t index, const CommandQueue& other, UINT64 value)
FrameRing: void EndFrame(SwapChain& swapChain)

// Gallery.h
Gallery: Gallery(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors)
Gallery: void AddTo(ObjectList& objects, UINT cube, const Float4x4& viewProjection, const Float3& cameraPosition, float pixelScale, UINT tileLimit, ReleaseQueue& releases)
Gallery: void Reload()
Gallery: void NextLoader()
Gallery: void ToggleMipColors()
Gallery: const Usage& LastUsage() const

// Geometry.h
MeshData MakeCube()
MeshData MakeSphere(int slices = 32, int stacks = 16)

// GeometryCounter.h
GeometryCounter: explicit GeometryCounter(const Device& device)
GeometryCounter: void BeginFrame(UINT frameIndex)
GeometryCounter: void Begin(ID3D12GraphicsCommandList* list, UINT scope) const
GeometryCounter: void End(ID3D12GraphicsCommandList* list, UINT scope) const
GeometryCounter: void EndFrame(ID3D12GraphicsCommandList* list, UINT count)
GeometryCounter: const Counts& Latest() const

// Gltf.h
Model LoadGltf(const std::filesystem::path& path)

// GpuMemory.h
GpuMemory: explicit GpuMemory(const Device& device)
GpuMemory: Allocation Allocate(UINT64 size)
GpuMemory: void LogUsage() const
GpuResource: GpuResource() = default
GpuResource: GpuResource(const Device& device, GpuMemory& memory, const D3D12_RESOURCE_DESC1& desc, D3D12_BARRIER_LAYOUT layout, const D3D12_CLEAR_VALUE* clear, const wchar_t* name)
GpuResource: ID3D12Resource* Get() const
GpuResource: ID3D12Heap* Heap() const

// GpuModel.h
GpuModel: GpuModel(GeometryPool& geometry, const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors, const MipGenerator& mips, const Model& model)
GpuModel: void AddTo(ObjectList& objects, const Float4x4& world) const

// GpuTimer.h
GpuTimer: GpuTimer(const Device& device, const CommandQueue& queue)
GpuTimer: void BeginFrame(UINT frameIndex)
GpuTimer: UINT Reserve(std::string_view name)
GpuTimer: void Begin(ID3D12GraphicsCommandList* list, UINT scope) const
GpuTimer: void End(ID3D12GraphicsCommandList* list, UINT scope) const
GpuTimer: void EndFrame(ID3D12GraphicsCommandList* list) const
GpuTimer: std::span<const Result> Results() const

// Image.h
ComLibrary: ComLibrary()
Image WhiteImage()
Image LoadImageFile(std::wstring_view fileName)

// ImageQuality.h
double Psnr(const Image& original, const Image& converted)

// IndexAllocator.h
IndexAllocator: explicit IndexAllocator(std::uint32_t capacity)
IndexAllocator: std::optional<std::uint32_t> Allocate(std::uint32_t count)
IndexAllocator: void Free(std::uint32_t first, std::uint32_t count)
IndexAllocator: std::uint32_t FreeCount() const
IndexAllocator: std::uint32_t LargestFree() const

// Json.h
Json: static Json Parse(std::string_view text)
Json: const std::string& String() const
Json: double Number() const
Json: std::size_t Index() const
Json: const Array& Items() const
Json: const Object& Members() const
Json: const Json* Find(std::string_view key) const

// Leaves.h
Image MakeLeafImage()
MeshData MakeBush(int count)

// LinearMath.h
inline float Length(const Float3& v)
inline Float3 Normalize(const Float3& v)
inline Float4x4 RotationX(float angle)
const float c = std::cos(angle)
const float s = std::sin(angle)
inline Float4x4 RotationY(float angle)
inline Float4x4 RotationZ(float angle)
inline Float4x4 Perspective(float fovY, float aspect, float nearZ)
const float focal = 1.0f / std::tan(fovY / 2.0f)
inline Float4x4 LookTo(const Float3& forward)
const Float3 right = Normalize(Cross(
const Float3 up = Cross(forward, right)

// LoadComparison.h
void CompareLoadMethods(const Device& device, std::size_t rounds)

// LoadMethod.h
std::span<const LoadMethod> AllLoadMethods()
std::unique_ptr<TextureLoader> CreateTextureLoader(const Device& device, const LoadMethod& method)
std::filesystem::path PicturePath(int number)

// Log.h
void WriteLog(std::string_view line) noexcept
std::string RecentLog()
std::filesystem::path LogPath()
void Log(std::format_string<Args...> text, Args&&... args)
WriteLog(std::format(text, std::forward<Args>(args)...))

// MaterialShow.h
MaterialShow: MaterialShow(const Device& device, const MeshRenderer& meshes)
MaterialShow: void Start(Timing timing, ReleaseQueue& releases)
MaterialShow: void Update(UploadRing& uploads, UINT texture)
MaterialShow: void CreateAll(PipelineBuilder& builder, PipelineLibrary* library)
MaterialShow: void RemoveAll()
MaterialShow: void Draw(ID3D12GraphicsCommandList* list, const MeshInfo& sphere) const

// MemoryPlan.h
MemoryPlan PlanMemory(std::span<const MemoryRequest> requests)

// Mesh.h
GeometryPool: UINT Add(const MeshData& data)
GeometryPool: const GeometryPool& Upload(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands)
GeometryPool: void Bind(ID3D12GraphicsCommandList* list) const
GeometryPool: void BindMeshlets(ID3D12GraphicsCommandList* list, UINT firstParameter) const
GeometryPool: D3D12_GPU_VIRTUAL_ADDRESS Vertices() const
GeometryPool: D3D12_GPU_VIRTUAL_ADDRESS Indices() const
GeometryPool: D3D12_GPU_VIRTUAL_ADDRESS Infos() const
GeometryPool: D3D12_GPU_VIRTUAL_ADDRESS Meshlets() const
GeometryPool: UINT Count() const
GeometryPool: D3D12_RAYTRACING_GEOMETRY_DESC RayGeometry(UINT mesh) const
GeometryPool: const MeshInfo& Info(UINT mesh) const

// Meshlet.h
MeshletData BuildMeshlets(const MeshData& mesh)

// MeshOptimizer.h
void OptimizeMesh(MeshData& mesh)
float CacheMissesPerTriangle(std::span<const std::uint32_t> indices, std::size_t cacheSize)

// MeshRenderer.h
static_assert(offsetof(FrameConstants, cameraPosition) == 128 && offsetof(FrameConstants, toLight) == 144 && offsetof(FrameConstants, shadowMap) == 160 && sizeof(FrameConstants) == 188)
const char* ToText(GeometryPath path)
MeshRenderer: MeshRenderer(const Device& device, std::span<const DXGI_FORMAT> renderTargetFormats, DXGI_FORMAT depthFormat)
MeshRenderer: void Begin(ID3D12GraphicsCommandList* list, const GeometryPool& geometry, const Input& input, GeometryPath path) const
MeshRenderer: void BeginShadow(ID3D12GraphicsCommandList* list, const GeometryPool& geometry, const Input& input, GeometryPath path) const
MeshRenderer: Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateVariant(std::span<const std::byte> pixelShader, const wchar_t* name, PipelineLibrary* library = nullptr) const
MeshRenderer: ID3D12PipelineState* CommonPipeline() const
MeshRenderer: ID3D12RootSignature* RootSignature() const
MeshRenderer: static void SetList(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS items, D3D12_GPU_VIRTUAL_ADDRESS state)
MeshRenderer: void SetObjects(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS objects) const

// MipGenerator.h
MipGenerator: explicit MipGenerator(const Device& device)

// ModelFile.h
void SaveModel(const Model& model, const std::filesystem::path& path)
Model LoadModel(const std::filesystem::path& path)

// ObjectList.h
ObjectList: void Clear()
ObjectList: void Add(const ObjectConstants& object)
ObjectList: void AddBush(const ObjectConstants& object)
ObjectList: std::span<const ObjectConstants> All() const
ObjectList: UINT Count() const
ObjectList: UINT SolidCount() const
ObjectList: D3D12_GPU_VIRTUAL_ADDRESS Write(UploadRing& ring) const

// OpacityMap.h
void Subdivide(const UvTriangle& triangle, std::uint32_t level, const std::function<void(const UvTriangle&)>& visit)
MicroState Classify(const Image& image, const UvTriangle& triangle)
OpacityMap BakeOpacity(const Image& image, const UvTriangle& triangle, std::uint32_t level)

// OverlapReport.h
void ReportOverlap(const Device& device, UINT rounds)

// PackedTexture.h
PackedTexture LoadPackedTexture(const std::filesystem::path& path)
void SavePackedTexture(const std::filesystem::path& path, PackedTexture texture, std::span<const std::vector<std::byte>> data)

// Picture.h
Image MakePicture(int number, UINT size)
std::vector<Image> MakeMips(Image image)

// Pipeline.h
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateRootSignature(const Device& device, const D3D12_ROOT_SIGNATURE_DESC1& contents, const wchar_t* name)
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device, ID3D12RootSignature* rootSignature, std::span<const std::byte> shader, const wchar_t* name, D3D12_PIPELINE_STATE_FLAGS flags = D3D12_PIPELINE_STATE_FLAG_NONE)
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(const Device& device, const GraphicsPipelineDesc& contents, const wchar_t* name, PipelineLibrary* library = nullptr)

// PipelineBuilder.h
PipelineBuilder: explicit PipelineBuilder(std::size_t threadCount)
PipelineBuilder: std::future<Pipeline> Request(std::function<Pipeline()> create)

// PipelineLibrary.h
PipelineLibrary: PipelineLibrary(const Device& device, std::filesystem::path path)
PipelineLibrary: Microsoft::WRL::ComPtr<ID3D12PipelineState> Get(const std::wstring& name, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc)
PipelineLibrary: void Save()
PipelineLibrary: std::size_t CreatedCount() const

// PipelineReport.h
void ReportPipelines(const Device& device)

// PrivateText.h
std::string HidePrivateText(std::string_view text, std::span<const PrivateWord> words)
std::vector<PrivateWord> FindPrivateWords()

// RayScene.h
RayScene: RayScene(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors, const GeometryPool& geometry)
RayScene: Instances Write(UploadRing& uploads, const ObjectList& objects, D3D12_GPU_VIRTUAL_ADDRESS bush, D3D12_GPU_VIRTUAL_ADDRESS bushShadow) const
RayScene: void Build(ID3D12GraphicsCommandList10* list, const Instances& instances) const
RayScene: UINT Index() const

// ReadFileLoader.h
ReadFileLoader: ReadFileLoader(const Device& device, std::size_t threadCount)
ReadFileLoader: const char* Name() const override
ReadFileLoader: void Add(const std::filesystem::path& path) override
ReadFileLoader: void Request(const Job& job) override
ReadFileLoader: void Submit() override
ReadFileLoader: void Cancel(std::size_t index) override
ReadFileLoader: std::vector<Result> TakeFinished() override

// Reflections.h
const char* ToText(TraceOrder order)
Reflections: Reflections(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands)
Reflections: void BeginFrame(UINT frameIndex)
Reflections: const WaveCounts& LatestWaves() const
Reflections: void CopyWaves(ID3D12GraphicsCommandList7* list)
Reflections: D3D12_GPU_VIRTUAL_ADDRESS WriteView(UploadRing& uploads, const Camera& camera, float fovY, UINT width, UINT height, const Textures& textures) const
Reflections: void DrawBushes(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry, const MeshRenderer::Input& input, D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height) const
Reflections: void Draw(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry, const MeshRenderer::Input& input, D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height, TraceOrder order) const

// ReleaseQueue.h
ReleaseQueue: template <typename T> void Retire(T&& object)
ReleaseQueue: void OnSubmitted(UINT64 finished)
ReleaseQueue: void Collect(const CommandQueue& queue)

// RenderGraph.h
RenderGraph: void Clear()
RenderGraph: TextureId Import(ID3D12Resource* texture, const ResourceUse& outside, bool keep = false)
RenderGraph: TextureId Use(RenderTexture& texture)
RenderGraph: void AddPass(std::string_view name, std::initializer_list<Access> accesses, RecordFunction record)
RenderGraph: void StartList()
RenderGraph: void Compile(const Device& device, GpuTimer& timer)
RenderGraph: std::size_t ListCount() const
RenderGraph: void Record(std::size_t index, ID3D12GraphicsCommandList10* list, const GpuTimer& timer) const

// RenderTexture.h
RenderTexture: RenderTexture(const Device& device, DescriptorHeap& descriptors, const Desc& desc, const wchar_t* name)
RenderTexture: const D3D12_RESOURCE_ALLOCATION_INFO& AllocationInfo() const
RenderTexture: void Place(const Device& device, ID3D12Heap* heap, UINT64 offset)
RenderTexture: void PlaceAlone(const Device& device)
RenderTexture: void Remove()
RenderTexture: ID3D12Resource* Get() const
RenderTexture: void Clear(ID3D12GraphicsCommandList* list) const
RenderTexture: D3D12_CPU_DESCRIPTOR_HANDLE Target() const
RenderTexture: D3D12_GPU_DESCRIPTOR_HANDLE Output() const
RenderTexture: UINT OutputIndex() const
RenderTexture: D3D12_GPU_DESCRIPTOR_HANDLE View() const
RenderTexture: UINT Index() const

// SceneRenderer.h
SceneRenderer: SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands, UINT width, UINT height)
SceneRenderer: void Resize(UINT width, UINT height)
SceneRenderer: void ReloadTextures(CommandQueue& queue, CommandContext& commands, ReleaseQueue& releases)
SceneRenderer: void Render(FrameRing& ring, const SwapChain& swapChain, const Camera& camera, float seconds)
SceneRenderer: void AdjustExposure(float stops)
SceneRenderer: float ExposureStops() const
SceneRenderer: void TogglePictureLimit()
SceneRenderer: void ReloadPictures()
SceneRenderer: void NextPictureLoader()
SceneRenderer: void ToggleMipColors()
SceneRenderer: const Gallery::Usage& PictureUsage() const
SceneRenderer: void NextGeometryPath()
SceneRenderer: GeometryPath Path() const
SceneRenderer: void ToggleRayShadows()
SceneRenderer: bool RayShadowsEnabled() const
SceneRenderer: void NextTraceOrder()
SceneRenderer: TraceOrder CurrentTraceOrder() const
SceneRenderer: const Reflections::WaveCounts& ReflectionWaves() const
SceneRenderer: void NextBushDetail()
SceneRenderer: UINT BushDetail() const
SceneRenderer: void ToggleReflections()
SceneRenderer: bool ReflectionsEnabled() const
SceneRenderer: void ToggleOcclusion()
SceneRenderer: bool OcclusionEnabled() const
SceneRenderer: void ToggleBloom()
SceneRenderer: void ToggleAsync()
SceneRenderer: bool AsyncEnabled() const
SceneRenderer: void SetLoad(UnitLoad::Kind kind, UINT amount)
SceneRenderer: void ShowMaterials(MaterialShow::Timing timing, ReleaseQueue& releases)
SceneRenderer: const Culling& DrawnObjects() const
SceneRenderer: UINT ObjectCount() const
SceneRenderer: const GeometryCounter::Counts& GeometryCounts() const
SceneRenderer: std::vector<GpuTimer::Result> GpuTimes() const
SceneRenderer: double LatestGpuFrameTime() const

// Shader.h
std::vector<std::byte> LoadShader(std::wstring_view fileName)
std::wstring ShaderHash(std::span<const std::byte> shader)

// ShadowMap.h
Float4x4 LightViewProjection(const Float3& toLight, const Float3& center, float radius)

// SkyRenderer.h
SkyRenderer: SkyRenderer(const Device& device, DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat)
SkyRenderer: void Draw(ID3D12GraphicsCommandList* list, const Camera& camera, float fovY, float aspect, D3D12_GPU_DESCRIPTOR_HANDLE sky, const Float3& toSun) const

// Statistics.h
Summary Summarize(std::vector<double> values)
double Percentile(std::vector<double> values, double percent)

// StreamingPlan.h
float WantedMip(float distance, float pixelScale, float worldSize, std::uint32_t textureSize)
StreamingPlan PlanStreaming(std::span<const StreamedTexture> textures, std::span<const std::uint32_t> tileCounts, std::uint32_t capacity)

// StreamingTexture.h
StreamingTexture: StreamingTexture(const Device& device, DescriptorHeap& descriptors, const TextureInfo& info, UINT baseMip, const wchar_t* name)
StreamingTexture: UINT TileCount(UINT mip) const
StreamingTexture: void Map(CommandQueue& queue, const TilePool& pool, UINT mip, TileSet tiles)
StreamingTexture: TileSet Unmap(UINT mip)
StreamingTexture: DescriptorRange ShowFrom(UINT mip)
StreamingTexture: UINT Index() const
StreamingTexture: ID3D12Resource* Get() const

// StructureBuffer.h
UINT64 AlignStructure(UINT64 size)
Microsoft::WRL::ComPtr<ID3D12Resource> CreateStructureBuffer(const Device& device, UINT64 size, const wchar_t* name)
Microsoft::WRL::ComPtr<ID3D12Resource> CreateScratchBuffer(const Device& device, UINT64 size, const wchar_t* name)

// SwapChain.h
SwapChain: SwapChain(const Device& device, CommandQueue& queue, const Window& window)
SwapChain: UINT CurrentIndex() const
SwapChain: ID3D12Resource* CurrentBuffer() const
SwapChain: UINT Width() const
SwapChain: UINT Height() const
SwapChain: D3D12_CPU_DESCRIPTOR_HANDLE CurrentRenderTarget() const
SwapChain: void Resize(UINT width, UINT height)
SwapChain: void WaitForPresentSlot() const
SwapChain: void Present()
SwapChain: void SetVerticalSync(bool enabled)
SwapChain: bool VerticalSync() const
SwapChain: bool TearingSupported() const

// Text.h
inline std::string ToUtf8(std::wstring_view text)
const int length = static_cast<int>(text.size())
const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr)
std::string result(static_cast<std::size_t>(size), '\0')
WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr)
inline std::wstring ToUtf16(std::string_view text)
const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0)
std::wstring result(static_cast<std::size_t>(size), L'\0')
MultiByteToWideChar(CP_UTF8, 0, text.data(), length, result.data(), size)

// Texture.h
Texture: Texture(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors, const MipGenerator& mips, const Image& image, const wchar_t* name)
Texture: Texture(const Device& device, DescriptorHeap& descriptors, GpuResource texture)
Texture: UINT Index() const
Texture: ID3D12Heap* Heap() const

// TextureFile.h
FormatBlock GetFormatBlock(DXGI_FORMAT format)
bool IsValid(const TextureInfo& info)
std::vector<TextureChunk> SplitTexture(const TextureInfo& info, std::uint64_t maxSize)
TextureFile: explicit TextureFile(const std::filesystem::path& path, bool useCache = true)
TextureFile: const TextureInfo& Info() const
TextureFile: void Read(std::uint64_t offset, std::span<std::byte> destination) const
void SaveTextureFile(const std::filesystem::path& path, std::span<const Image> mips, DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)

// TextureLoader.h
TextureLoader: TextureLoader() = default
TextureLoader: virtual ~TextureLoader() = default
TextureLoader: virtual const char* Name() const = 0
TextureLoader: virtual void Add(const std::filesystem::path& path) = 0
TextureLoader: virtual void Request(const Job& job) = 0
TextureLoader: virtual void Submit() = 0
TextureLoader: virtual void Cancel(std::size_t index) = 0
TextureLoader: virtual std::vector<Result> TakeFinished() = 0

// TextureUpload.h
void RecordTextureUpload(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, const TextureInfo& info, UINT firstMip, UINT mipCount, ID3D12Resource* buffer, UINT64 bufferBegin)
void UploadTextureFile(const Device& device, CommandQueue& queue, CommandContext& commands, const TextureFile& file, UINT firstMip, ID3D12Resource* texture)

// TilePool.h
TileSet: TileSet() = default
TileSet: TileSet(TilePool& pool, std::vector<UINT> tiles)
TileSet: TileSet(TileSet&& other) noexcept
TileSet: std::span<const UINT> Tiles() const
TilePool: TilePool(const Device& device, UINT tileCount, const wchar_t* name)
TilePool: std::optional<TileSet> Allocate(UINT count)
TilePool: ID3D12Heap* Heap() const
TilePool: UINT Capacity() const
TilePool: UINT FreeCount() const

// TimeoutReport.h
void ReportTimeout(const Device& device)

// ToneMapper.h
ToneMapper: ToneMapper(const Device& device, DXGI_FORMAT outputFormat)
ToneMapper: void Draw(ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE scene, D3D12_GPU_DESCRIPTOR_HANDLE bloom, float exposure, float bloomAmount) const

// UnitLoad.h
UnitLoad: explicit UnitLoad(const Device& device)
UnitLoad: void Record(ID3D12GraphicsCommandList* list, Kind kind, UINT amount) const
UnitLoad: static std::uint64_t WorkCount(Kind kind)

// UnitReport.h
void ReportUnits(const Device& device, UINT rounds)

// UploadRing.h
UploadRing: UploadRing(const Device& device, UINT64 bytesPerFrame, const wchar_t* name)
UploadRing: void BeginFrame(UINT frameIndex)
UploadRing: template <typename T> D3D12_GPU_VIRTUAL_ADDRESS Write(const T& value)
UploadRing: template <typename T> Array<T> AllocateArray(std::size_t count)

// Visibility.h
inline bool IsSphereVisible(const Float4x4& viewProjection, const Float3& center, float radius)

// Window.h
Window: Window(const wchar_t* title, int clientWidth, int clientHeight)
Window: bool PumpMessages()
Window: void WaitForMessages(DWORD timeout) const
Window: bool TakeKeyPress(unsigned char key)
Window: bool IsKeyDown(unsigned char key) const
Window: POINT TakeMouseMovement()
Window: void SetTitle(const std::wstring& title) const
Window: int ClientWidth() const
Window: int ClientHeight() const
Window: bool IsMinimized() const
Window: int ExitCode() const
Window: UINT Dpi() const
Window: bool IsPerMonitorV2() const
Window: HWND Handle() const
Window: DWORD RefreshRate() const

// WorkerPool.h
WorkerPool: explicit WorkerPool(std::size_t threadCount)
WorkerPool: void Run(std::size_t count, const std::function<void(std::size_t)>& job)

// WorkGraph.h
WorkGraph: WorkGraph(const Device& device, ID3D12RootSignature* rootSignature, std::span<const std::byte> library, const wchar_t* name)
WorkGraph: void Run(ID3D12GraphicsCommandList10* list, UINT slot, std::span<const std::byte> record)

```

## 2. ルートシグネチャ

ヒープを番号で直接読む設定（`CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED`）を使うのは、物の描画、間引き、映り込み、深度のピラミッドです。

| 用途 | 中身 |
|---|---|
| 物の描画（`MeshRenderer`） | `b0` 物の番号（ルート定数）、`b1` フレームの値、`t1` 物の一覧、`t2`〜`t6` 頂点・形・メッシュレット・その頂点・その三角形、`t7`/`t8` メッシュレットの一覧と数。サンプラーは`s0`〜`s2` |
| 間引き（`Culling`。ワークグラフも同じ） | `b0` 物の番号、`b1` フレームの値、`b2` 間引きの設定、`t1` 物の一覧、`t3` 形、`t4` メッシュレット、`u0` 命令、`u1` 命令の数、`u2` 前のフレームで見えたか、`u3`/`u4` メッシュレットの一覧と数 |
| 映り込みと茂み（`Reflections`） | `b1` フレームの値、`b2` 見る位置と画像の番号、`t1`〜`t4` 物・頂点・形・インデックス、`u0` 数えた結果。サンプラーは`s0`〜`s2` |
| トーンマップ | `b0` 定数、`t0` シーン、`t1` ブルーム、`s0` |
| そのほか | ブルーム、空、周りの光、ミップの生成、深度のピラミッド、負荷。それぞれのクラスが持つ |

## 3. ディスクリプタヒープ

シェーダーから見えるヒープは1つで、4,096個です。固定の番号はなく、`DescriptorRange`として借り、壊れるときに返します。

| 借りる物 | 個数 |
|---|---|
| `Texture`、`StreamingTexture`、`RayScene`（TLAS） | 1つずつ |
| `RenderTexture` | 2（読む用と書く用） |
| `DepthPyramid` | 段の数 |
| `EnvironmentLight` | 4（作る間だけ、別に3＋鏡面の段の数） |
| `MipGenerator` | （段の数−1）×2。作る間だけ |

## 4. リソースの状態

パスの間のバリアは、`RenderGraph`が宣言から自動で置きます。

| パス | 読み書き |
|---|---|
| 負荷 | グラフのテクスチャは使わない（中でバッファーのバリアを置く） |
| 加速構造 | グラフのテクスチャは使わない（中でバッファーのバリアを置く） |
| 間引き | グラフのテクスチャは使わない（中でバッファーのバリアを置く） |
| 影 | `shadow`=DepthWrite |
| シーン | `shadow`=PixelShaderRead、`scene`=RenderTarget、`surface`=RenderTarget、`reflectance`=RenderTarget、`depth`=DepthWrite |
| 間引き2 | `depth`=ComputeRead、`pyramid`=ComputeWrite |
| シーン2 | `shadow`=PixelShaderRead、`scene`=RenderTarget、`surface`=RenderTarget、`reflectance`=RenderTarget、`depth`=DepthWrite |
| 映り込み | `shadow`=RayTracingRead、`depth`=RayTracingRead、`surface`=RayTracingRead、`reflectance`=RayTracingRead、`scene`=RayTracingWrite |
| 茂み | `shadow`=RayTracingRead、`depth`=RayTracingRead、`scene`=RayTracingWrite |
| トーン | `scene`=PixelShaderRead、`bloom`=PixelShaderRead、`screen`=RenderTarget |
| トーン | `scene`=PixelShaderRead、`screen`=RenderTarget |

- 画面のバックバッファーは、フレームの前後で`Presentation`（PRESENT）です。
- 寿命が終わったテクスチャは`Unused`です。同じメモリを、ほかのテクスチャが使います。
- 加速構造は、作るとき`BuildWrite`、レイから読むとき`Trace`です。
- 読み込んだ画像は、キューをまたげる`Common`を通します。

## 5. 用語と、未回収の「後の章で説明します」

各章の「第N章で説明します」という予告は、すべて第57章までの範囲を指しています。**行き先のない予告はありません。**

| 章 | 主に導入した用語 |
|---|---|
| 1〜4章 | ランタイム、Agility SDK、デバイス、アダプター、デバッグレイヤー、DRED、Dump Files |
| 5〜8章 | キュー、フェンス、アロケーター、ヒープの種類、DXIL、PSO、ルートシグネチャ |
| 9〜14章 | スワップチェーン、バリア（同期・アクセス・レイアウト）、フレームの多重化、ルート定数 |
| 15〜21章 | 行ベクトル、同次座標、Reversed-Z、ディスクリプタ、ミップマップ、sRGB |
| 22〜30章 | glTF、シャドウマップ、HDR、PBR、ブルーム、レンダーグラフ |
| 31〜38章 | 配置リソース、常駐、DirectStorage、GDeflate、Zstd、GACL、予約リソース |
| 39〜42章 | パーセンタイル、GPU Trace、非同期コンピュート、PSOのキャッシュ |
| 43〜48章 | TDR、パンくず、ページフォルト、記号ファイル、Aftermath |
| 49〜57章 | バインドレス、ExecuteIndirect、メッシュレット、BLASとTLAS、SER、Opacity Micromaps、ワークグラフ、予算 |

## 6. あなたが実機で確認・計測する項目

各章の記入欄に書き込めます。

| 章 | 記入欄 | 確認する項目 |
|---|---|---|
| [1](book/ch01.html) | 9 | 筆者がまだ確かめていないVisual Studioの画面操作（4.2節など、本文に印を付けた箇所） |
| [2](book/ch02.html) | 6 | 拡大率が100%以外のモニターでの表示、手でウィンドウを動かす操作、Visual Studioとタスクマネージャーの画面 |
| [3](book/ch03.html) | 8 | Ampere以外のGPU、GPUを2つ持つPC、デバッガーの画面（4.2節） |
| [4](book/ch04.html) | 3 | 本当にGPUが止まったときの、この章のコードの動き |
| [5](book/ch05.html) | 6 | PIXの画面（4.3節） |
| [6](book/ch06.html) | 11 | GPUアップロードヒープに対応しないPCでの動作 |
| [7](book/ch07.html) | 3 | PIXがPDBを見つけること |
| [8](book/ch08.html) | 3 | PIXのGPUキャプチャと、PIXが第7章のPDBを見つけること |
| [9](book/ch09.html) | 8 | PIXのGPUキャプチャ（4.2節）と、独立フリップになるか（6.2節） |
| [10](book/ch10.html) | 4 | PIXでの見え方（4.2節） |
| [11](book/ch11.html) | 4 | PIXのTiming Captureでの見え方（4.3節） |
| [12](book/ch12.html) | 3 | PIXでの見え方（4.2節） |
| [13](book/ch13.html) | 4 | PIXでの見え方（4.2節） |
| [14](book/ch14.html) | 6 | Vキーを人が押したときの動き、ティアリングの見え方、PresentMonでの測定 |
| [15](book/ch15.html) | 3 | 記入欄だけ |
| [16](book/ch16.html) | 4 | 記入欄だけ |
| [17](book/ch17.html) | 4 | 記入欄だけ |
| [18](book/ch18.html) | 6 | マウスで見回す操作と、手で操作したときの感触 |
| [19](book/ch19.html) | 4 | 記入欄だけ |
| [20](book/ch20.html) | 3 | 記入欄だけ |
| [21](book/ch21.html) | 3 | 記入欄だけ |
| [22](book/ch22.html) | 3 | 記入欄だけ |
| [23](book/ch23.html) | 3 | 記入欄だけ |
| [24](book/ch24.html) | 3 | Rキーの手動操作（読み直しの処理は、自動で呼び出して確認） |
| [25](book/ch25.html) | 3 | 記入欄だけ |
| [26](book/ch26.html) | 4 | 矢印キーでの操作 |
| [27](book/ch27.html) | 4 | 記入欄だけ |
| [28](book/ch28.html) | 3 | 記入欄だけ |
| [29](book/ch29.html) | 4 | Bキーでの切り替え |
| [30](book/ch30.html) | 3 | 記入欄だけ |
| [31](book/ch31.html) | 3 | 記入欄だけ |
| [32](book/ch32.html) | 3 | VRAMが本当に足りなくなった状態 |
| [33](book/ch33.html) | 4 | 記入欄だけ |
| [34](book/ch34.html) | 3 | 記入欄だけ |
| [35](book/ch35.html) | 4 | 記入欄だけ |
| [36](book/ch36.html) | 6 | 記入欄だけ |
| [37](book/ch37.html) | 5 | 記入欄だけ |
| [38](book/ch38.html) | 7 | 記入欄だけ |
| [39](book/ch39.html) | 11 | PIXとNsight Systemsの画面 |
| [40](book/ch40.html) | 19 | Nsight Graphicsの画面 |
| [41](book/ch41.html) | 7 | GPU TraceとPIXの画面 |
| [42](book/ch42.html) | 10 | Advanced Shader Deliveryを使った配信 |
| [43](book/ch43.html) | 7 | 本当にTDRが起きたときの、パンくずと目印の表示 |
| [44](book/ch44.html) | 6 | 独自の情報が、実際の.dxdmpに入ること |
| [45](book/ch45.html) | 26 | GPUを止める演習そのものと、その後のPIXの画面 |
| [46](book/ch46.html) | 19 | 演習1と2で実際に起きることと、PIXの画面 |
| [47](book/ch47.html) | 8 | この章のRendererが作った.dxdmpの分類 |
| [48](book/ch48.html) | 17 | GPUを止めたときに、.nv-gpudmpが作られること |
| [49](book/ch49.html) | 7 | PIXとNsight Graphicsの画面 |
| [50](book/ch50.html) | 9 | PIXとNsight Graphicsの画面 |
| [51](book/ch51.html) | 5 | PIXとNsight Graphicsの画面 |
| [52](book/ch52.html) | 5 | PIXとNsight Graphicsの画面 |
| [53](book/ch53.html) | 4 | PIXとNsight Graphicsの画面 |
| [54](book/ch54.html) | 10 | 並べ替えの効果 |
| [55](book/ch55.html) | 7 | PIXとNsight Graphicsの画面 |
| [56](book/ch56.html) | 5 | 一覧を使う作り方の、NVIDIA GPUでのGPU-Based Validation |
| [57](book/ch57.html) | 6 | NVIDIA GPUでのGPU-Based Validation |
