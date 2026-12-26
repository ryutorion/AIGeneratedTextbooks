// 第7章 サンプルの場所と、壊れたファイルを作る道具
namespace Binlens.Tests;

public static class SampleFiles
{
    public static string Root { get; } = FindRoot();

    public static byte[] Read(string path) => File.ReadAllBytes(Path.Combine(Root, path));

    /// <summary>元のバイト列を変えずに、一部分だけ書き換えた複製を作る。</summary>
    public static byte[] Patch(byte[] original, long offset, params byte[] bytes)
    {
        byte[] copy = [.. original];
        bytes.CopyTo(copy, offset);
        return copy;
    }

    private static string FindRoot()
    {
        for (DirectoryInfo? d = new(AppContext.BaseDirectory); d is not null; d = d.Parent)
            if (Directory.Exists(Path.Combine(d.FullName, "samples", "pe")))
                return Path.Combine(d.FullName, "samples");
        throw new DirectoryNotFoundException("samplesフォルダーが見つかりません（第2章の手順で作成してください）");
    }
}
