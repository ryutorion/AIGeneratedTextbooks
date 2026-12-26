// 第25章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeMetadataTests
{
    [Theory]
    [InlineData(typeof(PeFile))]
    [InlineData(typeof(object))] // System.Private.CoreLib：行数が多く、4バイトの添字が現れる
    public void 型の名前がリフレクションと一致する(Type type)
    {
        PeMetadata metadata = new PeFile(File.ReadAllBytes(type.Assembly.Location)).Metadata!;
        Assert.Equal(type.Assembly.GetName().Name, metadata.AssemblyName);
        Assert.Contains(type.FullName!, metadata.TypeNames);
        // <Module>は表にはあるが、GetTypes()には現れない。
        Assert.Equal(type.Assembly.GetTypes().Length, metadata.TypeNames.Count - 1);
    }
}
