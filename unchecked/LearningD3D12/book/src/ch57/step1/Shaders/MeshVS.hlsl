#include "Transform.hlsli"

Varyings main(Vertex input)
{
    return TransformVertex(input, Draw.object);
}
