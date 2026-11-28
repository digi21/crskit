<#
.SYNOPSIS
    Builds Digi21.CrsKit.Native.<version>.nupkg from the native libraries and the EPSG database.

.DESCRIPTION
    Copies the inputs and the files of this folder into a temporary layout, generates a temporary project that only has
    the .nuspec, and runs `dotnet pack` on it. The script creates its temporary files outside the repository and writes
    the package to `OutputDirectory`. Runs on Windows PowerShell 7 and on pwsh on Linux; it needs the .NET SDK and no
    nuget.exe.

.PARAMETER WindowsLibraryFilePath
    Path to crskit_c.dll (x64).
.PARAMETER LinuxLibraryFilePath
    Path to libcrskit_c.so (x86-64).
.PARAMETER EpsgDatabaseFilePath
    Path to the EPSG SQLite database (the file that python-epsg/fetch.py puts in crskit_epsg/epsg.sqlite).
.PARAMETER OutputDirectory
    Folder that receives the .nupkg. It is created when it does not exist.
.PARAMETER Version
    Package version. Defaults to the version in pyproject.toml.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $WindowsLibraryFilePath,
    [Parameter(Mandatory)] [string] $LinuxLibraryFilePath,
    [Parameter(Mandatory)] [string] $EpsgDatabaseFilePath,
    [Parameter(Mandatory)] [string] $OutputDirectory,
    [string] $Version
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$packageId = 'Digi21.CrsKit.Native'
$nugetDirectory = $PSScriptRoot
$repositoryRoot = Split-Path -Parent $nugetDirectory

function Resolve-InputFile([string] $path, [string] $inputFileDescription) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "$inputFileDescription not found: $path"
    }
    return (Resolve-Path -LiteralPath $path).ProviderPath
}

function Get-FirstBytes([string] $path, [int] $count) {
    $stream = [System.IO.File]::OpenRead($path)
    try {
        $buffer = New-Object byte[] $count
        $bytesReadCount = $stream.Read($buffer, 0, $count)
        return $buffer[0..($bytesReadCount - 1)]
    }
    finally { $stream.Dispose() }
}

$WindowsLibraryFilePath = Resolve-InputFile $WindowsLibraryFilePath 'Windows library'
$LinuxLibraryFilePath = Resolve-InputFile $LinuxLibraryFilePath 'Linux library'
$EpsgDatabaseFilePath = Resolve-InputFile $EpsgDatabaseFilePath 'EPSG database'

if (-not $Version) {
    $line = Select-String -LiteralPath (Join-Path $repositoryRoot 'pyproject.toml') -Pattern '^version = "([^"]+)"' | Select-Object -First 1
    if (-not $line) { throw 'No version line found in pyproject.toml.' }
    $Version = $line.Matches[0].Groups[1].Value
}
if ($Version -notmatch '^\d+\.\d+\.\d+([-+][0-9A-Za-z.-]+)?$') {
    throw "Version '$Version' is not a NuGet version of the form x.y.z."
}

# File format checks that need no external tool.
$bytes = Get-FirstBytes $WindowsLibraryFilePath 2
if ($bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) { throw "$WindowsLibraryFilePath is not a Windows PE file (no 'MZ' header)." }
$bytes = Get-FirstBytes $LinuxLibraryFilePath 4
if ($bytes[0] -ne 0x7F -or $bytes[1] -ne 0x45 -or $bytes[2] -ne 0x4C -or $bytes[3] -ne 0x46) { throw "$LinuxLibraryFilePath is not an ELF file." }
$bytes = Get-FirstBytes $EpsgDatabaseFilePath 15
if ([System.Text.Encoding]::ASCII.GetString($bytes) -ne 'SQLite format 3') { throw "$EpsgDatabaseFilePath is not a SQLite database." }

# Exports: only crskit_* may be exported. The PE export check always runs. The Linux export check runs when `nm` is available and the script is running outside Windows.

