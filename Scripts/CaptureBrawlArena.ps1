[CmdletBinding()]
param([string]$EngineRoot,[ValidateRange(1280,3840)][int]$Width=1920,[ValidateRange(720,2160)][int]$Height=1080,[ValidateRange(60,900)][int]$TimeoutSeconds=300)
# DEV capture of the brawl map (docs/systems/BRAWL_ARENA.md): runs L_BrawlArena in the real game renderer with the
# ALDBrawlArenaPreview game mode, a plain game engine and game instance, all set by command-line INI overrides, so no shipped entry path
# changes. Six seat bodies stand in the three rings, each ring shows one stage (step 1 flat ring; step 4 gaps and pillars;
# rails down and the boundary shrinking); the native collision is probed as bodies and pushes meet it, and screenshots are
# taken from the game camera. Writes BrawlArena.json and the PNGs to Artifacts/BrawlArena-Capture-*.
. (Join-Path $PSScriptRoot 'Common.ps1')
$engine = Resolve-LDEngine $EngineRoot
Assert-LDEditorModules
Set-LDPlatformValidation Skip
$binary = Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor.exe'
$project = Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'
$output = New-LDArtifactDirectory ("BrawlArena-Capture-{0}x{1}" -f $Width, $Height)
$user = Join-Path $output 'User'
New-Item -ItemType Directory -Path $user | Out-Null
$maps = '[/Script/EngineSettings.GameMapsSettings]'
$arguments = ('"{0}" /Game/Lockdown/Brawl/Maps/L_BrawlArena -game -windowed -RenderOffScreen -ForceRes -ResX={1} -ResY={2} -nosound -nop4 ' +
    '-DisablePlugins=AllToolsets,ModelContextProtocol,Fab -DisablePython -UserDir="{3}" ' +
    '-ini:Engine:[/Script/Engine.Engine]:GameEngine=/Script/Engine.GameEngine,{4}:GameInstanceClass=/Script/Engine.GameInstance,{4}:GlobalDefaultGameMode=/Script/Lockdown.LDBrawlArenaPreview ' +
    '-LDBrawlArenaCapture="{5}" -abslog="{6}"') -f $project, $Width, $Height, $user, $maps, $output, (Join-Path $output 'Capture.log')
@{sourceRevision=(git rev-parse HEAD);sourceDirty=[bool](git status --porcelain);width=$Width;height=$Height;method='DEV capture: L_BrawlArena in the game renderer, ALDBrawlArenaPreview poses seat bodies and probes collision; no match rules'}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $output 'Environment.json') -Encoding utf8
$process = Start-Process -FilePath $binary -ArgumentList $arguments -WindowStyle Hidden -PassThru
if (-not $process.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $process.Id -Force; throw "Brawl capture timed out: $output" }
$reportPath = Join-Path $output 'BrawlArena.json'
if (-not (Test-Path -LiteralPath $reportPath)) { throw "Missing brawl capture report: $output" }
$report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
foreach ($check in $report.checks) { Write-Host ("{0} {1}: {2}" -f $(if ($check.passed) { 'PASS' } else { 'FAIL' }), $check.name, $check.detail) }
foreach ($name in $report.screenshots) { if (-not (Test-Path -LiteralPath (Join-Path $output $name))) { throw "Missing screenshot $name in $output" } }
if (-not $report.passed) { throw "Brawl capture checks failed: $reportPath" }
Write-Host "Brawl arena captured: $output"
