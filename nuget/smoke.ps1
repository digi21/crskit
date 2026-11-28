<#
.SYNOPSIS
    Smoke test of Digi21.CrsKit.Native.<version>.nupkg: restores it into temporary console projects, calls the C API and
    checks the files that build and publish copy.

.DESCRIPTION
    Creates the projects in a temporary folder and deletes it at the end. Scenarios, all with the package read from
    -PackageDirectory only:
      1. Direct reference, `dotnet build`: crskit/epsg.sqlite and the native library are in the output; the program runs.
      2. Direct reference, `dotnet publish` without a runtime identifier: checks that the publish folder contains `crskit/epsg.sqlite` and the native library, and runs the program.
      3. Direct reference, `dotnet publish -r <rid>` for the current platform: checks that the publish folder contains `crskit/epsg.sqlite` and the native library for the current platform, and runs the program.
      4. Direct reference, `dotnet publish -r <other platform rid>`: the library of that platform and the database are
         in the publish folder (the program is not run).
      5. Transitive reference (application -> class library -> package), `dotnet publish`: checks that the publish folder contains `crskit/epsg.sqlite` and the native library, and runs the program.
    The program calls crskit_abi_version, crskit_initialize with <AppContext.BaseDirectory>/crskit/epsg.sqlite, creates
    EPSG:4230 and EPSG:4258, creates the transformation with operation 1588 (Helmert, no grid) and compares one point
    with a fixed value.
    Needs the .NET SDK (restores nothing from the network: the only package source is -PackageDirectory).

.PARAMETER PackageDirectory
    Folder with Digi21.CrsKit.Native.<version>.nupkg.
.PARAMETER Framework
    Target framework of the temporary projects. Defaults to the major version of the installed SDK (net8.0, net10.0...).
.PARAMETER KeepTemporaryFolder
    Does not delete the temporary folder.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $PackageDirectory,
    [string] $Framework,
    [switch] $KeepTemporaryFolder
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# ED50 (EPSG:4230) to ETRS89 (EPSG:4258) with EPSG:1588, (latitude, longitude) in degrees. The expected point is the
# position-vector Helmert transformation of the parameters of EPSG:1588 (EPSG 12.057) computed outside crskit, ellipsoidal height of 0 metres.
$sourceLatitude = 40.0
$sourceLongitude = -3.0
$expectedLatitude = 39.99881635698851
$expectedLongitude = -3.0011870651975205
$toleranceDegrees = 1e-9

$packageId = 'Digi21.CrsKit.Native'
$PackageDirectory = (Resolve-Path -LiteralPath $PackageDirectory).ProviderPath
$package = Get-ChildItem -LiteralPath $PackageDirectory -Filter "$packageId.*.nupkg" | Select-Object -First 1
if (-not $package) { throw "No $packageId.*.nupkg in $PackageDirectory." }
$version = $package.Name.Substring($packageId.Length + 1, $package.Name.Length - $packageId.Length - 1 - '.nupkg'.Length)

if (-not $Framework) {
    $sdk = (& dotnet --version).Trim()
    $Framework = "net$($sdk.Split('.')[0]).0"
}

$isWindowsHost = $IsWindows
$currentRid = if ($isWindowsHost) { 'win-x64' } else { 'linux-x64' }
$otherRid = if ($isWindowsHost) { 'linux-x64' } else { 'win-x64' }
$nativeLibraryFileNamesByRid = @{ 'win-x64' = 'crskit_c.dll'; 'linux-x64' = 'libcrskit_c.so' }

$invariant = [System.Globalization.CultureInfo]::InvariantCulture
function Format-Double([double] $value) { $value.ToString('R', $invariant) }

$temporaryDirectoryPath = Join-Path ([System.IO.Path]::GetTempPath()) "crskit-smoke-$([guid]::NewGuid().ToString('N'))"
$failures = [System.Collections.Generic.List[string]]::new()
$savedEpsgVariable = $env:DIGI21_EPSG_SQLITE

function Write-Utf8File([string] $path, [string] $text) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
    [System.IO.File]::WriteAllText($path, $text, (New-Object System.Text.UTF8Encoding($false)))
}

