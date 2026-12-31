# 第31章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

# 別の名前で複製して実行すると、ASLRが別の番地を選ぶことが多い
function Test-Bases([string]$Path) {
    $outputs = foreach ($i in 1..8) { Copy-Item $Path "copy$i.exe"; (& ".\copy$i.exe") -join ' ' }
    $bases = @($outputs -replace '^base: (\S+) .*', '$1' | Sort-Object -Unique)
    $rest = @($outputs -replace '^base: \S+ ', '' | Sort-Object -Unique)
    '{0}: moved: {1}, several bases: {2}, output: {3}' -f $Path, ($bases -notcontains '0000000140000000'), ($bases.Count -gt 1), ($rest -join ' / ')
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD base.cpp; cl /nologo /c /MT base.cpp /Fomt.obj'
Step 'link'    'minilink base.obj'
Step 'bases'   'minilink mt.obj; Test-Bases base.exe; Test-Bases mt.exe'
Step 'fixed'   'minilink base.obj /FIXED /OUT:fixed.exe; .\fixed.exe'
Step 'other'   'minilink base.obj /FIXED /BASE:0x200000000 /OUT:other.exe; .\other.exe'
Step 'headers' '(dumpbin /nologo /headers base.exe) -match "Base Relocation Dir|Dynamic base|High Entropy|stripped|^  .reloc name"'
Step 'reloc'   '(dumpbin /nologo /relocations base.exe) | Select-Object -Skip 3 -First 14'
Step 'count'   'link /nologo base.obj /OUT:ms.exe; foreach ($e in "base.exe", "ms.exe") { "{0}: {1}" -f $e, @((dumpbin /nologo /relocations $e) -match " DIR64 ").Count }; $null'
Step 'nocrt'   '"extern `"C`" int entry() { return 42; }" | Set-Content nocrt.cpp; cl /nologo /c /O1 /GS- /Zl nocrt.cpp; minilink nocrt.obj /ENTRY:entry; .\nocrt.exe' -Expect 42

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
