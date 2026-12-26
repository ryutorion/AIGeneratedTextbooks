// 面が、光をどの向きへどれだけ返すか（BRDF）を求める。

static const float Pi = 3.14159265;

// 中に入って散らばり、どの向きにも同じだけ出てくる光。
float3 DiffuseBrdf(float3 albedo)
{
    return albedo / Pi;
}