function Assert-FileExists([string] $scenario, [string] $path) {
    if (Test-Path -LiteralPath $path -PathType Leaf) { Write-Host "  ok: $path" }
    else { $failures.Add("${scenario}: missing $path"); Write-Host "  MISSING: $path" -ForegroundColor Red }
}

function Invoke-Dotnet([string] $scenario, [string[]] $arguments) {
    $output = & dotnet @arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        $output | ForEach-Object { Write-Host "    $_" }
        $failures.Add("${scenario}: dotnet $($arguments -join ' ') exited with $LASTEXITCODE")
        return $false
    }
    return $true
}

function Invoke-Program([string] $scenario, [string] $folder) {
    $output = & dotnet (Join-Path $folder 'Smoke.dll') 2>&1
    $output | ForEach-Object { Write-Host "    $_" }
    if ($LASTEXITCODE -ne 0) { $failures.Add("${scenario}: the program exited with $LASTEXITCODE") }
}

$programSource = @"
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

static class Program
{
    const string Library = "crskit_c";

    [DllImport(Library)] static extern uint crskit_abi_version();
    [DllImport(Library)] static extern int crskit_initialize([MarshalAs(UnmanagedType.LPUTF8Str)] string? epsgDatabasePath, [MarshalAs(UnmanagedType.LPUTF8Str)] string? gridDirectoryPath);
    [DllImport(Library)] static extern int crskit_get_epsg_version(byte[]? buffer, nuint bufferSize, out nuint requiredSize);
    [DllImport(Library)] static extern int crskit_get_last_error_message(byte[]? buffer, nuint bufferSize, out nuint requiredSize);
    [DllImport(Library)] static extern int crskit_crs_create_from_epsg(int epsgCode, out IntPtr crs);
    [DllImport(Library)] static extern void crskit_crs_release(IntPtr crs);
    [DllImport(Library)] static extern int crskit_transformation_create(IntPtr source, IntPtr target, int operationEpsgCode, out IntPtr transformation);
    [DllImport(Library)] static extern int crskit_transformation_transform(IntPtr transformation, double[] source, double[] target, nuint pointCount, int[] pointStatuses);
    [DllImport(Library)] static extern void crskit_transformation_release(IntPtr transformation);

    static string ReadNativeUtf8String(Func<byte[]?, nuint, (int Status, nuint RequiredByteCount)> call)
    {
        var status = call(null, 0);
        if (status.Status != -4 && status.Status != 0) return "<status " + status.Status + ">";
        var buffer = new byte[(int)status.RequiredByteCount];
        status = call(buffer, (nuint)buffer.Length);
        return status.Status == 0 ? Encoding.UTF8.GetString(buffer, 0, buffer.Length - 1) : "<status " + status.Status + ">";
    }

    static string GetLastErrorMessage() => ReadNativeUtf8String((buffer, size) => { var s = crskit_get_last_error_message(buffer, size, out var required); return (s, required); });

    static void ThrowIfStatusIndicatesError(int status, string nativeFunctionName)
    {
        if (status != 0) throw new InvalidOperationException(nativeFunctionName + " returned " + status + ": " + GetLastErrorMessage());
    }

