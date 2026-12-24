[CmdletBinding()]
param([string]$EngineRoot)
# Builds the 淫人王 brawl map /Game/Lockdown/Brawl/Maps/L_BrawlArena and its floor material M_LDBrawlFloor (from
# Scripts/BrawlArenaFloor.hlsl) in a headless editor (LDBrawlArenaMap commandlet, docs/systems/BRAWL_ARENA.md).
# Writes only under /Game/Lockdown/Brawl; no other map or asset is opened for writing.
. (Join-Path $PSScriptRoot 'Common.ps1')
$engine = Resolve-LDEngine $EngineRoot
Assert-LDEditorModules
Set-LDPlatformValidation Skip
$project = Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'
$output = New-LDArtifactDirectory 'BrawlArena-Build'
$logPath = Join-Path $output 'BrawlArenaMap.log'
Invoke-LDTool -Tool (Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe') -ToolArguments @($project, '-run=LDBrawlArenaMap', '-unattended', '-nop4', '-nosound', '-AllowCommandletRendering') -LogPath $logPath
if (-not (Select-String -LiteralPath $logPath -SimpleMatch 'LD_BRAWL_ARENA_MAP_BUILT' -Quiet)) { throw "The brawl map was not built. Log: $logPath" }
Write-Host "Brawl map built. Evidence: $output"
