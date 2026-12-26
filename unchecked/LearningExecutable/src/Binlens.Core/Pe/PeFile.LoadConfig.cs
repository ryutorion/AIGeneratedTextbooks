// 第22章 Load Config
namespace Binlens.Core.Pe;

public sealed record PeLoadConfig(Node Node, IReadOnlyDictionary<string, ulong> Values)
{
    /// <summary>ファイルの版が古くて存在しないフィールドは0として扱う。</summary>
    public ulong this[string name] => Values.GetValueOrDefault(name);
}

public sealed partial class PeFile
{
    // 数字はバイト数、N はポインターサイズ（32ビット版で4、64ビット版で8）、V はVAを持つ N。
    private const string LoadConfigLayout =
        "4 Size,4 TimeDateStamp,2 MajorVersion,2 MinorVersion,4 GlobalFlagsClear,4 GlobalFlagsSet," +
        "4 CriticalSectionDefaultTimeout,N DeCommitFreeBlockThreshold,N DeCommitTotalFreeThreshold," +
        "V LockPrefixTable,N MaximumAllocationSize,N VirtualMemoryThreshold,{0}," +
        "2 CSDVersion,2 DependentLoadFlags,V EditList,V SecurityCookie,V SEHandlerTable,N SEHandlerCount," +
        "V GuardCFCheckFunctionPointer,V GuardCFDispatchFunctionPointer,V GuardCFFunctionTable," +
        "N GuardCFFunctionCount,4 GuardFlags,2 CodeIntegrity.Flags,2 CodeIntegrity.Catalog," +
        "4 CodeIntegrity.CatalogOffset,4 CodeIntegrity.Reserved,V GuardAddressTakenIatEntryTable," +
        "N GuardAddressTakenIatEntryCount,V GuardLongJumpTargetTable,N GuardLongJumpTargetCount," +
        "V DynamicValueRelocTable,V CHPEMetadataPointer,V GuardRFFailureRoutine," +
        "V GuardRFFailureRoutineFunctionPointer,4 DynamicValueRelocTableOffset," +
        "2 DynamicValueRelocTableSection,2 Reserved2,V GuardRFVerifyStackPointerFunctionPointer," +
        "4 HotPatchTableOffset,4 Reserved3,V EnclaveConfigurationPointer,V VolatileMetadataPointer," +
        "V GuardEHContinuationTable,N GuardEHContinuationCount,V GuardXFGCheckFunctionPointer," +
        "V GuardXFGDispatchFunctionPointer,V GuardXFGTableDispatchFunctionPointer," +
        "V CastGuardOsDeterminedFailureMode,V GuardMemcpyFunctionPointer,V UmaFunctionPointers";

    private static readonly Func<ulong, string> GuardFlagNames = Names.Flags(
        (0x100, "CF_INSTRUMENTED"), (0x400, "CF_FUNCTION_TABLE_PRESENT"), (0x800, "SECURITY_COOKIE_UNUSED"),
        (0x1000, "PROTECT_DELAYLOAD_IAT"), (0x2000, "DELAYLOAD_IAT_IN_ITS_OWN_SECTION"),
        (0x4000, "CF_EXPORT_SUPPRESSION_INFO_PRESENT"), (0x10000, "CF_LONGJUMP_TABLE_PRESENT"),
        (0x400000, "EH_CONTINUATION_TABLE_PRESENT"));

    public PeLoadConfig? LoadConfig => field ??= ReadLoadConfig();

    private PeLoadConfig? ReadLoadConfig()
    {
        if (Directory(DirectoryKind.LoadConfig) is not { } dir || Optional is null) return null;
        bool is64 = Optional.Is64;
        if (MapRva(dir.Address, "Load Config") is not (>= 0 and var at)) return null;
        // 大きさは構造体自身の先頭に書かれている。知っているフィールドより短くても長くてもよい。
        if (_view.ReadUInt(at, 4, "Load ConfigのSize") is not { } size) return null;
        if (StructReader.Open(_view, at, (long)size, "Load Config") is not { } r) return null;
        // この2つのフィールドは、32ビット版と64ビット版で順序が入れ替わる。
        string layout = LoadConfigLayout.Replace("{0}", is64
            ? "N ProcessAffinityMask,4 ProcessHeapFlags" : "4 ProcessHeapFlags,N ProcessAffinityMask");
        var values = new Dictionary<string, ulong>();
        foreach (string item in layout.Split(','))
        {
            string name = item[2..];
            int width = item[0] is 'N' or 'V' ? (is64 ? 8 : 4) : item[0] - '0';
            if (r.Remaining < width) break; // この版のファイルには、ここから先がない
            values[name] = width switch
            {
                2 => r.U16(name).Value,
                4 => r.U32(name, name == "GuardFlags" ? v => GuardFlagNames(v & 0x0FFFFFFF)
                    + $"（1件 {4 + (v >> 28)}バイト）" : item[0] == 'V' ? DescribeVa : null).Value,
                _ => r.U64(name, item[0] == 'V' ? DescribeVa : null).Value,
            };
        }
        if (r.Remaining > 0) r.Bytes("未知の後続フィールド", (int)r.Remaining);
        var config = new PeLoadConfig(r.Node, values);
        ReadGuardTable(config);
        return config;
    }

    /// <summary>制御フローガードが、間接呼び出しの行き先として認める関数の表。</summary>
    private void ReadGuardTable(PeLoadConfig config)
    {
        ulong table = config["GuardCFFunctionTable"];
        if (table == 0 || VaToRva(table) is not { } rva) return;
        int extra = (int)(config["GuardFlags"] >> 28);
        long size = ByteView.TableSize(config["GuardCFFunctionCount"], 4 + extra);
        if (OpenRva(rva, size, "CFG関数表") is not { } r) return;
        r.Node.Value = $"{config["GuardCFFunctionCount"]}関数";
        for (int i = 0; r.Remaining > 0; i++)
        {
            r.U32($"[{i}]", _ => "（RVA）");
            for (int e = 0; e < extra; e++) r.U8("Flags");
        }
        config.Node.Add(r.Node);
    }
}