    static int Main()
    {
        try
        {
            var abi = crskit_abi_version();
            Console.WriteLine("ABI version: " + (abi >> 16) + "." + (abi & 0xFFFF));
            if ((abi >> 16) != 1) throw new InvalidOperationException("Unexpected ABI major version.");

            var epsgDatabaseFilePath = Path.Combine(AppContext.BaseDirectory, "crskit", "epsg.sqlite");
            Console.WriteLine("Database: " + epsgDatabaseFilePath);
            ThrowIfStatusIndicatesError(crskit_initialize(epsgDatabaseFilePath, null), "crskit_initialize");
            Console.WriteLine("EPSG version: " + ReadNativeUtf8String((buffer, size) => { var s = crskit_get_epsg_version(buffer, size, out var required); return (s, required); }));

            ThrowIfStatusIndicatesError(crskit_crs_create_from_epsg(4230, out var ed50), "crskit_crs_create_from_epsg(4230)");
            ThrowIfStatusIndicatesError(crskit_crs_create_from_epsg(4258, out var etrs89), "crskit_crs_create_from_epsg(4258)");
            ThrowIfStatusIndicatesError(crskit_transformation_create(ed50, etrs89, 1588, out var transformation), "crskit_transformation_create");

            var source = new double[] { $(Format-Double $sourceLatitude), $(Format-Double $sourceLongitude) };
            var target = new double[2];
            var pointStatuses = new int[1];
            ThrowIfStatusIndicatesError(crskit_transformation_transform(transformation, source, target, 1, pointStatuses), "crskit_transformation_transform");
            Console.WriteLine("Result: " + target[0].ToString("R", System.Globalization.CultureInfo.InvariantCulture) + " " + target[1].ToString("R", System.Globalization.CultureInfo.InvariantCulture));

            crskit_transformation_release(transformation);
            crskit_crs_release(etrs89);
            crskit_crs_release(ed50);

            const double ExpectedLatitude = $(Format-Double $expectedLatitude);
            const double ExpectedLongitude = $(Format-Double $expectedLongitude);
            const double Tolerance = $(Format-Double $toleranceDegrees);
            if (Math.Abs(target[0] - ExpectedLatitude) > Tolerance || Math.Abs(target[1] - ExpectedLongitude) > Tolerance)
                throw new InvalidOperationException("The transformed point differs from the expected one by more than " + Tolerance + " degrees.");
            Console.WriteLine("OK");
            return 0;
        }
        catch (Exception exception)
        {
            Console.WriteLine("FAILED: " + exception.Message);
            return 1;
        }
    }
}
"@

function New-SmokeProject([string] $folder, [string] $projectReferenceXml, [string] $packageReferenceXml, [bool] $executable) {
    $outputType = if ($executable) { '<OutputType>Exe</OutputType>' } else { '' }
    Write-Utf8File (Join-Path $folder 'Smoke.csproj') @"
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    $outputType
    <TargetFramework>$Framework</TargetFramework>
    <Nullable>enable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
    <UseAppHost>false</UseAppHost>
    <SelfContained>false</SelfContained>
    <AssemblyName>Smoke</AssemblyName>
    <RestorePackagesPath>$(Join-Path $temporaryDirectoryPath 'packages')</RestorePackagesPath>
    <NuGetAudit>false</NuGetAudit>
  </PropertyGroup>
  <ItemGroup>
    $packageReferenceXml
    $projectReferenceXml
  </ItemGroup>
</Project>
"@
}

