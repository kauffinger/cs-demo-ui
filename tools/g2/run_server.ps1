<#
.SYNOPSIS
  Runs the TEST COPY of CS2 as a local dedicated server with bots, logging the game's inaccuracy for every shot while
  GOTV records a demo, then restores the copy.

.DESCRIPTION
  Output in -OutDir: stdout.txt (with the FireBullets lines), console.log, the demo, g2shim.log, commands.txt.
#>
param(
    [int]$Seconds = 300,
    [string]$Map = 'de_dust2',
    [string]$GameType = '0',
    [string]$GameMode = '0',
    [string]$ConfigName = 'gamemode_casual_server.cfg',
    # RCON commands once the server is up, separated by ';'. 'wait N' pauses N seconds; -Seconds counts from the last.
    # One string: powershell -File doesn't pass arrays.
    [string]$Commands = '',
    [Parameter(Mandatory = $true)][string]$OutDir
)
$ErrorActionPreference = 'Stop'

$repo = Split-Path (Split-Path $PSScriptRoot)
$game = Join-Path (Split-Path $repo) 'cs2-test\game'
$csgo = Join-Path $game 'csgo'
$exe = Join-Path $game 'bin\win64\cs2.exe'
$gameinfo = Join-Path $csgo 'gameinfo.gi'
$shimFolder = Join-Path $csgo 'g2shim'
$config = Join-Path $csgo "cfg\$ConfigName"
$shim = Join-Path $repo 'out\g2shim\server.dll'
$rcon = Join-Path $PSScriptRoot 'rcon.py'
$baseline = '22811F39D7C6BB1FDD76745E5B226D30EE6902C017EB2772A560BCE9984F0830'

function SteamConfigHashes {
    Get-ChildItem 'C:\Program Files (x86)\Steam\userdata\*\730\local\cfg\*' -File |
        ForEach-Object { "$($_.FullName) $((Get-FileHash $_.FullName).Hash)" }
}

if (Get-Process cs2 -ErrorAction SilentlyContinue) { throw 'CS2 is running' }
if (-not (Test-Path $shim)) { throw "Build the shim first: tools\g2\shim\build.cmd" }
if ((Get-FileHash $gameinfo).Hash -ne $baseline) { throw 'gameinfo.gi in the test copy is not the baseline' }
if ((Test-Path $shimFolder) -or (Test-Path $config) -or (Test-Path "$gameinfo.backup")) { throw 'Leftovers from a previous run' }

New-Item -ItemType Directory -Force $OutDir | Out-Null
$steamBefore = SteamConfigHashes
$hadReplays = Test-Path (Join-Path $csgo 'replays')
$log = Join-Path $csgo 'console.log'
Remove-Item $log -ErrorAction SilentlyContinue

try {
    New-Item -ItemType Directory -Force (Join-Path $shimFolder 'bin') | Out-Null
    Copy-Item $shim (Join-Path $shimFolder 'bin\server.dll')
    Copy-Item (Join-Path $PSScriptRoot 'server.cfg') $config
    Copy-Item $gameinfo "$gameinfo.backup"
    $raw = [IO.File]::ReadAllText($gameinfo)
    $m = [regex]::Match($raw, '(?m)^([ \t]*)Game\tcsgo\r?$')
    if (-not $m.Success) { throw 'Game csgo line not found in gameinfo.gi' }
    [IO.File]::WriteAllText($gameinfo, $raw.Insert($m.Index, "$($m.Groups[1].Value)Game`tcsgo/g2shim`r`n"), (New-Object Text.UTF8Encoding($false)))

    $arguments = @('-dedicated', '-insecure', '-console', '-condebug', '-usercon', '-ip', '127.0.0.1',
        '+sv_lan', '1', '+sv_hibernate_when_empty', '0', '+game_type', $GameType, '+game_mode', $GameMode,
        '+tv_enable', '1', '+tv_autorecord', '1', '+tv_delay', '0', '+map', $Map)
    $p = Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -ArgumentList $arguments -PassThru `
        -RedirectStandardOutput (Join-Path $OutDir 'stdout.txt') -RedirectStandardError (Join-Path $OutDir 'stderr.txt')
    "server pid $($p.Id)"

    # PS 5.1 turns redirected stderr into errors that 'Stop' throws.
    $ErrorActionPreference = 'Continue'
    $up = $false
    for ($i = 0; $i -lt 60 -and -not $up; $i++) {
        Start-Sleep -Seconds 1
        & python -I $rcon g2local status *> $null
        $up = $LASTEXITCODE -eq 0
    }
    if (-not $up) { throw 'The server did not answer RCON within a minute' }
    $start = Get-Date
    foreach ($c in ($Commands -split ';' | Where-Object { $_.Trim() })) {
        $c = $c.Trim()
        if ($c -match '^wait (\d+)$') { Start-Sleep -Seconds ([int]$Matches[1]); continue }
        & python -I $rcon g2local $c | Out-Null
        "{0,6:N1} s  {1}" -f ((Get-Date) - $start).TotalSeconds, $c | Add-Content (Join-Path $OutDir 'commands.txt')
    }

    $end = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $end -and -not $p.HasExited) { Start-Sleep -Seconds 2 }
    if (-not $p.HasExited) {
        & python -I $rcon g2local tv_stoprecord | Out-Null
        Start-Sleep -Seconds 3
        & python -I $rcon g2local quit 2>$null | Out-Null
        if (-not $p.WaitForExit(30000)) { Stop-Process -Id $p.Id -Force -Confirm:$false }
    }
} finally {
    Get-Process cs2 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$game*" } |
        Stop-Process -Force -Confirm:$false -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 2
    if (Test-Path "$gameinfo.backup") {
        Copy-Item "$gameinfo.backup" $gameinfo -Force
        Remove-Item "$gameinfo.backup" -Force -Confirm:$false
    }
    # CS2 writes into the first Game search path: the shim's folder during the run.
    Get-ChildItem (Join-Path $shimFolder 'bin') -Filter 'g2shim*.log' -ErrorAction SilentlyContinue | Copy-Item -Destination $OutDir
    foreach ($root in @($shimFolder, $csgo)) {
        $l = Join-Path $root 'console.log'
        if (Test-Path $l) { Move-Item $l (Join-Path $OutDir 'console.log') -Force }
        $replays = Join-Path $root 'replays'
        if (Test-Path $replays) { Get-ChildItem $replays -Filter '*.dem' | Move-Item -Destination $OutDir -Force }
    }
    if (Test-Path $shimFolder) {
        # Not the pipeline: after Ctrl+C, writing to it ends the finally.
        Write-Host "left in the shim folder: $((Get-ChildItem $shimFolder -Recurse -File | ForEach-Object { $_.FullName.Substring($shimFolder.Length) }) -join ', ')"
        Remove-Item $shimFolder -Recurse -Force -Confirm:$false
    }
    if (Test-Path $config) { Remove-Item $config -Force -Confirm:$false }
    $replays = Join-Path $csgo 'replays'
    if (-not $hadReplays -and (Test-Path $replays) -and -not (Get-ChildItem $replays)) { Remove-Item $replays -Confirm:$false }

    $clean = ((Get-FileHash $gameinfo).Hash -eq $baseline) -and -not (Test-Path $shimFolder) -and -not (Test-Path $config)
    Write-Host $(if ($clean) { 'test copy restored' } else { 'TEST COPY NOT RESTORED' })
    $steamChanges = Compare-Object $steamBefore (SteamConfigHashes)
    if ($steamChanges) { Write-Host 'STEAM CFG CHANGED:'; $steamChanges | Out-Host } else { Write-Host 'steam cfg unchanged' }
}
