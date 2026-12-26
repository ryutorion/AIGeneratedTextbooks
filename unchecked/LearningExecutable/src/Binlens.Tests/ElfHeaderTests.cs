// 第27章
using System.Reflection;
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfHeaderTests
{
    [Theory]
    [InlineData("elf/main", true, ElfFile.MachineX64)]
    [InlineData("elf/libadd-32.so", false, ElfFile.MachineX86)]
    [InlineData("elf/libadd-be.so", true, ElfFile.MachineArm64)] // ビッグエンディアン
    public void クラスとエンディアンの違いを吸収する(string path, bool is64, ushort machine)
    {
        ElfHeader h = new ElfFile(SampleFiles.Read(path)).Header!;
        Assert.Equal((is64, machine), (h.Is64, h.Machine));
    }

    /// <summary>形式ごとの層が互いに参照していないことを、型の使われ方から確かめる。</summary>
    [Fact]
    public void 形式の層は互いに依存しない()
    {
        const BindingFlags all = BindingFlags.Public | BindingFlags.NonPublic
            | BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly;
        string[] layers = ["Binlens.Core.Pe", "Binlens.Core.Elf", "Binlens.Core.MachO"];
        foreach (Type type in typeof(ByteView).Assembly.GetTypes().Where(t => layers.Contains(t.Namespace)))
        {
            var used = type.GetMethods(all).Cast<MethodBase>().Concat(type.GetConstructors(all))
                .SelectMany(m => m.GetParameters().Select(p => p.ParameterType)
                    .Concat(m.GetMethodBody()?.LocalVariables.Select(v => v.LocalType) ?? []))
                .Concat(type.GetMethods(all).Select(m => m.ReturnType))
                .Concat(type.GetFields(all).Select(f => f.FieldType))
                .SelectMany(t => t.IsGenericType ? t.GetGenericArguments().Append(t) : [t]);
            Assert.DoesNotContain(used, u => layers.Contains(u.Namespace) && u.Namespace != type.Namespace);
        }
    }
}