try {
    New-Item -ItemType Directory -Force -Path $temporaryDirectoryPath | Out-Null
    $env:DIGI21_EPSG_SQLITE = $null

    # The generated NuGet configuration uses `PackageDirectory` as its only package source.
    Write-Utf8File (Join-Path $temporaryDirectoryPath 'nuget.config') @"
<?xml version="1.0" encoding="utf-8"?>
<configuration>
  <packageSources>
    <clear />
    <add key="local" value="$PackageDirectory" />
  </packageSources>
</configuration>
"@
    $env:DOTNET_NOLOGO = '1'
    $env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'

    $directReferenceProjectDirectoryPath = Join-Path $temporaryDirectoryPath 'direct'
    New-SmokeProject $directReferenceProjectDirectoryPath '' "<PackageReference Include=`"$packageId`" Version=`"$version`" />" $true
    Write-Utf8File (Join-Path $directReferenceProjectDirectoryPath 'Program.cs') $programSource

    function Test-Output([string] $scenario, [string] $folder, [string] $rid, [bool] $flatNative, [bool] $run) {
        $native = if ($flatNative) { Join-Path $folder $nativeLibraryFileNamesByRid[$rid] } else { Join-Path $folder "runtimes/$rid/native/$($nativeLibraryFileNamesByRid[$rid])" }
        Assert-FileExists $scenario (Join-Path $folder 'crskit/epsg.sqlite')
        Assert-FileExists $scenario $native
        if ($run) { Invoke-Program $scenario $folder }
    }

    Write-Host "Package $packageId $version, framework $Framework, platform $currentRid."

    Write-Host '1. Direct reference, build'
    $folder = Join-Path $temporaryDirectoryPath 'out-build'
    if (Invoke-Dotnet 'build' @('build', (Join-Path $directReferenceProjectDirectoryPath 'Smoke.csproj'), '-c', 'Release', '-o', $folder, '--configfile', (Join-Path $temporaryDirectoryPath 'nuget.config'))) {
        Test-Output 'build' $folder $currentRid $false $true
    }

    Write-Host '2. Direct reference, publish without a runtime identifier'
    $folder = Join-Path $temporaryDirectoryPath 'out-publish'
    if (Invoke-Dotnet 'publish' @('publish', (Join-Path $directReferenceProjectDirectoryPath 'Smoke.csproj'), '-c', 'Release', '-o', $folder, '--no-restore')) {
        Test-Output 'publish' $folder $currentRid $false $true
    }

    foreach ($rid in @($currentRid, $otherRid)) {
        Write-Host "$(if ($rid -eq $currentRid) { '3' } else { '4' }). Direct reference, publish -r $rid"
        $folder = Join-Path $temporaryDirectoryPath "out-publish-$rid"
        $scenario = "publish -r $rid"
        if (Invoke-Dotnet $scenario @('publish', (Join-Path $directReferenceProjectDirectoryPath 'Smoke.csproj'), '-c', 'Release', '-r', $rid, '--self-contained', 'false', '-o', $folder, '--configfile', (Join-Path $temporaryDirectoryPath 'nuget.config'))) {
            Test-Output $scenario $folder $rid $true ($rid -eq $currentRid)
        }
    }

    Write-Host '5. Transitive reference, publish without a runtime identifier'
    $libraryProjectDirectoryPath = Join-Path $temporaryDirectoryPath 'transitive/Library'
    New-SmokeProject $libraryProjectDirectoryPath '' "<PackageReference Include=`"$packageId`" Version=`"$version`" />" $false
    Write-Utf8File (Join-Path $libraryProjectDirectoryPath 'Library.cs') 'public static class Library { }'
    $applicationProjectDirectoryPath = Join-Path $temporaryDirectoryPath 'transitive/Application'
    New-SmokeProject $applicationProjectDirectoryPath '<ProjectReference Include="../Library/Smoke.csproj" />' '' $true
    # Both projects have the assembly name Smoke in their own folder; assign `SmokeLibrary` as the class library's assembly name.
    (Get-Content -LiteralPath (Join-Path $libraryProjectDirectoryPath 'Smoke.csproj') -Raw).Replace('<AssemblyName>Smoke</AssemblyName>', '<AssemblyName>SmokeLibrary</AssemblyName>') |
        ForEach-Object { Write-Utf8File (Join-Path $libraryProjectDirectoryPath 'Smoke.csproj') $_ }
    Write-Utf8File (Join-Path $applicationProjectDirectoryPath 'Program.cs') $programSource
    $folder = Join-Path $temporaryDirectoryPath 'out-transitive'
    if (Invoke-Dotnet 'transitive publish' @('publish', (Join-Path $applicationProjectDirectoryPath 'Smoke.csproj'), '-c', 'Release', '-o', $folder, '--configfile', (Join-Path $temporaryDirectoryPath 'nuget.config'))) {
        Test-Output 'transitive publish' $folder $currentRid $false $true
    }
}
finally {
    $env:DIGI21_EPSG_SQLITE = $savedEpsgVariable
    if ($KeepTemporaryFolder) { Write-Host "Temporary folder kept: $temporaryDirectoryPath" }
    else { Remove-Item -LiteralPath $temporaryDirectoryPath -Recurse -Force -ErrorAction SilentlyContinue }
}

if ($failures.Count -gt 0) {
    Write-Host 'Smoke test FAILED:' -ForegroundColor Red
    $failures | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    exit 1
}
Write-Host 'Smoke test passed.'
exit 0
