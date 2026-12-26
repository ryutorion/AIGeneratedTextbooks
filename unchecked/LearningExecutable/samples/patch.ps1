<#
  ファイルの一部だけを書き換えた複製を、patched.binとして作る。元のファイルは変えない。
  例: .\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x3C "F0 FF FF FF"
#>
param(
    [Parameter(Mandatory)][string]$File,
    [Parameter(Mandatory)][long]$Offset,
    [Parameter(Mandatory)][string]$Hex,
    [string]$Out = 'patched.bin'
)
$ErrorActionPreference = 'Stop'
$data = [IO.File]::ReadAllBytes((Resolve-Path $File))
$patch = [Convert]::FromHexString($Hex -replace '\s')
if ($Offset -lt 0 -or $Offset + $patch.Length -gt $data.Length) { throw '書き換える範囲がファイルの外です' }
[Array]::Copy($patch, 0, $data, $Offset, $patch.Length)
[IO.File]::WriteAllBytes((Join-Path (Get-Location) $Out), $data)
