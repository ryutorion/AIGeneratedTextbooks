// 写るメッシュレットの一覧。物の区別なく、1本に並べる。
struct ListedMeshlet
{
    uint object;  // Objectsの何番目か
    uint meshlet; // Meshletsの何番目か
};
static const uint MaxListed = 262144; // Culling.cppと同じ
static const uint ListRow = 256; // メッシュシェーダーのグループを、横に並べる数。Culling.cppと同じ

// ListStateの中身の場所。ArgumentsからのRow、Rows、1が、そのままDispatchMeshの引数になる。
static const uint ListCount = 0;
static const uint ListRows = 2;
