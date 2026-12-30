$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
function Run([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed: $LASTEXITCODE" }
}
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "CMake 3.28+ and Visual Studio 2022 are only required on the build machine."
}
$dist = Join-Path $PSScriptRoot "dist"
$stage = Join-Path $dist "stage"
if (Test-Path $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
Run "cmake" @("--preset","windows-x64")
Run "cmake" @("--build","--preset","windows-x64","--parallel")
Run "ctest" @("--test-dir","build_x64","-C","RelWithDebInfo","--output-on-failure")
Run "cmake" @("--install","build_x64","--config","RelWithDebInfo","--prefix",$stage)
$dll = Join-Path $stage "kanachin-nicolive\bin\64bit\kanachin-nicolive.dll"
if (-not (Test-Path -LiteralPath $dll)) { throw "Expected DLL not found." }
# Verify real x64 PE DLL before packaging (not a placeholder or text file).
$reader = [IO.BinaryReader]::new([IO.File]::OpenRead($dll))
try {
    if ($reader.ReadUInt16() -ne 0x5A4D) { throw "Not a PE image" }
    $reader.BaseStream.Position=0x3C
    $offset=$reader.ReadUInt32()
    $reader.BaseStream.Position=$offset
    if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) { throw "Not an x64 PE image" }
    $reader.BaseStream.Position=$offset+22
    if (($reader.ReadUInt16() -band 0x2000) -eq 0) { throw "Not a DLL" }
} finally { $reader.Dispose() }
$iscc = Get-Command ISCC.exe -ErrorAction SilentlyContinue
if ($iscc) { $compiler = $iscc.Source } else { $compiler = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
if (-not (Test-Path -LiteralPath $compiler)) { throw "Inno Setup 6 is missing from the build machine." }
Run $compiler @("installer\setup.iss")
$setup = Join-Path $dist "KANACHIN-NicoLive-Multi-Viewer-v0.1.2-Setup-x64.exe"
if (-not (Test-Path -LiteralPath $setup)) { throw "Expected installer not found." }
$zip = Join-Path $dist "KANACHIN-NicoLive-Multi-Viewer-v0.1.2-win64.zip"
Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
Get-FileHash -Algorithm SHA256 $setup,$zip | ForEach-Object { "$($_.Hash)  $([IO.Path]::GetFileName($_.Path))" } | Set-Content -Encoding ascii (Join-Path $dist "SHA256SUMS.txt")
Write-Host "Completed: $setup"
