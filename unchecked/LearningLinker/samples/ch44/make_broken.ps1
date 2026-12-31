# ファジングで見つかった壊れ方を、正しいオブジェクトから作り直す。
param([string]$InputFile, [string]$OutputFile)
$bytes = [IO.File]::ReadAllBytes((Resolve-Path $InputFile))
[Array]::Clear($bytes, 8, 4)  # PointerToSymbolTable を0にする。個数は残す
[IO.File]::WriteAllBytes((Join-Path $PWD $OutputFile), $bytes)
