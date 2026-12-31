# 第35章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

# 出力に入った関数の数を、例外の表の件数で比べる
function Get-FunctionCount([string]$Path) {
    $line = @((dumpbin /nologo /unwindinfo $Path) -match '^Function Table \(')[0]
    [int]($line -replace '\D')
}
function Show-Size([string[]]$Paths) {
    foreach ($p in $Paths) { '{0,-14} {1,7} bytes, {2,5} functions' -f $p, (Get-Item $p).Length, (Get-FunctionCount $p) }
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O2 /MD unused.cpp; cl /nologo /c /O2 /MT unused.cpp /Fomt.obj'
Step 'link'    '& { minilink unused.obj user32.lib; .\unused.exe; (dumpbin /nologo /imports unused.exe) -match "\.dll|MessageBox" }'
Step 'verbose' '(minilink unused.obj user32.lib /VERBOSE 2>&1) -match "discarded.*unused.obj"'
Step 'size'    '& { minilink mt.obj user32.lib; .\mt.exe; minilink unused.obj user32.lib /OPT:NOREF /OUT:noref.exe; minilink mt.obj user32.lib /OPT:NOREF /OUT:mt_noref.exe; link /nologo unused.obj user32.lib /OUT:ms.exe; link /nologo mt.obj user32.lib /OUT:mt_ms.exe; Show-Size noref.exe, unused.exe, ms.exe, mt_noref.exe, mt.exe, mt_ms.exe }'
Step 'no-gy'   '& { cl /nologo /c /Od /Gy- /MD unused.cpp /Foone.obj; minilink one.obj user32.lib; (dumpbin /nologo /imports one.exe) -match "MessageBox" }'
Step 'features' '& { foreach ($c in "27 order", "28 tls", "29 throw") { $n, $s = $c -split " "; Copy-Item "$root\samples\ch$n\$s.cpp" .; cl /nologo /c /MT /EHsc /O2 "$s.cpp" | Out-Null; minilink "$s.obj"; "--- $s"; & ".\$s.exe" }; $global:LASTEXITCODE = 0 }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
