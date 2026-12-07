# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
if (-not $env:VCPKG_ROOT) {
    $env:VCPKG_ROOT = 'C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\vcpkg'
}
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    cmake --preset windows-x64
    if ($LASTEXITCODE -ne 0) { throw 'Visual Studio 2022 project generation failed.' }
    Write-Output 'Open LTO-Squiz.slnf in Visual Studio 2022. Edit src/app.rc under Resource Files.'
} finally { Pop-Location }
