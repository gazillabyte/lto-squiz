# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
[CmdletBinding()]
param(
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '..\build\vcpkg'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\dist'),
    [string]$IdentityName = 'GazillaByte.LTOSquiz',
    [string]$Publisher = 'CN=GazillaByte'
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$buildPath = (Resolve-Path -LiteralPath $BuildDirectory).Path
$outputPath = [System.IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
# A fresh staging directory avoids deleting or packaging stale files.
$stage = Join-Path $outputPath ('stage-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
& cmake --install $buildPath --config Release --prefix $stage
if ($LASTEXITCODE -ne 0) { throw 'CMake install failed. Build Release first.' }
$version = (Get-Content -LiteralPath (Join-Path $projectRoot 'vcpkg.json') -Raw | ConvertFrom-Json).'version-semver'
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Expected a three-part release version.' }
$portable = Join-Path $outputPath "lto-squiz-$version-x64.zip"
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $portable -Force
# A portable WinGet installation extracts every file. Ship only the CLI and licenses.
$cliArchive = Join-Path $outputPath "lto-squiz-cli-$version-x64.zip"
$cliFiles = @('lto-squiz-cli.exe','LICENSE','licenses') | ForEach-Object { Join-Path $stage $_ }
$rustRuntime = Join-Path $stage 'squiz_rust.dll'
if (Test-Path -LiteralPath $rustRuntime) { $cliFiles += $rustRuntime }
Compress-Archive -LiteralPath $cliFiles -DestinationPath $cliArchive -Force
& (Join-Path $PSScriptRoot 'package-winget.ps1') -Archive $cliArchive -OutputDirectory (Join-Path $outputPath 'winget-cli')
Copy-Item -LiteralPath (Join-Path $projectRoot 'packaging\AppxManifest.xml') -Destination $stage
$manifestPath = Join-Path $stage 'AppxManifest.xml'
[xml]$manifest = Get-Content -LiteralPath $manifestPath -Raw
$manifest.Package.Identity.Name = $IdentityName
$manifest.Package.Identity.Publisher = $Publisher
$manifest.Package.Identity.Version = "$version.0"
$manifest.Save($manifestPath)

# Scale the supplied app artwork for the MSIX logo sizes.
Add-Type -AssemblyName System.Drawing
$assets = Join-Path $stage 'Assets'
New-Item -ItemType Directory -Path $assets | Out-Null
$sourceArtwork = [System.Drawing.Image]::FromFile((Join-Path $projectRoot 'assets\LTO-Squiz.png'))
try {
foreach ($asset in @(@('StoreLogo.png',50), @('Square44x44Logo.png',44), @('Square150x150Logo.png',150))) {
    $size = [int]$asset[1]
    $bitmap = [System.Drawing.Bitmap]::new($size,$size)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.Clear([System.Drawing.Color]::Transparent)
        $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $scale = [Math]::Min($size / $sourceArtwork.Width, $size / $sourceArtwork.Height)
        $width = [single]($sourceArtwork.Width * $scale)
        $height = [single]($sourceArtwork.Height * $scale)
        $graphics.DrawImage($sourceArtwork, [single](($size - $width) / 2), [single](($size - $height) / 2), $width, $height)
        $bitmap.Save((Join-Path $assets $asset[0]), [System.Drawing.Imaging.ImageFormat]::Png)
    } finally { $graphics.Dispose(); $bitmap.Dispose() }
}
} finally { $sourceArtwork.Dispose() }
$sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
$makeAppx = Get-ChildItem -LiteralPath $sdkRoot -Directory |
    Where-Object { $_.Name -match '^10\.0\.\d+\.0$' } |
    Sort-Object { [version]$_.Name } -Descending |
    ForEach-Object { Join-Path $_.FullName 'x64\makeappx.exe' } |
    Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $makeAppx) { throw 'Windows SDK makeappx.exe was not found.' }
$package = Join-Path $outputPath "lto-squiz-$version-x64.msix"
& $makeAppx pack /d $stage /p $package /o
if ($LASTEXITCODE -ne 0) { throw 'MSIX packaging failed.' }
Write-Output "Unsigned package: $package"
Write-Output 'Use your Store identity/publisher for submission, or sign with a trusted certificate for local installation.'