# Names of the exported functions of a PE32+ file, read from its export directory (no dumpbin needed).
function Get-PeExportNames([string] $path) {
    $data = [System.IO.File]::ReadAllBytes($path)
    $peOffset = [BitConverter]::ToInt32($data, 0x3C)
    if ([BitConverter]::ToUInt32($data, $peOffset) -ne 0x00004550) { throw "$path has no PE signature." }
    $coffHeaderOffset = $peOffset + 4
    if ([BitConverter]::ToUInt16($data, $coffHeaderOffset) -ne 0x8664) { throw "$path is not an x64 PE file." }
    $sectionCount = [BitConverter]::ToUInt16($data, $coffHeaderOffset + 2)
    $optionalHeaderSizeBytes = [BitConverter]::ToUInt16($data, $coffHeaderOffset + 16)
    $optionalHeaderOffset = $coffHeaderOffset + 20
    if ([BitConverter]::ToUInt16($data, $optionalHeaderOffset) -ne 0x20B) { throw "$path is not a PE32+ file." }
    $exportRva = [BitConverter]::ToUInt32($data, $optionalHeaderOffset + 112)
    if ($exportRva -eq 0) { return @() }

    $sections = foreach ($sectionIndex in 0..($sectionCount - 1)) {
        $sectionHeaderOffset = $optionalHeaderOffset + $optionalHeaderSizeBytes + 40 * $sectionIndex
        [pscustomobject]@{
            Rva  = [BitConverter]::ToUInt32($data, $sectionHeaderOffset + 12)
            Size = [Math]::Max([BitConverter]::ToUInt32($data, $sectionHeaderOffset + 8), [BitConverter]::ToUInt32($data, $sectionHeaderOffset + 16))
            RawDataFileOffset = [BitConverter]::ToUInt32($data, $sectionHeaderOffset + 20)
        }
    }
    $toOffset = {
        param([uint32] $rva)
        $section = $sections | Where-Object { $rva -ge $_.Rva -and $rva -lt $_.Rva + $_.Size } | Select-Object -First 1
        if (-not $section) { throw "RVA $rva of $path is outside every section." }
        [int] ($rva - $section.Rva + $section.RawDataFileOffset)
    }

    $exportDirectoryOffset = & $toOffset $exportRva
    $nameCount = [BitConverter]::ToUInt32($data, $exportDirectoryOffset + 24)
    $exportNameTableOffset = & $toOffset ([BitConverter]::ToUInt32($data, $exportDirectoryOffset + 32))
    foreach ($exportNameIndex in 0..($nameCount - 1)) {
        $start = & $toOffset ([BitConverter]::ToUInt32($data, $exportNameTableOffset + 4 * $exportNameIndex))
        $end = $start
        while ($data[$end] -ne 0) { $end++ }
        [System.Text.Encoding]::ASCII.GetString($data, $start, $end - $start)
    }
}

$exports = @(Get-PeExportNames $WindowsLibraryFilePath)
if ($exports.Count -eq 0) { throw "$WindowsLibraryFilePath exports no functions." }
$exportNamesWithoutCrskitPrefix = @($exports | Where-Object { $_ -notlike 'crskit_*' })
if ($exportNamesWithoutCrskitPrefix.Count -gt 0) { throw "$WindowsLibraryFilePath exports names that do not start with crskit_: $($exportNamesWithoutCrskitPrefix -join ', ')" }
Write-Host "PE export table: $($exports.Count) functions, all crskit_*."

$nm = Get-Command nm -ErrorAction SilentlyContinue
if ($nm -and -not $IsWindows) {
    $symbols = & $nm.Source -D --defined-only $LinuxLibraryFilePath | ForEach-Object { (($_ -split '\s+')[-1]) -replace '@.*', '' }
    $symbolNamesWithoutCrskitPrefix = @($symbols | Where-Object { $_ -and $_ -notlike 'crskit_*' })
    if ($symbolNamesWithoutCrskitPrefix.Count -gt 0) { throw "$LinuxLibraryFilePath exports symbols that do not start with crskit_: $($symbolNamesWithoutCrskitPrefix -join ', ')" }
    Write-Host "nm: $(@($symbols).Count) exports, all crskit_*."
}
else {
    Write-Host 'nm not usable here: the exports of the Linux library are not checked.'
}

