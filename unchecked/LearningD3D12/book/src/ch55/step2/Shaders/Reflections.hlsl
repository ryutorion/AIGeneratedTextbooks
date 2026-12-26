// なめらかな面に映る物を、レイで調べる。
#include "Shading.hlsli"

SamplerState Sampler : register(s0);

// 1頂点分の値。アプリのVertexと、同じ順に並べる。
struct Vertex
{
    float3 position;
    float3 normal;
    float2 uv;
};
StructuredBuffer<Vertex> Vertices : register(t2);
StructuredBuffer<MeshInfo> Meshes : register(t3);
StructuredBuffer<uint> Indices : register(t4);

struct ReflectionConstants
{
    float3 right;     // 距離1の所で、画面の中央から右端まで
    uint color;       // シーンの色。書く
    float3 up;        // 同じく、上端まで
    uint depth;       // ここから下は、読む画像の番号
    float3 forward;
    uint surface;
    uint reflectance;
    float pixelAngle; // 隣の画素との間の角度
    uint countsWaves; // 1なら、スレッドのまとまりを数える
};
ConstantBuffer<ReflectionConstants> View : register(b2);
RWStructuredBuffer<uint> Waves : register(u0); // まとまりの数、札がそろったまとまりの数、レイの数、葉かどうかを調べた回数

// レイが持って帰る値。小さいほど速い。だれが読み、だれが書くかも決める。callerは、レイを飛ばした側。
struct [raypayload] Payload
{
    float3 color : read(caller) : write(closesthit, miss);
    float roughness : read(miss) : write(caller); // 映している面の粗さ。景色のぼけ方を決める
    uint depth : read(closesthit) : write(caller); // 何回映った先か。0から数える
};
static const uint MaxDepth = 2; // Reflections.cppのMaxDepthと同じ

// カメラから、画素の中央へ向かう向き。奥行きの分が、ちょうど1になる長さ。
float3 PixelDirection(uint2 pixel)
{
    const float2 screen = (pixel + 0.5) / DispatchRaysDimensions().xy * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return View.forward + View.right * screen.x + View.up * screen.y;
}

// 1つの画素の、映り込みを調べる準備。
struct ReflectionRay
{
    RayDesc ray;
    float roughness;
    float3 reflectance;
};

// 空か、粗い面なら、falseを返す。
bool MakeReflectionRay(uint2 pixel, out ReflectionRay result)
{
    result = (ReflectionRay)0;
    const Texture2D<float> depths = ResourceDescriptorHeap[View.depth];
    const Texture2D<float4> surfaces = ResourceDescriptorHeap[View.surface];
    const Texture2D<float4> reflectances = ResourceDescriptorHeap[View.reflectance];
    const float4 surface = surfaces[pixel];
    result.reflectance = reflectances[pixel].rgb * TracedShare(surface.w);
    if (all(result.reflectance == 0.0))
    {
        return false;
    }

    // 深度から、面の位置を求める。Perspectiveでは、深度は「0.1÷奥行き」になる。
    const float3 direction = PixelDirection(pixel);
    const float3 position = Frame.cameraPosition + direction * (0.1 / depths[pixel]);
    const float3 normal = normalize(surface.xyz);

    result.ray.Origin = position + normal * 0.01;
    result.ray.Direction = reflect(normalize(direction), normal);
    result.ray.TMin = 0.0;
    result.ray.TMax = 1000.0;
    result.roughness = surface.w;
    return true;
}

// 映った色を、シーンの色に加える。
void AddReflection(uint2 pixel, float3 reflected)
{
    const RWTexture2D<float4> color = ResourceDescriptorHeap[View.color];
    color[pixel] = min(color[pixel] + float4(reflected, 0.0), 65000.0);
}

// 当たりを探す所から、色を決める所までを、続けて行う。
[shader("raygeneration")]
void RayGeneration()
{
    const uint2 pixel = DispatchRaysIndex().xy;
    ReflectionRay reflection;
    if (MakeReflectionRay(pixel, reflection))
    {
        Payload payload; // colorは、レイの先のシェーダーが書く
        payload.roughness = reflection.roughness;
        payload.depth = 0;
        const RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Frame.rayScene];
        TraceRay(scene, RAY_FLAG_NONE, VisibleMask, 0, 0, 0, reflection.ray, payload);
        AddReflection(pixel, payload.color * reflection.reflectance);
    }
}

// 一緒に動いているスレッドが、これから同じシェーダーを動かすかを調べる。
void CountWave(dx::HitObject hit)
{
    const uint shader = hit.IsHit() ? 1 + hit.GetShaderTableIndex() : 0;
    const bool same = WaveActiveAllEqual(shader);
    const uint lanes = WaveActiveCountBits(true);
    if (WaveIsFirstLane())
    {
        InterlockedAdd(Waves[0], 1);
        InterlockedAdd(Waves[1], same ? 1 : 0);
        InterlockedAdd(Waves[2], lanes);
    }
}

