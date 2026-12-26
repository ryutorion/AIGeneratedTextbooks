#include "ShadowMap.h"

Float4x4 LightViewProjection(const Float3& toLight, const Float3& center, float radius)
{
    const Float3 forward = toLight * -1.0f;
    const Float3 position = center - forward * radius; // 球の手前の端に置く
    return Translation(position * -1.0f) * LookTo(forward) * Orthographic(radius * 2.0f, radius * 2.0f, radius * 2.0f);
}
