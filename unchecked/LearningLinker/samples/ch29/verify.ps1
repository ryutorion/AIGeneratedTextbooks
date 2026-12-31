# 第29章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

# 例外の表が関数の番地の順に並んでいるか
function Test-Order([string]$Path) {
    $begins = @((dumpbin /nologo /unwindinfo $Path) -match '^  [0-9A-F]{8} [0-9A-F]{8} [0-9A-F]{8} [0-9A-F]{8}' |
            ForEach-Object { [Convert]::ToUInt32(($_.Trim() -split ' +')[1], 16) })
    $sorted = $true
    for ($i = 1; $i -lt $begins.Count; $i++) { if ($begins[$i] -le $begins[$i - 1]) { $sorted = $false } }
    '{0}: {1} functions, sorted: {2}' -f $Path, $begins.Count, $sorted
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD /EHsc throw.cpp; cl /nologo /c /MT /EHsc throw.cpp /Fomt.obj'
Step 'link'    'minilink throw.obj 2>$null; .\throw.exe' -Expect 42
Step 'static'  'minilink mt.obj 2>$null; .\mt.exe' -Expect 42
Step 'table'   '(dumpbin /nologo /headers throw.exe) -match "Exception Dir"; (dumpbin /nologo /unwindinfo throw.exe) -match "^  [0-9A-F]{8} [0-9A-F]{8}" | Select-Object -First 5'
Step 'order'   'link /nologo mt.obj /OUT:ms.exe; Test-Order throw.exe; Test-Order mt.exe; Test-Order ms.exe'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
