# 第27章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

# セクションの名前、メモリー上の大きさ、保護属性を1行ずつ表示する
function Show-Sections([string]$Path) {
    $name = ''; $size = ''; $access = @()
    foreach ($line in (dumpbin /nologo /headers $Path) + 'SECTION HEADER') {
        if ($line -match '^SECTION HEADER') {
            if ($name) { '{0,-10} {1,6} {2}' -f $name, $size, ($access -join ' ') }
            $access = @(); $name = ''
        }
        elseif ($line -match '^ +(\S+) name') { $name = $Matches[1] }
        elseif ($line -match '^ +(\S+) virtual size') { $size = $Matches[1] }
        elseif ($name -and $line -match '^ +(Execute|Read|Write)( |$)') { $access += $line.Trim() }
    }
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD order.cpp; cl /nologo /c /MT order.cpp /Fomt.obj'
Step 'link'    'minilink order.obj; .\order.exe'
Step 'sections' 'Show-Sections order.exe'
Step 'sections-ms' 'link /nologo order.obj /OUT:ms.exe; Show-Sections ms.exe'
Step 'crt'     '(minilink --dump order.obj) -match "CRT|dynamic init"'
Step 'static'  'minilink mt.obj /OUT:mt.exe 2>$null; .\mt.exe; Show-Sections mt.exe'
Step 'size'    'Get-ChildItem order.exe, ms.exe, mt.exe | ForEach-Object { "$($_.Name) $($_.Length)" }'
Step 'readonly' 'minilink order.obj /MERGE:.pdata=.rdata /OUT:merged.exe 2>$null; .\merged.exe; Show-Sections merged.exe'
Step 'writable-code' 'minilink order.obj /SECTION:.text,ERW' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
