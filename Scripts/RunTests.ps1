# Runs the Lockdown.Rules automation tests in a headless editor and checks the report against CheckRuleReport.py.
#   .\Scripts\RunTests.ps1 -Full                            # explicit gate; heavy imports only when needed
#   .\Scripts\RunTests.ps1 -Filter Lockdown.Rules.DemoGrowth # development only: tests under these path prefixes
#   .\Scripts\RunTests.ps1 -Full -ImportTests Run            # explicit complete gate, including data imports
# A -Filter run is partial and never a gate. -ImportTests Skip/Auto decide only the data-import group (CheckRuleReport
# IMPORT_TESTS); Auto asks CIChangeScope.py whether this worktree changed any of its inputs since its merge base with
# -Base, the same decision the PR check makes.
[CmdletBinding()]
param([string]$EngineRoot, [ValidateSet('Lockdown.Rules')][string]$Suite='Lockdown.Rules', [ValidateRange(30,1800)][int]$TimeoutSeconds=900,
    [string[]]$Filter, [switch]$Full, [ValidateSet('Run','Skip','Auto')][string]$ImportTests='Auto', [string]$Base='origin/main')
# UTF-8 for this process and every child it starts, whatever the system locale (a zh-CN console defaults to GBK).
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$OutputEncoding = [Console]::OutputEncoding
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
$ErrorActionPreference = 'Stop'
$Filter = @($Filter | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (($Full -and $Filter.Count) -or (-not $Full -and -not $Filter.Count) -or $Filter -contains 'Lockdown.Rules') {
    throw 'Choose explicit -Full for the full suite, or -Filter <specific prefixes> for a partial run; do not combine them.'
}
. (Join-Path $PSScriptRoot 'Common.ps1')
if ($ImportTests -eq 'Auto') {
    $decision = @(& python -B (Join-Path $PSScriptRoot 'CIChangeScope.py') --base $Base --worktree)
    if ($LASTEXITCODE -ne 0) { throw "CIChangeScope.py could not decide the data-import tests against $Base." }
    $line = @($decision | Where-Object { $_ -match '^import_tests=(run|skip)$' })
    if ($line.Count -ne 1) { throw "CIChangeScope.py printed no single import_tests decision: $decision" }
    $ImportTests = if ($line[0] -eq 'import_tests=run') { 'Run' } else { 'Skip' }
    Write-Host "Data-import tests: $ImportTests (changes since the merge base with $Base)."
}
$selection = @()
foreach ($prefix in @($Filter)) { if ($prefix) { $selection += @('--prefix', $prefix) } }
if ($ImportTests -eq 'Skip') { $selection += '--skip-import' }
$planText = & python -B (Join-Path $PSScriptRoot 'CheckRuleReport.py') --plan @selection | Out-String
if ($LASTEXITCODE -ne 0) { throw 'CheckRuleReport.py could not plan the selected rule tests.' }
$plan = $planText | ConvertFrom-Json
if (-not $Full -and $plan.count -ge ($plan.required - @($plan.skipped_import).Count)) {
    throw 'This selection is the complete suite for the import mode; choose explicit -Full instead.'
}
$engine = Resolve-LDEngine $EngineRoot
Assert-LDEditorModules
$buffer = [byte[]]::new(7)
foreach ($asset in Get-ChildItem -LiteralPath (Join-Path (Get-LDProjectRoot) 'Content') -Recurse -File -Include '*.uasset', '*.umap') {
    $stream = [IO.File]::OpenRead($asset.FullName)
    try { $read = $stream.Read($buffer, 0, 7) } finally { $stream.Dispose() }
    if ($read -eq 7 -and [Text.Encoding]::ASCII.GetString($buffer) -eq 'version') {
        throw "Asset is a Git LFS pointer: $($asset.FullName). Run git lfs pull before rule tests."
    }
}
Set-LDPlatformValidation Skip
if ($plan.partial) { Write-Host "PARTIAL RUN, NOT A GATE: $($plan.count) of $($plan.required) required rule tests ($($Filter -join ', '))." }
if (@($plan.skipped_import).Count) { Write-Host "Leaving out the data-import group: $($plan.skipped_import -join ', ')." }
Write-Host "Native fixture profile: $($plan.fixture_profile)."
$output = New-LDArtifactDirectory 'Automation'
$reportPath = Join-Path $output 'Report'
# Runtime rules export only base/approved/dev-reload cases; import tests request the complete mutation matrix.
$export = @(& python -B (Join-Path $PSScriptRoot 'ExportDemoNativeFixtures.py') --cache (Join-Path (Get-LDProjectRoot) 'Artifacts/DemoContentFixtureCache') --profile $plan.fixture_profile)
if ($LASTEXITCODE -ne 0) { throw "Native Demo content fixtures failed to export: $($export -join ' ')" }
$export | Where-Object { $_ -notmatch '^FIXTURES=' } | Out-Host
$fixtureLine = @($export | Where-Object { $_ -match '^FIXTURES=' })
if ($fixtureLine.Count -ne 1) { throw "The fixture export named no single fixture directory: $($export -join ' ')" }
$fixturePath = $fixtureLine[0].Substring('FIXTURES='.Length)
$project = Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'
# The project enables ModelContextProtocol, so -DisablePlugins still mounts it and the project config auto-starts its server on
# 127.0.0.1:8000. A local MCP client reaching that port during automation logs an error that fails whichever test is running.
# AllToolsets is what loads GameFeatures, whose asset type DefaultGame.ini scans: without it the asset manager raises an
# ensure and sends a report on every start (about 3 s), so GameFeatures is enabled by name.
# The rule tests build their own worlds or load the map they read, so the editor starts on the engine's empty map
# instead of the editor startup map L_Demo.
$editorArgs = '"{0}" -unattended -nop4 -nosound -nullrhi -DisablePlugins=AllToolsets,ModelContextProtocol,Fab -DisablePython -EnablePlugins=GameFeatures -ini:Engine:[/Script/EngineSettings.GameMapsSettings]:EditorStartupMap=/Engine/Maps/Entry -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False -stdout -FullStdOutLogOutput -ExecCmds="Automation RunTests {1}" -TestExit="Automation Test Queue Empty" -ReportExportPath="{2}" -abslog="{3}" -LDDemoContentFixtures="{4}"' -f $project,$plan.filter,$reportPath,(Join-Path $output 'Automation.log'),$fixturePath
$process = Start-Process -FilePath (Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe') -ArgumentList $editorArgs -WindowStyle Hidden -PassThru
if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
    $process.Kill()
    throw "Automation timed out after $TimeoutSeconds seconds. Evidence: $output"
}
if ($process.ExitCode -ne 0) { throw "Automation process failed: $($process.ExitCode). Evidence: $output" }
$indexPath = Join-Path $reportPath 'index.json'
if (-not (Test-Path -LiteralPath $indexPath)) { throw "No automation report generated: $output" }
& python -B (Join-Path $PSScriptRoot 'CheckRuleReport.py') $indexPath @selection
if ($LASTEXITCODE -ne 0) { throw "Automation report failed the required rule-test set: $indexPath" }
if ($plan.partial) { Write-Host "Partial automation passed (not a gate). Evidence: $output" }
else { Write-Host "Automation passed. Evidence: $output" }
