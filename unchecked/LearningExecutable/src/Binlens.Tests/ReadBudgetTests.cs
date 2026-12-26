// 第49章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class ReadBudgetTests
{
    /// <summary>2万個のDLLが、すべて同じ5万個の関数の表を指すPE。素直に読むと10億件になる。</summary>
    private static byte[] BuildImportBomb()
    {
        const int dlls = 20_000, functions = 50_000;
        byte[] original = SampleFiles.Read("pe/x64/app.exe");
        var file = new PeFile(original);
        PeSection last = file.Sections!.Items[^1];
        uint start = last.RawPointer + last.RawSize;
        uint rva = last.VirtualAddress + last.RawSize;
        var payload = new byte[(dlls + 1) * 20 + (functions + 1) * 8 + 16];
        uint thunks = rva + (dlls + 1) * 20, name = thunks + (functions + 1) * 8;
        void Put(int at, uint value) => BitConverter.TryWriteBytes(payload.AsSpan(at), value);
        for (int i = 0; i < dlls; i++)
        {
            Put(i * 20, thunks);
            Put(i * 20 + 12, name);
            Put(i * 20 + 16, thunks);
        }
        for (int i = 0; i < functions; i++)
            BitConverter.TryWriteBytes(payload.AsSpan((int)(thunks - rva) + i * 8), 0x8000000000000001UL); // 序数1
        "x.dll"u8.CopyTo(payload.AsSpan((int)(name - rva)));

        byte[] data = [.. original[..(int)start], .. payload];
        long header = file.Sections.Node.Offset + (file.Sections.Items.Count - 1) * 40;
        byte[] size = BitConverter.GetBytes(last.RawSize + (uint)payload.Length);
        data = SampleFiles.Patch(data, header + 8, size);
        data = SampleFiles.Patch(data, header + 16, size);
        return SampleFiles.Patch(data, file.Directories!.Items[1].EntryOffset, BitConverter.GetBytes(rva));
    }

    [Fact]
    public void 同じ表を何度も読ませる細工でも打ち切って終わる()
    {
        var file = new PeFile(BuildImportBomb());
        Assert.NotNull(file.Imports);
        Assert.Contains(file.Diagnostics.Items, d => d.Why.Contains("打ち切り"));
        Assert.InRange(file.Imports!.Dlls.Sum(d => d.Functions.Count), 1, 5_000_000);
    }
}
