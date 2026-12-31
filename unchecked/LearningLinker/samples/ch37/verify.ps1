# 第37章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

# マップファイルから、最初の出力セクション（.text）にある名前と番地を取り出す。
# 同じ名前の静的関数が複数のファイルにあるので、オブジェクトの名前も付けて区別する。
function Get-Functions([string]$Map) {
    $result = @{}
    foreach ($line in Get-Content $Map) {
        if ($line -match '^ 0001:([0-9a-f]{8}) {7}(\S+) .*[ :(]([^ :()]+\.obj)\)?$') {
            $result["$($Matches[2]) $($Matches[3])"] = $Matches[1]
        }
    }
    $result
}

# link.exe が1つの番地にまとめ、minilinkがまとめなかったものを示す
function Show-NotFolded($Mine, $Theirs) {
    $Theirs.GetEnumerator() | Where-Object { $Mine[$_.Key] } | Group-Object Value | Sort-Object Name | ForEach-Object {
        $places = @($_.Group | ForEach-Object { $Mine[$_.Key] } | Sort-Object -Unique).Count
        if ($places -gt 1) {
            $name = ($_.Group.Key | Sort-Object)[0]
            '{0,2} places instead of 1: {1}' -f $places, $name.Substring(0, [Math]::Min(50, $name.Length))
        }
    }
}

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O2 /MT hello.cpp'
Step 'link'    '& { minilink hello.obj /MAP; .\hello.exe; link /nologo hello.obj /OUT:ms.exe /MAP }'
Step 'groups'  'Get-Content hello.map | Select-Object -First 40'
Step 'objects' '& { $lines = Get-Content hello.map; $i = [array]::IndexOf($lines, " Size       Object"); $lines[$i..($i + 12)] }'
Step 'symbols' '& { $lines = Get-Content hello.map; $i = [array]::IndexOf($lines, "  Address         Publics by Value              Rva+Base         Object"); $lines[$i..($i + 8)] }'
Step 'compare' '& { $a = Get-Functions hello.map; $b = Get-Functions ms.map; "only in minilink: {0}" -f (@($a.Keys | Where-Object { -not $b[$_] }) -join ", "); Show-NotFolded $a $b }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