$sources = @{
    'LICENSE'              = Join-Path $repositoryRoot 'LICENSE'
    'EPSG-TERMS-OF-USE.md' = Join-Path $repositoryRoot 'python-epsg/crskit_epsg/EPSG-TERMS-OF-USE.md'
    'include/crskit_c.h'   = Join-Path $repositoryRoot 'capi/include/crskit_c.h'
    'README.md'            = Join-Path $nugetDirectory 'README.md'
    'buildTransitive/Digi21.CrsKit.Native.targets' = Join-Path $nugetDirectory 'buildTransitive/Digi21.CrsKit.Native.targets'
}
foreach ($entry in $sources.GetEnumerator()) {
    if (-not (Test-Path -LiteralPath $entry.Value -PathType Leaf)) { throw "Repository file not found: $($entry.Value)" }
}
$nuspecFilePath = Join-Path $nugetDirectory "$packageId.nuspec"

New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).ProviderPath

$temporaryDirectoryPath = Join-Path ([System.IO.Path]::GetTempPath()) "crskit-pack-$([guid]::NewGuid().ToString('N'))"
$packageContentsDirectoryPath = Join-Path $temporaryDirectoryPath 'layout'
try {
    New-Item -ItemType Directory -Force -Path $packageContentsDirectoryPath | Out-Null
    function Copy-ToPackageContentsDirectory([string] $source, [string] $relativePath) {
        $target = Join-Path $packageContentsDirectoryPath $relativePath
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath $source -Destination $target
    }
    Copy-ToPackageContentsDirectory $WindowsLibraryFilePath 'runtimes/win-x64/native/crskit_c.dll'
    Copy-ToPackageContentsDirectory $LinuxLibraryFilePath 'runtimes/linux-x64/native/libcrskit_c.so'
    Copy-ToPackageContentsDirectory $EpsgDatabaseFilePath 'data/epsg.sqlite'
    foreach ($entry in $sources.GetEnumerator()) { Copy-ToPackageContentsDirectory $entry.Value $entry.Key }

    # A project with no sources: it only gives `dotnet pack` a place to read the .nuspec from. The implicit framework
    # reference is disabled so that restoring it needs no download.
    $packProjectFilePath = Join-Path $temporaryDirectoryPath 'pack.csproj'
    @"
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net8.0</TargetFramework>
    <DisableImplicitFrameworkReferences>true</DisableImplicitFrameworkReferences>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <GenerateAssemblyInfo>false</GenerateAssemblyInfo>
    <IncludeBuildOutput>false</IncludeBuildOutput>
    <IncludeSymbols>false</IncludeSymbols>
    <SuppressDependenciesWhenPacking>true</SuppressDependenciesWhenPacking>
    <NoWarn>`$(NoWarn);NU5128;CS2008;CS8021</NoWarn>
    <PackageId>$packageId</PackageId>
    <Version>$Version</Version>
    <NuspecFile>$nuspecFilePath</NuspecFile>
    <NuspecBasePath>$packageContentsDirectoryPath</NuspecBasePath>
    <NuspecProperties>version=$Version</NuspecProperties>
  </PropertyGroup>
</Project>
"@ | Set-Content -LiteralPath $packProjectFilePath -Encoding utf8

    Push-Location $temporaryDirectoryPath
    try {
        & dotnet pack $packProjectFilePath -c Release -o $OutputDirectory --nologo -p:NoBuild=false
        if ($LASTEXITCODE -ne 0) { throw "dotnet pack failed with exit code $LASTEXITCODE." }
    }
    finally { Pop-Location }
}
finally {
    Remove-Item -LiteralPath $temporaryDirectoryPath -Recurse -Force -ErrorAction SilentlyContinue
}

$packageFilePath = Join-Path $OutputDirectory "$packageId.$Version.nupkg"
if (-not (Test-Path -LiteralPath $packageFilePath)) { throw "Expected package not found: $packageFilePath" }
Write-Host "Package: $packageFilePath ($((Get-Item -LiteralPath $packageFilePath).Length) bytes)"
