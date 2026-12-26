// 面が、光をどの向きへどれだけ返すか（BRDF）を求める。

static const float Pi = 3.14159265;

// 中に入って散らばり、どの向きにも同じだけ出てくる光。
float3 DiffuseBrdf(float3 albedo)
{
    return albedo / Pi;
}

// 小さな鏡のうち、halfwayを向いているものの割合（GGX）。alphaが小さいほど、一方向に集まる。
float Distribution(float normalHalfway, float alpha)
{
    const float a2 = alpha * alpha;
    const float d = normalHalfway * normalHalfway * (a2 - 1.0) + 1.0;
    return a2 / (Pi * d * d);
}

// 小さな鏡どうしが、光や視線をさえぎらない割合（Smith）。面の傾きの補正 1/(4・法線と光・法線と目) も含む。
float Visibility(float normalLight, float normalEye, float alpha)
{
    const float a2 = alpha * alpha;
    const float light = normalEye * sqrt(normalLight * normalLight * (1.0 - a2) + a2);
    const float eye = normalLight * sqrt(normalEye * normalEye * (1.0 - a2) + a2);
    return 0.5 / (light + eye);
}

// 鏡に当たった光のうち、反射する割合（Schlickの近似）。f0は、正面から当たったときの値。
float3 Fresnel(float eyeHalfway, float3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - eyeHalfway, 5.0);
}
