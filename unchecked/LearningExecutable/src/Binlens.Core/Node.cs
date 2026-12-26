// 第6章 値と位置
namespace Binlens.Core;

/// <summary>読み取った値と、その値があったファイル上の位置。</summary>
public readonly record struct Field<T>(T Value, long Offset, int Size)
{
    public static implicit operator T(Field<T> field) => field.Value;
}

/// <summary>画面に出す1項目。子を持てるので、構造体や表をそのまま木で表せる。</summary>
public sealed class Node(string name, long offset, long length, string value = "")
{
    private readonly List<Node> _children = [];

    public string Name { get; } = name;
    public long Offset { get; } = offset;
    public long Length { get; } = length;
    public string Value { get; set; } = value;
    public IReadOnlyList<Node> Children => _children;

    public Node Add(Node child)
    {
        _children.Add(child);
        return child;
    }

    /// <summary>ファイル上の位置を持たない、まとめ役や計算結果の項目を加える。</summary>
    public Node Add(string name, string value = "") => Add(new Node(name, 0, 0, value));

    public IEnumerable<Node> Descendants() =>
        _children.SelectMany(c => c.Descendants().Prepend(c));
}
