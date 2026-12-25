# Checks, tests and builds Van.exe. Works in Windows PowerShell 5.1 and in PowerShell 7:
#   powershell -ExecutionPolicy Bypass -File build.ps1 [-OutputName Name.exe]
# Needs Windows x64, Visual Studio Build Tools 2022 (C++), and Blood and LLVM in .tools.
# To hand VAN out, use release.py: it builds with this script, tests everything and packs it.
param([ValidatePattern('^[A-Za-z0-9_-]+\.exe$')][string]$OutputName = 'Van.exe')
$ErrorActionPreference = 'Stop'

function Invoke-Tool {
    # Stops at the first tool that fails. Only PowerShell 7 can do that by itself.
    $name = $args[0]
    $rest = @($args | Select-Object -Skip 1)
    & $name @rest
    if ($LASTEXITCODE -ne 0) { throw "$name $rest ended with code $LASTEXITCODE" }
}

$output = Join-Path $PSScriptRoot $OutputName
if (Get-Process | Where-Object { $_.Path -eq $output }) { throw "$OutputName is running. Close it, then build again." }

$tools = Join-Path $PSScriptRoot '.tools'
$env:Path = "$tools\bin;$tools\llvm\bin;$env:Path"
$env:BLOOD_CC = Join-Path $tools 'llvm\bin\clang.exe'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Visual Studio Build Tools 2022 with C++ are missing.' }
$env:Path += ";$(Split-Path $vswhere)"     # the setup of Visual Studio looks for it too
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio Build Tools 2022 with C++ are missing.' }
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null

Push-Location (Join-Path $PSScriptRoot 'van')
try {
    Invoke-Tool blood --version
    Invoke-Tool blood check
    Invoke-Tool blood test
    Invoke-Tool blood lint
    # The icon, the name and the version of van.rc take the place of the resources that Blood would put in. The C
    # runtime goes into the program, so nobody has to install one. van.map tells which function an address in an
    # error file (loi.txt) belongs to. Blood hands no such options to the linker, but clang reads this variable.
    Invoke-Tool llvm-rc.exe /C 65001 /FO van.res van.rc
    $env:CCC_OVERRIDE_OPTIONS = '# s/vcruntime/libvcruntime/ s/msvcrt/libcmt/ +-Wl,/NODEFAULTLIB:msvcrt +-Wl,/NODEFAULTLIB:libucrt +-Wl,/MAP:van.map s/^.*blood-embed.res$/van.res/'
    Invoke-Tool blood build --release --opt s -o $output
    # Blood makes a console program. This one has a window of its own.
    Invoke-Tool editbin.exe /NOLOGO /SUBSYSTEM:WINDOWS $output
    Get-Item $output
} finally { $env:CCC_OVERRIDE_OPTIONS = $null; Pop-Location }
