# Writes what the DLL needs of subtitles\*.tsv to build\subtitles, for src\Subtitles.rc. build.bat runs it.
#
# Of English.tsv only the approved and wordless lines go in, without the reviewer's notes and line numbers. The
# columns stay, so Transcripts.h reads this file and the repository's the same way.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$out = Join-Path $root 'build\subtitles'
New-Item -ItemType Directory -Force $out | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding $false

$packed = New-Object System.Text.StringBuilder
$count = 0
foreach ($row in [IO.File]::ReadAllLines("$root\subtitles\English.tsv", $utf8)) {
    $c = $row.Split("`t")
    if ($c.Length -lt 5 -or ($c[2] -ne 'approved' -and $c[2] -ne 'wordless')) { continue }
    [void]$packed.Append($c[0]).Append("`t`t").Append($c[2]).Append("`t").Append($c[3]).Append("`t").Append($c[4]).Append("`n")
    $count++
}
if (!$count) { throw 'no approved lines in subtitles\English.tsv' }
[IO.File]::WriteAllText("$out\English.tsv", $packed.ToString(), $utf8)
foreach ($name in 'splits.tsv', 'videos.tsv') { Copy-Item "$root\subtitles\$name" "$out\$name" }
Write-Output "Subtitles: $count lines"
