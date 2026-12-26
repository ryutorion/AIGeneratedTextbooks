// 第25章 メタデータの表の列定義（ECMA-335 II.22）
namespace Binlens.Core.Pe;

/// <summary>
/// 列の書き方: 2と4は固定幅、S/G/Bは#Strings/#GUID/#Blobへの添字、
/// t04は表0x04への添字、c2:02,01,1Bは下位2ビットで表を選ぶ添字。
/// </summary>
public static class MetadataSchema
{
    private const string TypeDefOrRef = "c2:02,01,1B", MethodDefOrRef = "c1:06,0A",
        Implementation = "c2:26,23,27", ResolutionScope = "c2:00,1A,23,01";

    public static readonly (string Name, string[] Columns)[] Tables =
    [
        /* 00 */ ("Module", ["2", "S", "G", "G", "G"]),
        /* 01 */ ("TypeRef", [ResolutionScope, "S", "S"]),
        /* 02 */ ("TypeDef", ["4", "S", "S", TypeDefOrRef, "t04", "t06"]),
        /* 03 */ ("FieldPtr", ["t04"]),
        /* 04 */ ("Field", ["2", "S", "B"]),
        /* 05 */ ("MethodPtr", ["t06"]),
        /* 06 */ ("MethodDef", ["4", "2", "2", "S", "B", "t08"]),
        /* 07 */ ("ParamPtr", ["t08"]),
        /* 08 */ ("Param", ["2", "2", "S"]),
        /* 09 */ ("InterfaceImpl", ["t02", TypeDefOrRef]),
        /* 0A */ ("MemberRef", ["c3:02,01,1A,06,1B", "S", "B"]),
        /* 0B */ ("Constant", ["2", "c2:04,08,17", "B"]),
        /* 0C */ ("CustomAttribute", ["c5:06,04,01,02,08,09,0A,00,0E,17,14,11,1A,1B,20,23,26,27,28,2A,2C,2B",
                    "c3:06,0A", "B"]),
        /* 0D */ ("FieldMarshal", ["c1:04,08", "B"]),
        /* 0E */ ("DeclSecurity", ["2", "c2:02,06,20", "B"]),
        /* 0F */ ("ClassLayout", ["2", "4", "t02"]),
        /* 10 */ ("FieldLayout", ["4", "t04"]),
        /* 11 */ ("StandAloneSig", ["B"]),
        /* 12 */ ("EventMap", ["t02", "t14"]),
        /* 13 */ ("EventPtr", ["t14"]),
        /* 14 */ ("Event", ["2", "S", TypeDefOrRef]),
        /* 15 */ ("PropertyMap", ["t02", "t17"]),
        /* 16 */ ("PropertyPtr", ["t17"]),
        /* 17 */ ("Property", ["2", "S", "B"]),
        /* 18 */ ("MethodSemantics", ["2", "t06", "c1:14,17"]),
        /* 19 */ ("MethodImpl", ["t02", MethodDefOrRef, MethodDefOrRef]),
        /* 1A */ ("ModuleRef", ["S"]),
        /* 1B */ ("TypeSpec", ["B"]),
        /* 1C */ ("ImplMap", ["2", "c1:04,06", "S", "t1A"]),
        /* 1D */ ("FieldRVA", ["4", "t04"]),
        /* 1E */ ("EncLog", ["4", "4"]),
        /* 1F */ ("EncMap", ["4"]),
        /* 20 */ ("Assembly", ["4", "2", "2", "2", "2", "4", "B", "S", "S"]),
        /* 21 */ ("AssemblyProcessor", ["4"]),
        /* 22 */ ("AssemblyOS", ["4", "4", "4"]),
        /* 23 */ ("AssemblyRef", ["2", "2", "2", "2", "4", "B", "S", "S", "B"]),
        /* 24 */ ("AssemblyRefProcessor", ["4", "t23"]),
        /* 25 */ ("AssemblyRefOS", ["4", "4", "4", "t23"]),
        /* 26 */ ("File", ["4", "S", "B"]),
        /* 27 */ ("ExportedType", ["4", "4", "S", "S", Implementation]),
        /* 28 */ ("ManifestResource", ["4", "4", "S", Implementation]),
        /* 29 */ ("NestedClass", ["t02", "t02"]),
        /* 2A */ ("GenericParam", ["2", "2", "c1:02,06", "S"]),
        /* 2B */ ("MethodSpec", [MethodDefOrRef, "B"]),
        /* 2C */ ("GenericParamConstraint", ["t2A", TypeDefOrRef]),
    ];

    /// <summary>列の幅を決める。添字は、指しうる行数が2バイトに収まらないとき4バイトになる。</summary>
    public static int ColumnWidth(string column, uint[] rows, int heapSizes)
    {
        switch (column[0])
        {
            case 'S': return (heapSizes & 1) != 0 ? 4 : 2;
            case 'G': return (heapSizes & 2) != 0 ? 4 : 2;
            case 'B': return (heapSizes & 4) != 0 ? 4 : 2;
            case 't': return rows[Convert.ToInt32(column[1..], 16)] > 0xFFFF ? 4 : 2;
            case 'c':
                int tagBits = column[1] - '0';
                uint most = column[3..].Split(',').Max(t => rows[Convert.ToInt32(t, 16)]);
                return most >= 1u << (16 - tagBits) ? 4 : 2;
            default: return column[0] - '0';
        }
    }
}
