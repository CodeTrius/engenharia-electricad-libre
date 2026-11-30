param(
    [string]$PluginDirectory = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'LibreCAD\plugins')
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildSource = Join-Path $projectRoot 'build\electricad1.dll'
$packageSource = Join-Path $projectRoot 'electricad1.dll'
$source = if (Test-Path -LiteralPath $buildSource) { $buildSource } else { $packageSource }
$destination = Join-Path $PluginDirectory 'electricad1.dll'
$backupDirectory = Join-Path $PluginDirectory '_backup'
$legacyBackup = "$destination.bak"

if (-not (Test-Path -LiteralPath $source)) {
    throw "Plugin não compilado: $source"
}
if (Get-Process -Name LibreCAD -ErrorAction SilentlyContinue) {
    throw 'Feche o LibreCAD antes de instalar o plugin.'
}

New-Item -ItemType Directory -Path $PluginDirectory -Force | Out-Null
New-Item -ItemType Directory -Path $backupDirectory -Force | Out-Null

if (Test-Path -LiteralPath $legacyBackup) {
    $legacyTarget = Join-Path $backupDirectory 'electricad1-legacy.dll.bak'
    Move-Item -LiteralPath $legacyBackup -Destination $legacyTarget -Force
}
if (Test-Path -LiteralPath $destination) {
    $timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $backup = Join-Path $backupDirectory "electricad1-$timestamp.dll.bak"
    Copy-Item -LiteralPath $destination -Destination $backup -Force
}

Copy-Item -LiteralPath $source -Destination $destination -Force
Write-Host "Plugin instalado em $destination"
