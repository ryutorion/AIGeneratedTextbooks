# 第36章の動作確認。tools/verify.ps1 から呼ばれる。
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
Step 'compile' 'cl /nologo /c /O2 /MD /EHsc same.cpp; cl /nologo /c /O2 /MT /EHsc same.cpp /Fomt.obj'
Step 'link'    '& { minilink same.obj; .\same.exe }'
Step 'verbose' '(minilink same.obj /VERBOSE 2>&1) -match "folded.*(find|second)|into.*(find|first)"'
Step 'noicf'   '& { minilink same.obj /OPT:NOICF /OUT:noicf.exe; .\noicf.exe }'
Step 'size'    '& { minilink mt.obj; .\mt.exe | Select-Object -First 1; minilink mt.obj /OPT:NOICF /OUT:mt_noicf.exe; link /nologo mt.obj /OUT:mt_ms.exe; Show-Size mt_noicf.exe, mt.exe, mt_ms.exe }'
Step 'ch35'    '& { Copy-Item "$root\samples\ch35\unused.cpp" .; cl /nologo /c /O2 /MT unused.cpp; minilink unused.obj user32.lib; link /nologo unused.obj user32.lib /OUT:unused_ms.exe; Show-Size unused.exe, unused_ms.exe }'
Step 'features' '& { foreach ($c in "27 order", "28 tls", "29 throw", "30 println") { $n, $s = $c -split " "; Copy-Item "$root\samples\ch$n\$s.cpp" .; cl /nologo /c /MT /EHsc /O2 /std:c++latest "$s.cpp" | Out-Null; minilink "$s.obj"; "--- $s"; & ".\$s.exe" }; $global:LASTEXITCODE = 0 }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
