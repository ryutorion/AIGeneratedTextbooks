# ファイルの一部を書き換えた複製を作り、実行した結果を表示する。
param([string]$Path, [string]$Label, [int]$Offset, [byte[]]$Bytes)

$image = [IO.File]::ReadAllBytes("$PWD\$Path")
[Array]::Copy($Bytes, 0, $image, $Offset, $Bytes.Length)
[IO.File]::WriteAllBytes("$PWD\patched.exe", $image)
try {
    & .\patched.exe
    '{0}: exit code 0x{1:X}' -f $Label, $LASTEXITCODE
} catch {
    '{0}: {1}' -f $Label, $_.Exception.GetBaseException().Message
}
exit 0
