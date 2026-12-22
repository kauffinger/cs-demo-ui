<#
.SYNOPSIS
  M4 validation of one demo: plays segments of it in the CS2 test copy with the HUD logging every tick
  (testbench.ps1 -Csv), then checks the logs against the offline reference: compare_reference.py for the tick on
  screen, check_player_clock.py for the panel on the player's own tick (it must follow with -HistoryFile and
  '+cl_demo_predict','2'). The exit code is 1 when either fails.

  A segment is "tick:player": seek to that tick and spectate that controller entity index (the shot report's "slot").
  spec_player takes no names and doesn't switch to a dead player, so seek to a round start. The logs
  (<demo>-<tick>[-p<N>].*), the reference and the results (summary.json, report.txt, clock.txt) go to -OutDir. Steam
  must be running.

.EXAMPLE
  powershell -NoProfile -File tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\match -Segments 20000:1,60000:4
  powershell -NoProfile -Command "& tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\t3-off -Segments 20000:1 -GameArgs '+cl_demo_predict','0'"
  powershell -NoProfile -File tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\slow-0.1 -Segments 20000:1 -AfterSeek 'demo_timescale 0.1' -PlaySeconds 320
#>
param(
    [Parameter(Mandatory)] [string]$Demo,
    [Parameter(Mandatory)] [string]$OutDir,
    [Parameter(Mandatory)] [string[]]$Segments,
    [int]$PlaySeconds = 120,
    # Extra launch options for every segment, e.g. '+cl_demo_predict','0'.
    [string[]]$GameArgs = @(),
    # Console commands run after each segment's seek, e.g. 'demo_timescale 0.1'.
    [string]$AfterSeek = '',
    # The reference CSV. reference.exe writes it and <name>.shots/.hurts/.rounds.csv when one is missing.
    [string]$Reference = '',
    # Read every ground state as unknown (G5).
    [switch]$ForceGroundUnknown,
    # Schema fields to miss, e.g. 'CCSPlayerPawn::m_bIsScoped,m_weaponMode'.
    [string]$HideField = '',
    # Passed to testbench.ps1: a plugin build, the history file, the CS2 test copy.
    [string]$Dll = '',
    [string]$HistoryFile = '',
    [string]$GameRoot = '',
    # Also write <label>.drawn.csv, a row per frame.
    [switch]$DrawnLog,
    # More demo actions, objects with tick and cmd. In-process only. An action fires each time playback passes its
    # tick, so a seek back repeats it.
    [object[]]$MoreActions = @()
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
# powershell -File passes "20000:1,60000:4" as one string.
$Segments = @($Segments | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Demo = (Resolve-Path $Demo).Path
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$name = [IO.Path]::GetFileNameWithoutExtension($Demo)

if (-not $Reference) { $Reference = Join-Path $OutDir "$name.reference.csv" }
$base = [IO.Path]::ChangeExtension($Reference, $null).TrimEnd('.') -replace '\.reference$', ''
$shots, $hurts, $rounds, $userCommands = "$base.shots.csv", "$base.hurts.csv", "$base.rounds.csv", "$base.usercmds.csv"
if ($Reference, $shots, $hurts, $rounds, $userCommands | Where-Object { -not (Test-Path $_) }) {
    $tool = Join-Path $Repo 'out\reference\reference.exe'
    if (-not (Test-Path $tool)) { throw "Build the reference tool first: tools\build.ps1 -Ci builds $tool" }
    & $tool -demo $Demo -out $Reference -shots $shots -hurts $hurts -rounds $rounds -usercmds $userCommands
    if ($LASTEXITCODE) { throw "reference.exe failed for $Demo" }
}

# spec_player run with the seek comes before it lands, and the seek puts the camera back on the default player.
$specDelay = 16
$actions = @()
foreach ($segment in $Segments) {
    $tick, $player = $segment -split ':'
    if ($player) { $actions += [ordered]@{ tick = [int]$tick + $specDelay; cmd = "spec_player $player" } }
}
foreach ($a in $MoreActions) { $actions += [ordered]@{ tick = [int]$a.tick; cmd = [string]$a.cmd } }
$playDemo = $Demo
if ($actions.Count) {
    $json = ConvertTo-Json -Depth 4 -InputObject @([ordered]@{ actions = @($actions | Sort-Object { $_.tick }) })
    $playDemo = New-DemoLink $Demo (Join-Path $OutDir 'demo') $json
}

$logs = @()
foreach ($segment in $Segments) {
    $tick, $player = $segment -split ':'
    $commands = "demo_gototick $tick"
    if ($AfterSeek) { $commands += ";$AfterSeek" }
    $label = Join-Path $OutDir ("$name-$tick" + $(if ($player) { "-p$player" } else { '' }))

    # In-process, so -GameArgs stays an array.
    & (Join-Path $PSScriptRoot 'testbench.ps1') -Flavour hud -Runs 1 -Csv -PlaySeconds $PlaySeconds -Exec $commands `
        -GameArgs $GameArgs -Demo $playDemo -ForceGroundUnknown:$ForceGroundUnknown -Dll $Dll -HistoryFile $HistoryFile `
        -HideField $HideField -GameRoot $GameRoot -LogName $label -DrawnLog:$DrawnLog
    if ($LASTEXITCODE) { throw "segment ${segment}: the plugin didn't hook or the demo didn't play" }

    if (-not (Test-Path "$label.csv")) { throw "No HUD log for segment $segment" }
    $logs += "$label.csv"
}

$compare = @($Reference) + $logs + @('--shots', $shots, '--rounds', $rounds, '--hurts', $hurts, '--commands', $userCommands,
    '--json', (Join-Path $OutDir 'summary.json'))
if ($ForceGroundUnknown) { $compare += '--ground-hidden' }
& python -I (Join-Path $PSScriptRoot 'compare_reference.py') @compare | Write-Utf8Tee (Join-Path $OutDir 'report.txt')
$failed = $LASTEXITCODE -ne 0

$follows = $HistoryFile -and (($GameArgs -join ' ') -match '\+cl_demo_predict\s+2')
$clock = foreach ($log in $logs) {
    "== $([IO.Path]::GetFileName($log))"
    [string[]]$options = if (-not $follows) { '--may-not-follow' }
    & python -I (Join-Path $PSScriptRoot 'check_player_clock.py') $Reference $log $shots @options
    if ($LASTEXITCODE) { $failed = $true }
}
$clock | Write-Utf8Tee (Join-Path $OutDir 'clock.txt')
exit [int]$failed