// 並べ替えの頼み方。
static const uint KeepOrder = 0;
static const uint OrderByHit = 1;
static const uint OrderByImage = 2; // 当たり方に加えて、同じ画像を読む物を集める

// 探す所と、色を決める所を分ける。間で、スレッドの並べ替えを頼める。
void TraceInTwoSteps(uint order)
{
    const uint2 pixel = DispatchRaysIndex().xy;
    ReflectionRay reflection;
    if (!MakeReflectionRay(pixel, reflection))
    {
        return;
    }
    Payload payload;
    payload.roughness = reflection.roughness;
    payload.depth = 0;
    const RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Frame.rayScene];
    const dx::HitObject hit =
        dx::HitObject::TraceRay(scene, RAY_FLAG_NONE, VisibleMask, 0, 0, 0, reflection.ray, payload);
    if (order == OrderByHit)
    {
        dx::MaybeReorderThread(hit);
    }
    else if (order == OrderByImage)
    {
        const uint image = hit.IsHit() ? Objects[hit.GetInstanceID()].texture : 0;
        dx::MaybeReorderThread(hit, image, 4); // 下の4ビットだけを見せる
    }
    if (View.countsWaves)
    {
        CountWave(hit); // 並べ替えた後の、並びを調べる
    }
    dx::HitObject::Invoke(hit, payload); // HitSurface、HitMirror、Missのどれかが動く
    AddReflection(pixel, payload.color * reflection.reflectance);
}

[shader("raygeneration")]
void RayGenerationInTwoSteps()
{
    TraceInTwoSteps(KeepOrder);
}

[shader("raygeneration")]
void RayGenerationByHit()
{
    TraceInTwoSteps(OrderByHit);
}

[shader("raygeneration")]
void RayGenerationByImage()
{
    TraceInTwoSteps(OrderByImage);
}

// 何にも当たらなかった。
[shader("miss")]
void Miss(inout Payload payload)
{
    payload.color = SampleSky(WorldRayDirection(), payload.roughness);
}

// 当たった三角形の3つの頂点を、混ぜ合わせた値。
struct Hit
{
    float3 position;
    Surface surface;
};

// 画像の段を選ぶ。隣の画素がないので、距離と面積から見積もる。
float SelectLevel(float triangleArea, float uvArea, float cosine, Texture2D<float4> texture)
{
    float width, height, levels;
    texture.GetDimensions(0, width, height, levels);
    const float footprint = RayTCurrent() * View.pixelAngle / max(cosine, 0.1); // 1画素が覆う、面の上の幅
    return log2(footprint * sqrt(uvArea * width * height / triangleArea));
}

// 当たった所の、画像の座標。
float2 LoadUv(ObjectConstants object, float2 barycentrics)
{
    const MeshInfo mesh = Meshes[object.mesh];
    const uint first = mesh.firstIndex + PrimitiveIndex() * 3;
    const float2 a = Vertices[mesh.baseVertex + Indices[first]].uv;
    const float2 b = Vertices[mesh.baseVertex + Indices[first + 1]].uv;
    const float2 c = Vertices[mesh.baseVertex + Indices[first + 2]].uv;
    return (a + (b - a) * barycentrics.x + (c - a) * barycentrics.y) * object.uvScale;
}

Hit LoadHit(ObjectConstants object, float2 barycentrics)
{
    const MeshInfo mesh = Meshes[object.mesh];
    const uint first = mesh.firstIndex + PrimitiveIndex() * 3;
    const Vertex a = Vertices[mesh.baseVertex + Indices[first]];
    const Vertex b = Vertices[mesh.baseVertex + Indices[first + 1]];
    const Vertex c = Vertices[mesh.baseVertex + Indices[first + 2]];
    const float3 weights = float3(1.0 - barycentrics.x - barycentrics.y, barycentrics);

    const float3x3 world = (float3x3)object.world;
    const float3 edge1 = mul(b.position - a.position, world);
    const float3 edge2 = mul(c.position - a.position, world);
    const float3 face = cross(edge1, edge2);
    const float2 uv1 = (b.uv - a.uv) * object.uvScale;
    const float2 uv2 = (c.uv - a.uv) * object.uvScale;
    const float uvArea = abs(uv1.x * uv2.y - uv1.y * uv2.x);

    Hit hit;
    hit.position = WorldRayOrigin() + WorldRayDirection() * RayTCurrent();
    const float3 normal = a.normal * weights.x + b.normal * weights.y + c.normal * weights.z;
    const float3x3 cofactor = {cross(world[1], world[2]), cross(world[2], world[0]), cross(world[0], world[1])};
    hit.surface.normal = normalize(mul(normal, cofactor)); // Transform.hlsliのTransformNormalと同じ

    const float2 uv = (a.uv * weights.x + b.uv * weights.y + c.uv * weights.z) * object.uvScale;
    const Texture2D<float4> texture = ResourceDescriptorHeap[NonUniformResourceIndex(object.texture)];
    const float level = SelectLevel(length(face), uvArea, abs(dot(normalize(face), WorldRayDirection())), texture);
    hit.surface.color = texture.SampleLevel(Sampler, uv, level).rgb * object.color.rgb;
    hit.surface.metallic = object.metallic;
    hit.surface.roughness = object.roughness;
    return hit;
}

