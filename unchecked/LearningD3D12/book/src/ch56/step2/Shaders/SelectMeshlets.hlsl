// 1つの物の、メッシュレットを調べる。物の番号とグループの数は、ExecuteIndirectが渡す。
#include "SelectMeshlet.hlsli"

[numthreads(MeshletsPerGroup, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
    SelectMeshlet(Draw.object, id);
}
