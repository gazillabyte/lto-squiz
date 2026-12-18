# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Archive,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\dist\winget-cli'),
    [string]$ReleaseBaseUrl
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$version = (Get-Content -LiteralPath (Join-Path $projectRoot 'vcpkg.json') -Raw | ConvertFrom-Json).'version-semver'
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Expected a three-part release version.' }
$archivePath = (Resolve-Path -LiteralPath $Archive).Path
$archiveName = [IO.Path]::GetFileName($archivePath)
if ($archiveName -ne "lto-squiz-cli-$version-x64.zip") { throw 'Archive filename does not match the source version.' }
if (!$ReleaseBaseUrl) { $ReleaseBaseUrl = "https://github.com/gazillabyte/lto-squiz/releases/download/v$version" }
$releaseUri = [Uri]$ReleaseBaseUrl
if (!$releaseUri.IsAbsoluteUri -or $releaseUri.Scheme -ne 'https' -or $ReleaseBaseUrl -match "[\r\n'\s]") {
    throw 'ReleaseBaseUrl must be an absolute HTTPS URL without whitespace or quotes.'
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($archivePath)
try {
    $entries = @($zip.Entries | ForEach-Object { $_.FullName.Replace('\','/') })
    if ($entries -cnotcontains 'lto-squiz-cli.exe' -or $entries -cnotcontains 'LICENSE' -or
        ($entries | Where-Object { $_ -cnotmatch '^(lto-squiz-cli\.exe|LICENSE|licenses/[\w.-]+\.txt)$' })) {
        throw 'WinGet ZIP must contain only lto-squiz-cli.exe and license files.'
    }
} finally { $zip.Dispose() }
$hash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash
$packageId = 'GazillaByte.LTOSquiz.CLI'
$outputPath = [IO.Path]::GetFullPath($OutputDirectory)
$versionPath = Join-Path $outputPath "manifests\g\GazillaByte\LTOSquiz\CLI\$version"
New-Item -ItemType Directory -Path $versionPath -Force | Out-Null
$installer = @"
# yaml-language-server: `$schema=https://aka.ms/winget-manifest.installer.1.28.0.schema.json
PackageIdentifier: $packageId
PackageVersion: $version
InstallerType: zip
NestedInstallerType: portable
NestedInstallerFiles:
  - RelativeFilePath: lto-squiz-cli.exe
    PortableCommandAlias: lto-squiz-cli
UpgradeBehavior: uninstallPrevious
Commands:
  - lto-squiz-cli
Installers:
  - Architecture: x64
    InstallerUrl: '$($ReleaseBaseUrl.TrimEnd('/'))/$archiveName'
    InstallerSha256: $hash
ManifestType: installer
ManifestVersion: 1.28.0
"@
$locale = @"
# yaml-language-server: `$schema=https://aka.ms/winget-manifest.defaultLocale.1.28.0.schema.json
PackageIdentifier: $packageId
PackageVersion: $version
PackageLocale: en-US
Publisher: GazillaByte
PublisherUrl: https://gazillabyte.com
PublisherSupportUrl: https://github.com/gazillabyte/lto-squiz/issues
PackageName: LTO Squiz CLI
ReleaseNotesUrl: https://github.com/gazillabyte/lto-squiz/releases/tag/v$version
PackageUrl: https://github.com/gazillabyte/lto-squiz
License: MIT
LicenseUrl: https://github.com/gazillabyte/lto-squiz/blob/main/LICENSE
Copyright: Copyright (c) 2026 GazillaByte
ShortDescription: Read LTO cartridge memory with a tape drive and save JSON reports.
Description: Command-line tool for scanning LTO tapes in standalone drives and media libraries. Save cartridge identity, usage and LTFS metadata locally or send reports over HTTPS. CM updates require explicit opt-in.
Tags:
  - cli
  - lto
  - tape
  - backup
  - ltfs
ManifestType: defaultLocale
ManifestVersion: 1.28.0
"@
$manifest = @"
# yaml-language-server: `$schema=https://aka.ms/winget-manifest.version.1.28.0.schema.json
PackageIdentifier: $packageId
PackageVersion: $version
DefaultLocale: en-US
ManifestType: version
ManifestVersion: 1.28.0
"@
Set-Content -LiteralPath (Join-Path $versionPath "$packageId.installer.yaml") -Value $installer -Encoding utf8
Set-Content -LiteralPath (Join-Path $versionPath "$packageId.locale.en-US.yaml") -Value $locale -Encoding utf8
Set-Content -LiteralPath (Join-Path $versionPath "$packageId.yaml") -Value $manifest -Encoding utf8
$bundle = Join-Path (Split-Path $outputPath -Parent) "lto-squiz-$version-cli-winget.zip"
Compress-Archive -Path (Join-Path $outputPath 'manifests') -DestinationPath $bundle -Force
Write-Output "WinGet manifest bundle: $bundle"
Write-Output "Install manifests: $versionPath"
Write-Output 'Release assets must be published at InstallerUrl before installation. This does not submit to the WinGet catalog.'
