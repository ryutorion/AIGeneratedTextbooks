# 第26章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

function Get-Members([string]$Command) { @((Invoke-Expression "$Command 2>`$null") -match '^loaded').Count }

function Show-Summary([string]$Name) {
    $dlls = (dumpbin /nologo /dependents "$Name.exe") -match '^ +\S+\.dll$' -replace '^ +', ''
    '{0}: {1} members, {2} bytes' -f $Name, (Get-Members "minilink $Name.obj /VERBOSE"), (Get-Item "$Name.exe").Length
    $dlls | ForEach-Object { "    $_" }
}

function Compare-Members([string]$Object) {
    $lists = foreach ($command in "minilink $Object /VERBOSE", "link /nologo $Object /OUT:ms.exe /VERBOSE") {
        $lines = (Invoke-Expression "$command 2>`$null") -match '^ *[Ll]oaded .*\.obj\)$'
        , @($lines -replace '^ *[Ll]oaded ', '' -replace '\(.*\\', '(' | ForEach-Object ToLower | Sort-Object)
    }
    '{0}: minilink {1}, link {2}, same: {3}' -f $Object, $lists[0].Count, $lists[1].Count, (($lists[0] -join ' ') -eq ($lists[1] -join ' '))
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'ml64 /nologo /c weak.asm; cl /nologo /c /O1 /GS- /Zl greeting.cpp; cl /nologo /c /MT hello.cpp /Fomt.obj; cl /nologo /c /MD hello.cpp /Fomd.obj; lib /nologo /OUT:greeting.lib greeting.obj'
Step 'symbols' '(minilink --dump weak.obj) -match "external|weak"'
Step 'weak'    'minilink weak.obj /ENTRY:entry; .\weak.exe' -Expect 42
Step 'strong'  'minilink weak.obj greeting.obj /ENTRY:entry /OUT:strong.exe; .\strong.exe' -Expect 7
Step 'library' 'minilink weak.obj greeting.lib /ENTRY:entry /OUT:library.exe; .\library.exe' -Expect 7
Step 'link-exe' 'link /nologo weak.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms1.exe; .\ms1.exe; "weak only: $LASTEXITCODE"; link /nologo weak.obj greeting.lib /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms2.exe; .\ms2.exe; "with library: $LASTEXITCODE"; $global:LASTEXITCODE = 0'
Step 'static'  'minilink mt.obj 2>$null; .\mt.exe'
Step 'dynamic' 'minilink md.obj 2>$null; .\md.exe'
Step 'compare' 'Show-Summary md; Show-Summary mt'

# 取り込んだメンバーを、DLLのインポートを除いて link.exe と比べる
Step 'members' 'Compare-Members mt.obj; Compare-Members md.obj'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
