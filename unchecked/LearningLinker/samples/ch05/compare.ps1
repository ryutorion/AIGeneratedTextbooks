# minilink --dump と dumpbin /symbols を比べる。番号、値、セクション、名前がすべて同じなら0を返す。
param([Parameter(Mandatory)][string]$Path)

$expected = dumpbin /nologo /symbols $Path | ForEach-Object {
    if ($_ -match '^([0-9A-F]{3,}) ([0-9A-F]{8}) (?:SECT)?(\w+) .*\| (\S+)') {
        '{0:X} {1} {2} {3}' -f [Convert]::ToInt32($Matches[1], 16), $Matches[2], $Matches[3], $Matches[4]
    }
}
$actual = minilink --dump $Path | ForEach-Object {
    if ($_ -match '^ *([0-9A-F]+)  ([0-9A-F]{8}) +(\w+) +[0-9A-F]+  \S+ +(\S+)$') {
        '{0} {1} {2} {3}' -f $Matches[1], $Matches[2], $Matches[3], $Matches[4]
    }
}
$difference = @(Compare-Object @($expected) @($actual) -SyncWindow 0)
"$(Split-Path $Path -Leaf): dumpbin $(@($expected).Count) symbols, minilink $(@($actual).Count) symbols, $($difference.Count) differences"
if (-not $expected) { exit 1 }
exit ($difference.Count -ne 0)
