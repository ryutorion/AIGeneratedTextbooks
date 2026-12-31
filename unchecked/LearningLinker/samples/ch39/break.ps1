# call.obj の再配置を、種類が ABS（0）で、シンボル番号が範囲外のものに書き換える。
param([string]$Source, [string]$Target)
$bytes = [IO.File]::ReadAllBytes("$PWD\$Source")
$sections = [BitConverter]::ToUInt16($bytes, 2)
foreach ($i in 0..($sections - 1)) {
    $header = 20 + $i * 40
    $relocations = [BitConverter]::ToUInt32($bytes, $header + 24)
    if ([BitConverter]::ToUInt16($bytes, $header + 32) -eq 0) { continue }
    [BitConverter]::GetBytes([uint32]0xFFFFFF).CopyTo($bytes, $relocations + 4)
    [BitConverter]::GetBytes([uint16]0).CopyTo($bytes, $relocations + 8)
    break
}
[IO.File]::WriteAllBytes("$PWD\$Target", $bytes)
