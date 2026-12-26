// 第19章 例外情報（CPUごとの振り分けとx64）
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    public Node? Unwind => field ??= Coff?.Machine switch
    {
        MachineX64 => ReadX64Unwind(),
        MachineArm64 => ReadArm64Unwind(), // 第20章
        _ => null,
    };

    private static readonly string[] X64Registers =
        ["RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI",
         "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15"];

    private Node? ReadX64Unwind()
    {
        if (Directory(DirectoryKind.Exception) is not { } dir) return null;
        if (OpenRva(dir.Address, dir.Size, "関数表（.pdata）") is not { } r) return null;
        r.Node.Value = $"{dir.Size / 12}関数";
        for (uint i = 0; r.Remaining >= 12; i++)
        {
            uint begin = r.U32($"[{i}] BeginAddress", _ => "（RVA）");
            uint end = r.U32("EndAddress", _ => "（RVA）");
            uint info = r.U32("UnwindInfoAddress", _ => "（RVA）");
            Node owner = r.Node.Children[^1];
            if ((info & 1) != 0) owner.Value += " 別の関数表の項目への参照";
            else if (ReadX64UnwindInfo(info) is { } unwind) owner.Add(unwind);
            if (end <= begin) Diagnostics.Add(owner.Offset, "関数表", $"[{i}]の範囲が逆転しています");
        }
        return r.Node;
    }

    private Node? ReadX64UnwindInfo(uint rva)
    {
        if (MapRva(rva, "UNWIND_INFO") is not (>= 0 and var at)) return null;
        if (_view.ReadUInt(at + 2, 1, "CountOfCodes") is not { } count) return null;
        ulong flags = (_view.ReadUInt(at, 1, "VersionAndFlags") ?? 0) >> 3;
        // コードは2バイト単位で、奇数個なら1つ詰め物が入る。そのあとに後続データが付く。
        long codes = ((long)count + 1) / 2 * 4;
        int tail = (flags & 4) != 0 ? 12 : (flags & 3) != 0 ? 4 : 0;
        if (StructReader.Open(_view, at, 4 + codes + tail, "UNWIND_INFO") is not { } r) return null;
        r.U8("VersionAndFlags", v => $"版 {v & 7}, "
            + ((v >> 3) switch { 0 => "ハンドラーなし", 4 => "CHAININFO", 1 => "EHANDLER", 2 => "UHANDLER",
                3 => "EHANDLER | UHANDLER", _ => "不明" }));
        r.U8("SizeOfProlog");
        r.U8("CountOfCodes");
        r.U8("FrameRegister", v => (v & 15) == 0 ? "なし" : $"{X64Registers[v & 15]}, ずれ {(v >> 4) * 16}");
        for (int i = 0; i < (int)count;)
        {
            byte prolog = r.U8("CodeOffset");
            int slots = 1;
            r.U8("UnwindCode", v =>
            {
                int info = (int)(v >> 4);
                (string text, slots) = (int)(v & 15) switch
                {
                    0 => ($"PUSH_NONVOL {X64Registers[info]}", 1),
                    1 => ("ALLOC_LARGE", info == 0 ? 2 : 3),
                    2 => ($"ALLOC_SMALL {info * 8 + 8}バイト", 1),
                    3 => ("SET_FPREG", 1),
                    4 => ($"SAVE_NONVOL {X64Registers[info]}", 2),
                    5 => ($"SAVE_NONVOL_FAR {X64Registers[info]}", 3),
                    6 => ("EPILOG（版2）", 1),
                    8 => ($"SAVE_XMM128 XMM{info}", 2),
                    9 => ($"SAVE_XMM128_FAR XMM{info}", 3),
                    10 => ("PUSH_MACHFRAME", 1),
                    _ => ("未知のコード", 1),
                };
                return $"{text}（開始から{prolog}バイト目）";
            });
            for (int s = 1; s < slots && i + s < (int)count; s++) r.U16("追加の値");
            i += slots;
        }
        if (count % 2 != 0) r.U16("詰め物");
        if ((flags & 4) != 0)
        {
            r.U32("連鎖先 BeginAddress", _ => "（RVA）");
            r.U32("連鎖先 EndAddress", _ => "（RVA）");
            r.U32("連鎖先 UnwindInfoAddress", _ => "（RVA）");
        }
        else if ((flags & 3) != 0) r.U32("ExceptionHandler", _ => "（RVA）");
        return r.Node;
    }
}