// 当たった所の色。映り込みは、景色で済ませる。
float3 ShadeHit(Hit hit)
{
    const Light light = LightSurface(hit.surface, hit.position, -WorldRayDirection());
    const float3 mirrored = reflect(WorldRayDirection(), hit.surface.normal);
    return light.color + light.reflectance * SampleSky(mirrored, hit.surface.roughness);
}

// 物に当たった。
[shader("closesthit")]
void HitSurface(inout Payload payload, BuiltInTriangleIntersectionAttributes attributes)
{
    payload.color = ShadeHit(LoadHit(Objects[InstanceID()], attributes.barycentrics));
}

// 葉の四角形に、当たりそうになった。画像を読んで、穴なら通り抜けさせる。
[shader("anyhit")]
void TestLeaf(inout Payload payload, BuiltInTriangleIntersectionAttributes attributes)
{
    if (View.countsWaves)
    {
        InterlockedAdd(Waves[3], 1);
    }
    const ObjectConstants object = Objects[InstanceID()];
    const Texture2D<float4> texture = ResourceDescriptorHeap[NonUniformResourceIndex(object.texture)];
    if (texture.SampleLevel(Sampler, LoadUv(object, attributes.barycentrics), 0.0).a < 0.5)
    {
        IgnoreHit(); // ここで戻る。レイは、先へ進む
    }
}

// 葉に当たった。四角形は薄いので、裏から見たら、向きを逆にする。
[shader("closesthit")]
void HitBush(inout Payload payload, BuiltInTriangleIntersectionAttributes attributes)
{
    Hit hit = LoadHit(Objects[InstanceID()], attributes.barycentrics);
    if (dot(hit.surface.normal, WorldRayDirection()) > 0.0)
    {
        hit.surface.normal = -hit.surface.normal;
    }
    payload.color = ShadeHit(hit);
}

// カメラから見える茂みを、画素ごとにレイを飛ばして描く。
[shader("raygeneration")]
void RayGenerationBush()
{
    const uint2 pixel = DispatchRaysIndex().xy;
    const Texture2D<float> depths = ResourceDescriptorHeap[View.depth];
    const float depth = depths[pixel];
    const float3 direction = PixelDirection(pixel);

    RayDesc ray;
    ray.Origin = Frame.cameraPosition;
    ray.Direction = normalize(direction);
    ray.TMin = 0.1;
    ray.TMax = depth > 0.0 ? 0.1 / depth * length(direction) : 1000.0; // すでに描いた物の、手前だけを調べる
    if (ray.TMax <= ray.TMin)
    {
        return;
    }
    Payload payload;
    payload.roughness = 0.0;
    payload.depth = 0;
    const RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Frame.rayScene];
    const dx::HitObject hit = dx::HitObject::TraceRay(scene, RAY_FLAG_NONE, BushMask, 0, 0, 0, ray, payload);
    if (hit.IsHit())
    {
        dx::HitObject::Invoke(hit, payload);
        const RWTexture2D<float4> color = ResourceDescriptorHeap[View.color];
        color[pixel] = float4(min(payload.color, 65000.0), 1.0);
    }
}

// なめらかな物に当たった。その先に映る物も、もう一度レイで調べる。
[shader("closesthit")]
void HitMirror(inout Payload payload, BuiltInTriangleIntersectionAttributes attributes)
{
    const Hit hit = LoadHit(Objects[InstanceID()], attributes.barycentrics);
    const Light light = LightSurface(hit.surface, hit.position, -WorldRayDirection());
    const float3 mirrored = reflect(WorldRayDirection(), hit.surface.normal);
    float3 reflected;
    if (payload.depth + 1 < MaxDepth)
    {
        RayDesc ray;
        ray.Origin = hit.position + hit.surface.normal * 0.01;
        ray.Direction = mirrored;
        ray.TMin = 0.0;
        ray.TMax = 1000.0;
        Payload next;
        next.roughness = hit.surface.roughness;
        next.depth = payload.depth + 1;
        const RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Frame.rayScene];
        TraceRay(scene, RAY_FLAG_NONE, VisibleMask, 0, 0, 0, ray, next);
        reflected = next.color;
    }
    else
    {
        reflected = SampleSky(mirrored, hit.surface.roughness); // ここで打ち切る
    }
    payload.color = light.color + light.reflectance * reflected;
}
