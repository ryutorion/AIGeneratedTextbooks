// 写るメッシュレットだけを選ぶ、増幅シェーダー。IS_SHADOWがあれば、光の側から見る。
#include "Meshlet.hlsli"

groupshared Selection Selected; // メッシュシェーダーへ渡す値
groupshared uint VisibleBits;   // 写る物のビットを、32個のスレッドで集める

// ワールド空間の向きを、モデルの座標に戻す。長さは変わる。
float3 ToModelDirection(float3 direction, float3x3 world)
{
    // 余因子行列の転置を行列式で割ると、逆行列になる。向きだけが要るので、割らない。行列式は正とする。
    const float3x3 cofactor = {cross(world[1], world[2]), cross(world[2], world[0]), cross(world[0], world[1])};
    return mul(cofactor, direction);
}

// すべての三角形が、裏を向いているか。
bool FacesAway(Meshlet meshlet, float4x4 world)
{
#ifdef IS_SHADOW
    // 光は平行なので、どこから見ても同じ向き。
    const float3 direction = normalize(ToModelDirection(-Frame.toLight, (float3x3)world));
    return dot(direction, meshlet.axis) >= meshlet.cutoff;
#else
    const float determinant = dot(world[0].xyz, cross(world[1].xyz, world[2].xyz));
    const float3 eye = ToModelDirection(Frame.cameraPosition - world[3].xyz, (float3x3)world) / determinant;
    const float3 toCenter = meshlet.center - eye;
    return dot(toCenter, meshlet.axis) >= meshlet.cutoff * length(toCenter) + meshlet.radius;
#endif
}

[numthreads(MeshletsPerGroup, 1, 1)]
void main(uint group : SV_GroupID, uint id : SV_GroupThreadID)
{
    const ObjectConstants object = Objects[Draw.object];
    const MeshInfo mesh = Meshes[object.mesh];
    const uint index = group * MeshletsPerGroup + id;
    if (id == 0)
    {
        Selected.firstMeshlet = mesh.firstMeshlet + group * MeshletsPerGroup;
        VisibleBits = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    if (index < mesh.meshletCount)
    {
        const Meshlet meshlet = Meshlets[mesh.firstMeshlet + index];
#ifdef IS_SHADOW
        const float4x4 viewProjection = Frame.lightViewProjection;
#else
        const float4x4 viewProjection = Frame.viewProjection;
#endif
        if (IsInView(WorldSphere(meshlet.center, meshlet.radius, object.world), viewProjection) &&
            !FacesAway(meshlet, object.world))
        {
            InterlockedOr(VisibleBits, 1u << id);
        }
    }
    GroupMemoryBarrierWithGroupSync();

    // 集め終わってから、渡す値に写す。渡す値へ直接InterlockedOrすると、0のままになる環境があった。
    if (id == 0)
    {
        Selected.mask = VisibleBits;
    }
    GroupMemoryBarrierWithGroupSync();
    DispatchMesh(countbits(Selected.mask), 1, 1, Selected);
}
