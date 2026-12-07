# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
[CmdletBinding()]
param([string]$Directory = (Join-Path $env:LOCALAPPDATA 'GazillaByte\LTO Squiz'))
$ErrorActionPreference = 'Stop'
if (Get-Process -Name lto-squiz -ErrorAction SilentlyContinue) {
    throw 'Exit LTO Squiz before migrating saved reports.'
}
function Convert-ReportKeys($Node) {
    if ($Node -is [System.Collections.IDictionary]) {
        $converted = [ordered]@{}
        foreach ($key in $Node.Keys) {
            $lowerKey = ([string]$key).ToLowerInvariant()
            if ($converted.Contains($lowerKey)) { throw 'Conflicting report keys after lowercasing.' }
            $converted[$lowerKey] = Convert-ReportKeys $Node[$key]
        }
        return ,$converted
    }
    if ($Node -is [System.Collections.IEnumerable] -and $Node -isnot [string]) {
        $converted = @(foreach ($item in $Node) { ,(Convert-ReportKeys $item) })
        return ,$converted
    }
    return $Node
}
$statKeys = @('suspendedwritesatappend','threadcount','datasetswritten','datasetsread',
    'writeretries','readretries','unrecoveredwriteerrors','unrecoveredreaderrors',
    'suspendedwrites','fatalsuspendedwrites')
Get-ChildItem -LiteralPath $Directory -Filter '*.json' -File | Where-Object {
    $_.BaseName -cmatch '^[0-9A-F]{8}$'
} | ForEach-Object {
    $report = Convert-ReportKeys (Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json -AsHashtable)
    if (-not $report.Contains('eventid') -or (-not $report.Contains('cm') -and -not $report.Contains('tape'))) { return }
    if (-not $report.Contains('tape')) { $report['tape'] = [ordered]@{} }
    if ($report.Contains('cm')) { $report.tape['cm'] = $report.cm; $report.Remove('cm') }
    if ($report.Contains('manufacturer')) { $report.tape['manufacturer'] = $report.manufacturer; $report.Remove('manufacturer') }
    $cm = $report.tape.cm
    if (-not $cm) { return }
    if ($report.reader -is [System.Collections.IDictionary] -and $report.reader.Contains('name')) { $report['reader'] = $report.reader.name }
    foreach ($key in @('ltogeneration','manufacturedat','usagecount')) {
        if ($cm.Contains($key)) { $report.tape[$key] = $cm[$key]; $cm.Remove($key) }
    }
    $report['creator'] = 'LTO Squiz'
    $cm.Remove('rawmemoryhex')
    $cm.Remove('cartridgetypecode')
    if ($cm.Contains('cartridgeserialnumber')) { $report.tape['serial'] = $cm.cartridgeserialnumber; $cm.Remove('cartridgeserialnumber') }
    if ($cm.type -is [string] -and $cm.type -match '^[0-9A-Fa-f]{1,4}$') {
        $type = [Convert]::ToInt32($cm.type,16)
        if ($type -ge 1 -and $type -le 3) { $cm['type'] = $type }
    }
    if ($report.tape.Contains('manufacturer') -and $report.tape.manufacturer -is [System.Collections.IDictionary]) {
        if ($report.tape.manufacturer.Contains('name') -and $report.tape.manufacturer.name) {
            $report.tape['manufacturer'] = $report.tape.manufacturer.name
        } else { $report.tape.Remove('manufacturer') }
    }
    if ($report.Contains('usagehistory')) { $report['usage'] = $report.usagehistory; $report.Remove('usagehistory') }
    foreach ($entry in $report.usage) {
        $entry.Remove('slot')
        $stats = if ($entry.Contains('stats')) { $entry.stats } else { [ordered]@{} }
        foreach ($key in $statKeys) {
            if ($entry.Contains($key)) { $stats[$key] = $entry[$key]; $entry.Remove($key) }
        }
        if ($stats.Count) { $entry['stats'] = $stats }
        $drive = if ($entry.Contains('drive')) { $entry.drive } else { [ordered]@{} }
        if ($entry.Contains('driveid')) { $drive['id'] = $entry.driveid; $entry.Remove('driveid') }
        if ($entry.Contains('drivemanufacturer')) { $drive['manufacturer'] = $entry.drivemanufacturer; $entry.Remove('drivemanufacturer') }
        if ($drive.Count) { $entry['drive'] = $drive }
    }
    $temporary = $_.FullName + '.' + [guid]::NewGuid().ToString('N') + '.tmp'
    try {
        [System.IO.File]::WriteAllText($temporary,($report | ConvertTo-Json -Depth 100) + [Environment]::NewLine,[System.Text.UTF8Encoding]::new($false))
        [System.IO.File]::Move($temporary,$_.FullName,$true)
        Write-Output "Updated $($_.Name)"
    } finally {
        if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary }
    }
}
