// 第35章 PLTとGOT
namespace Binlens.Core.Elf;

public sealed partial class ElfFile
{
    public Node? Plt => field ??= ReadPlt();

    private Node? ReadPlt()
    {
        if (Dynamic is not { } d || Relocations is null) return null;
        bool is64 = Header!.Is64;
        int word = is64 ? 8 : 4;
        var root = new Node("PLTとGOT", 0, 0);
        bool now = d[DtBindNow] is not null || ((d[DtFlags] ?? 0) & 8) != 0 || ((d[DtFlags1] ?? 0) & 1) != 0;
        root.Add("束縛の時期", now ? "起動時にすべて（BIND_NOW）" : "最初の呼び出し時（遅延束縛）");
        ElfSegment? relro = Segments!.Items.FirstOrDefault(s => s.Type == PtGnuRelro);
        root.Add("RELRO", relro is null ? "なし"
            : $"0x{relro.Address:X}+0x{relro.MemorySize:X}を、再配置後に読み取り専用にする");

        Dictionary<ulong, ulong> stubs = FindStubs();
        foreach (ElfRelocation item in Relocations.Items)
        {
            bool viaPlt = item.Table == "DT_JMPREL";
            if (!viaPlt && !stubs.ContainsKey(item.Address)) continue;
            Node slot = AddressToOffset(item.Address) is { } at
                && _view.ReadUInt(at, word, "GOTの枠") is { } initial
                ? new Node($"GOT 0x{item.Address:X}", at, word,
                    $"{item.Name}, ファイル上の初期値 0x{initial:X}{DescribeAddress(initial)}")
                : new Node($"GOT 0x{item.Address:X}", 0, 0, item.Name);
            if (stubs.TryGetValue(item.Address, out ulong stub))
                slot.Add("呼び出しの入口", $"0x{stub:X}{DescribeAddress(stub)}");
            if (relro is not null && item.Address >= relro.Address && item.Address - relro.Address < relro.MemorySize)
                slot.Add("保護", "RELROの範囲内");
            root.Add(slot);
        }
        return root;
    }

    private string DescribeAddress(ulong address) =>
        Sections?.Items.FirstOrDefault(s => (s.Flags & 2) != 0 && address >= s.Address && address - s.Address < s.Size)
            is { } section ? $"（{section.Name}）" : "";

    /// <summary>
    /// x64のPLTは「jmp [rip+変位]」（FF 25 変位）でGOTの枠を読む。
    /// これを探して「枠のアドレス → スタブのアドレス」の対応を作る。
    /// </summary>
    private Dictionary<ulong, ulong> FindStubs()
    {
        var stubs = new Dictionary<ulong, ulong>();
        if (Header!.Machine != MachineX64) return stubs;
        foreach (ElfSection s in Sections?.Items ?? [])
        {
            if (!s.Name.StartsWith(".plt", StringComparison.Ordinal)
                || !_view.TryGet(ByteView.ToOffset(s.Offset), ByteView.ToOffset(s.Size), s.Name, out var code)) continue;
            int entry = s.EntrySize is 8 or 16 ? (int)s.EntrySize : 16;
            for (int start = 0; start + entry <= code.Length; start += entry)
            {
                int jump = code.Slice(start, entry).IndexOf((ReadOnlySpan<byte>)[0xFF, 0x25]);
                if (jump < 0 || jump + 6 > entry) continue;
                int displacement = (int)Integers.Read(code.Slice(start + jump + 2, 4), Endian.Little);
                ulong next = s.Address + (ulong)(start + jump + 6);
                stubs.TryAdd(next + (ulong)displacement, s.Address + (ulong)start);
            }
        }
        return stubs;
    }
}
