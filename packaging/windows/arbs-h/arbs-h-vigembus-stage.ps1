<#
.SYNOPSIS
  ARBS-H 0.3.5 (PAD1, EA-PAD1-R-03): put the official signed ViGEmBus 1.22.0 installer into the installer stage.

.DESCRIPTION
  Build step only (r1a_package.sh); nothing is installed or executed here. The file is the unchanged release asset of
  https://github.com/nefarius/ViGEmBus/releases/tag/v1.22.0 . It is downloaded once into -Cache (or taken from -Source)
  and accepted only when size, SHA-256 and the Authenticode signer (thumbprint + name) match the values pinned in
  arbs-h-setup.ps1 (Test-VigemInstallerFile, the same check the installer runs before the silent install). Same idea as
  scripts/download_usbip_transport.ps1 (pinned upstream signed file, verified before staging, never rebuilt).

  Usage: powershell -NoProfile -ExecutionPolicy Bypass -File arbs-h-vigembus-stage.ps1 -Destination <stage>\drivers\vigembus
         [-Cache <dir>] [-Source <already downloaded file>]

.NOTES
  ASCII only on purpose (Windows PowerShell 5.1 reads BOM-less scripts in the ANSI code page).
#>
param(
  [Parameter(Mandatory = $true)][string]$Destination,
  [string]$Cache = '',
  [string]$Source = ''
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

# Pins and Test-VigemInstallerFile (the helper's -Action lib defines functions only).
. (Join-Path $PSScriptRoot 'arbs-h-setup.ps1') -Action lib

if (-not $Source) {
  if (-not $Cache) { throw 'Give -Cache <dir> (download cache) or -Source <file>.' }
  New-Item -ItemType Directory -Path $Cache -Force | Out-Null
  $Source = Join-Path $Cache $script:VigemInstallerName
  if ((Test-Path -LiteralPath $Source) -and (Test-VigemInstallerFile $Source)) {
    throw "Cached ViGEmBus installer does not match the pinned file: $Source ($(Test-VigemInstallerFile $Source))"
  }
  if (-not (Test-Path -LiteralPath $Source)) {
    $partial = "$Source.partial"
    try {
      [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
      Invoke-WebRequest -UseBasicParsing -Uri $script:VigemInstallerUrl -OutFile $partial
      $bad = Test-VigemInstallerFile $partial
      if ($bad) { throw "Downloaded ViGEmBus installer failed the check: $bad" }
      Move-Item -LiteralPath $partial -Destination $Source
    }
    finally {
      if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial -Force }
    }
  }
}

$bad = Test-VigemInstallerFile $Source
if ($bad) { throw "ViGEmBus installer failed the check: $bad ($Source)" }
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
$target = Join-Path $Destination $script:VigemInstallerName
Copy-Item -LiteralPath $Source -Destination $target -Force
$bad = Test-VigemInstallerFile $target
if ($bad) { throw "Staged ViGEmBus installer failed the check: $bad ($target)" }
$sig = Get-AuthenticodeSignature -LiteralPath $target
Write-Output ('Staged ViGEmBus {0}: {1} sha256 {2} signer "{3}" thumbprint {4} (status {5})' -f $script:VigemVersion,
  $script:VigemInstallerName, $script:VigemInstallerSha256, $sig.SignerCertificate.Subject, $sig.SignerCertificate.Thumbprint, $sig.Status)
