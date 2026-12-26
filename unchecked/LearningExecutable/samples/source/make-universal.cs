// 使い方: dotnet run make-universal.cs -- <出力> <arm64のMach-O>
// 中身が1つだけのUniversal Binaryを作る。外側のヘッダーは常にビッグエンディアン。
using System.Buffers.Binary;

byte[] content = File.ReadAllBytes(args[1]);
const int offset = 0x4000; // Arm64のページサイズに揃える
var output = new byte[offset + content.Length];
uint[] header =
[
    0xCAFEBABE, 1,                              // magic, nfat_arch
    0x0100000C, 0, offset, (uint)content.Length, 14, // cputype, cpusubtype, offset, size, align（2の14乗）
];
for (int i = 0; i < header.Length; i++)
    BinaryPrimitives.WriteUInt32BigEndian(output.AsSpan(i * 4), header[i]);
content.CopyTo(output, offset);
File.WriteAllBytes(args[0], output);
