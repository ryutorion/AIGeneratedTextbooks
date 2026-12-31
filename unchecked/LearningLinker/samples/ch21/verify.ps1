# 第21章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
$umlib = "$env:WindowsSdkDir\Lib\$env:WindowsSDKLibVersion\um\x64"
Copy-Item "$umlib\kernel32.lib", "$umlib\ws2_32.lib" .

# minilink --dump と dumpbin /headers の、短縮インポートの内容を比べる
function Compare-Imports([string]$Path) {
    $expected = [Collections.Generic.List[string]]::new(); $row = @{}
    foreach ($line in dumpbin /nologo /headers $Path) {
        if ($line -match '^\s+(DLL name|Type|Name type|Hint|Ordinal|Name)\s+: (.+?)\s*$') {
            $row[$Matches[1]] = $Matches[2]
            if ($Matches[1] -eq 'Name') { $expected.Add("$($row['DLL name']): $($row['Name']) (hint $($row['Hint']), $($row['Type']))") ; $row = @{} }
            if ($Matches[1] -eq 'Ordinal') { $expected.Add("$($row['DLL name']): ordinal $($row['Ordinal']) ($($row['Type']))"); $row = @{} }
        }
    }
    $actual = @(minilink --dump $Path) -match '^ +import ' -replace '^ +import ', ''
    '{0}: {1} imports, same as dumpbin: {2}' -f $Path, $actual.Count, (($expected -join "`n") -eq ($actual -join "`n"))
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl hello.cpp'
Step 'symbols' '(minilink --dump hello.obj) -match "UNDEF|REL32 "'
Step 'member'  '(minilink --dump kernel32.lib) -match "^members|import .* (WriteFile|ExitProcess) " | Select-Object -First 3'
Step 'dumpbin' '$t = dumpbin /nologo /headers kernel32.lib; $i = [Array]::FindIndex($t, [Predicate[string]] { $args[0] -match "Symbol name  : WriteFile$" }); $t[($i - 4)..($i + 4)]'
Step 'objects' '$d = minilink --dump kernel32.lib; $d | Select-Object -First 9; "..."; $d -match "NULL|DESCRIPTOR" | Select-Object -Last 3'
Step 'ordinal' '(minilink --dump ws2_32.lib) -match "ordinal" | Select-Object -First 3'
Step 'compare' 'Compare-Imports kernel32.lib; Compare-Imports ws2_32.lib'
Step 'link'    'minilink hello.obj kernel32.lib /ENTRY:entry /VERBOSE' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
