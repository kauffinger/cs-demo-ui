# Shared by the scripts in tools\ and tools\ingame\: where things are, the pinned versions, and everything that touches
# the CS2 test copy (a separate copy of CS2, by default cs2-test next to this checkout), Steam and the HUD's logs.
#
#   Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force      # tools\ingame\: '..\common.psm1'

$ErrorActionPreference = 'Stop'

# This checkout, and the folder around it with cs2-test, demos, m4 and baseline.
$Repo = Split-Path -Parent $PSScriptRoot
$Workspace = Split-Path -Parent $Repo

# Copies of names in the C++ sources, down to $LogLines; tools/test_names_in_sync.py checks them.
#
# hud-launcher's install (shared/gameinfo_session.h): the plugin folder under game\csgo, and the marker ending the
# gameinfo.gi line it adds.
$SessionFolder = 'cs_demo_ui'
$SessionMarker = '// cs-demo-ui session'
# Where hud-launcher keeps its session journals, under %LOCALAPPDATA% (launcher/src/main.cpp).
$JournalFolder = 'cs-demo-ui\sessions'

# The logs the plugin writes next to cs2.exe: csdm.log, and with HUD_CSV=1 the CSVs (hud_csv.cpp). Each has a suffix
# in a run's set of logs, <name>.csv, <name>.players.csv..., the names compare_reference.py looks for.
$HudLogs = [ordered]@{
    'hud-ticks.csv'   = '.csv'
    'hud-players.csv' = '.players.csv'
    'hud-frames.csv'  = '.frames.csv'
    'hud-undrawn.csv' = '.undrawn.csv'
    'hud-shots.csv'   = '.shots.csv'
    'hud-graph.csv'   = '.graph.csv'
    'hud-drawn.csv'   = '.drawn.csv'
    'csdm.log'        = '.log'
}

# Lines the scripts wait for or check, matched as regular expressions. The wording is the programs' own: the plugin's
# in csdm.log (plugin/cs2-server-plugin/main.cpp, hud_frame_hook.cpp, hud_gameinfo.cpp, shared/hud_contract.h), the
# launcher's on its console (launcher/src/main.cpp, session.cpp).
$LogLines = @{
    Hooked             = 'Hooked FrameStageNotify'
    FirstFrame         = 'First hooked frame'
    PlaybackStarted    = 'Demo playback started'
    SessionLineRemoved = 'Removed 1 cs-demo-ui line'
    CommandRan         = 'Executed queued command: '
    Swept              = 'Removing the HUD an earlier session left'
    GameinfoChanged    = 'differs from before the session'
    RecordingSaved     = 'Saved the startmovie recording'
}

# Throws unless hud-launcher.exe --version names the server.dll and hud-history.exe next to it, the only ones it accepts
# (launcher/src/main.cpp), and -Version as its version. Outputs what it printed.
function Assert-LauncherHashes([string]$Launcher, [string]$Version) {
    $Launcher = (Resolve-Path $Launcher).Path
    $reported = (& $Launcher --version) -join "`n"
    if ($LASTEXITCODE) { throw "$Launcher --version exited with $LASTEXITCODE" }
    if ($reported -notmatch "(?m)^cs-demo-ui $([regex]::Escape($Version))$") { throw "hud-launcher.exe reports '$reported', not version $Version" }
    foreach ($file in 'server.dll', 'hud-csgo.dll', 'hud-history.exe') {
        $hash = (Get-FileHash (Join-Path (Split-Path -Parent $Launcher) $file) -Algorithm SHA256).Hash.ToLower()
        if ($reported -notmatch "$([regex]::Escape($file)) with SHA-256 $hash") { throw "hud-launcher.exe doesn't accept the $file next to it" }
    }
    $reported
}

# cs-demo-ui.exe runs only the hud-launcher.exe next to it. It's a GUI exe: captured output makes PowerShell wait.
function Assert-WindowHash([string]$Window, [string]$Version) {
    $Window = (Resolve-Path $Window).Path
    $reported = (& $Window --version | Out-String).Trim()
    if ($LASTEXITCODE) { throw "$Window --version exited with $LASTEXITCODE" }
    if ($reported -notmatch "(?m)^cs-demo-ui $([regex]::Escape($Version))\r?$") { throw "cs-demo-ui.exe reports '$reported', not version $Version" }
    $hash = (Get-FileHash (Join-Path (Split-Path -Parent $Window) 'hud-launcher.exe') -Algorithm SHA256).Hash.ToLower()
    if ($reported -notmatch "hud-launcher\.exe with SHA-256 $hash") { throw "cs-demo-ui.exe doesn't run the hud-launcher.exe next to it" }
    $reported
}

# A value from tools\pins.txt ("name = value" lines).
function Get-Pin([string]$Name) {
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $PSScriptRoot 'pins.txt'))) {
        if ($line -match '^\s*([\w-]+)\s*=\s*(.*?)\s*$' -and $Matches[1] -eq $Name) { return $Matches[2] }
    }
    throw "no pin '$Name' in tools\pins.txt"
}

function Get-FullPath([string]$Path) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path) }

# Polls $Condition until it returns something true, for up to -Seconds. Returns that value, or $null on a timeout.
function Wait-Until([scriptblock]$Condition, [double]$Seconds, [int]$PollMilliseconds = 250) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ($true) {
        $value = & $Condition
        if ($value) { return $value }
        if ((Get-Date) -ge $deadline) { return $null }
        Start-Sleep -Milliseconds $PollMilliseconds
    }
}

# Asks each process to close through its main window, waits up to -Seconds, then kills what's left. CS2 closed this
# way writes the HUD's last CSV rows: hud_csv.cpp flushes them only every 32 rows. Returns the processes it killed.
function Stop-Gracefully([Diagnostics.Process[]]$Processes, [double]$Seconds = 30) {
    $Processes = @($Processes | Where-Object { $_ })
    foreach ($process in $Processes) { [void]$process.CloseMainWindow() }
    $deadline = (Get-Date).AddSeconds($Seconds)
    foreach ($process in $Processes) {
        $left = [Math]::Max(0, ($deadline - (Get-Date)).TotalMilliseconds)
        if ($process.WaitForExit([int]$left)) { continue }
        try { Stop-Process -Id $process.Id -Force -Confirm:$false } catch { if (-not $process.HasExited) { throw } }
        if (-not $process.WaitForExit(30000)) { throw "$($process.ProcessName) ($($process.Id)) still runs after a kill" }
        $process
    }
}

# Like Tee-Object, but the file is UTF-8 with LF line ends (PS 5.1's Tee-Object writes UTF-16).
function Write-Utf8Tee {
    param([Parameter(Mandatory)] [string]$Path, [switch]$Append, [Parameter(ValueFromPipeline)] $InputObject)
    begin {
        $writer = New-Object IO.StreamWriter((Get-FullPath $Path), [bool]$Append, (New-Object Text.UTF8Encoding($false)))
        $writer.NewLine = "`n"
        $writer.AutoFlush = $true
    }
    process {
        $writer.WriteLine([string]$InputObject)
        $InputObject
    }
    end { $writer.Dispose() }
}

# The CS2 test copy (default: cs2-test in the workspace) and the files the scripts use in it. Refuses Steam's own
# install.
function Get-TestCopy([string]$GameRoot = '') {
    if (-not $GameRoot) { $GameRoot = Join-Path $Workspace 'cs2-test' }
    $root = (Resolve-Path $GameRoot).Path.TrimEnd('\')
    if ($root -match '\\steamapps\\common\\') { throw "Refusing to touch Steam's own install: $root" }
    $bin = Join-Path $root 'game\bin\win64'
    $csgo = Join-Path $root 'game\csgo'
    [pscustomobject]@{
        Root     = $root
        Bin      = $bin
        Exe      = Join-Path $bin 'cs2.exe'
        Csgo     = $csgo
        Gameinfo = Join-Path $csgo 'gameinfo.gi'
        Log      = Join-Path $bin 'csdm.log'
        # The panel's settings, as CS Demo Manager's plugin keeps them; read when the plugin loads.
        Settings = Join-Path $csgo 'cfg\csdm_settings.json'
    }
}

# The test copy's running cs2.exe processes. Never the main install's.
function Get-TestCopyProcess($Copy) {
    Get-Process cs2 -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path.StartsWith("$($Copy.Root)\", [StringComparison]::OrdinalIgnoreCase) }
}

function Assert-NoCs2 {
    if (Get-Process cs2 -ErrorAction SilentlyContinue) { throw 'CS2 is already running (main install or test copy); close it first' }
}

# The plugin build testbench.ps1 installs: -Dll, else this checkout's out\plugin-<flavour>-Release\server.dll.
function Get-PluginDll([string]$Dll = '', [string]$Flavour = 'hud') {
    if ($Dll) { return (Get-FullPath $Dll) }
    Join-Path $Repo "out\plugin-$Flavour-Release\server.dll"
}

# A demo path as given, or relative to the workspace's demos folder.
function Resolve-Demo([string]$Demo) {
    if (Test-Path $Demo) { return (Resolve-Path $Demo).Path }
    $inDemos = Join-Path (Join-Path $Workspace 'demos') $Demo
    if (Test-Path $inDemos) { return (Resolve-Path $inDemos).Path }
    throw "demo not found: $Demo"
}

# A hard link of the demo in -Folder (a copy where a link can't be made, e.g. across drives), with -Actions as its
# actions file, <demo>.dem.json, which the plugin plays (sequences.cpp). The original demo never gets one. Without
# -Actions, a stale actions file is removed. Returns the path to play.
function New-DemoLink([string]$Demo, [string]$Folder, [string]$Actions = '') {
    New-Item -ItemType Directory -Force $Folder | Out-Null
    $linked = Join-Path (Resolve-Path $Folder).Path (Split-Path -Leaf $Demo)
    if (-not (Test-Path $linked)) {
        try { New-Item -ItemType HardLink -Path $linked -Target $Demo | Out-Null } catch { Copy-Item $Demo $linked }
    }
    if ($Actions) { [IO.File]::WriteAllText("$linked.json", $Actions) }
    elseif (Test-Path "$linked.json") { Remove-Item "$linked.json" -Confirm:$false }
    $linked
}

# Sets panel settings (an object of name = value, e.g. csdm_overlay_scale = 1.2) in the test copy's
# csdm_settings.json, keeping the others.
function Set-HudSettings($Copy, $Patch) {
    $json = if (Test-Path $Copy.Settings) { Get-Content $Copy.Settings -Raw | ConvertFrom-Json } else { [pscustomobject]@{} }
    foreach ($p in $Patch.PSObject.Properties) { $json | Add-Member -NotePropertyName $p.Name -NotePropertyValue $p.Value -Force }
    [IO.File]::WriteAllText($Copy.Settings, ($json | ConvertTo-Json -Depth 5), (New-Object Text.UTF8Encoding($false)))
}

function Remove-HudLogs($Copy) {
    foreach ($file in $HudLogs.Keys) { Remove-Item (Join-Path $Copy.Bin $file) -ErrorAction SilentlyContinue }
}

# Moves the plugin's logs out of the test copy: to <Prefix>.csv, <Prefix>.players.csv..., <Prefix>.log, or with
# -Folder under their own names into that folder.
function Move-HudLogs($Copy, [string]$Prefix = '', [string]$Folder = '') {
    foreach ($file in $HudLogs.Keys) {
        $source = Join-Path $Copy.Bin $file
        if (-not (Test-Path $source)) { continue }
        $target = if ($Folder) { Join-Path $Folder $file } else { $Prefix + $HudLogs[$file] }
        Move-Item $source $target -Force
    }
}

# Prints how the test copy's gameinfo.gi compares with the hash in <workspace>\baseline. Returns $false when it differs.
function Test-Gameinfo($Copy) {
    $hash = (Get-FileHash $Copy.Gameinfo).Hash
    $baseline = Join-Path $Workspace 'baseline\main-gameinfo.sha256.txt'
    if (-not (Test-Path $baseline)) {
        Write-Host "gameinfo.gi $($hash.Substring(0, 8)) (no baseline file)"
        return $true
    }
    $expected = (Select-String -Path $baseline -Pattern 'Hash\s*:\s*([0-9A-F]{64})').Matches[0].Groups[1].Value
    Write-Host "gameinfo.gi same as baseline: $($hash -eq $expected)"
    $hash -eq $expected
}

function Get-SteamPath {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if ($steam) { $steam } else { Join-Path ${env:ProgramFiles(x86)} 'Steam' }
}

# Starts Steam -silent when it isn't running and waits until it has an account signed in: Steam then names its own
# process and the account in HKCU\Software\Valve\Steam\ActiveProcess. Returns $true when it started Steam, so the
# caller can shut it down again.
# "[2026-12-14 06:57:10] [Logged On, 4, ...]": the last such line since $Since says logged on.
function Test-SteamLoggedOn([string]$Log, [datetime]$Since) {
    if (-not (Test-Path $Log)) { return $false }
    $last = Get-Content $Log -Tail 200 | Where-Object { $_ -match '^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)\] \[(Logged On|Logged Off|Logging On|Logging Off|Connected|Connecting)' } |
        Select-Object -Last 1
    if (-not $last) { return $false }
    $null = $last -match '^\[([^\]]+)\] \[([^,\]]+)'
    $Matches[2] -eq 'Logged On' -and [datetime]$Matches[1] -ge $Since
}

function Start-SteamIfNeeded {
    if (Get-Process steam -ErrorAction SilentlyContinue) { return $false }
    Start-Process -FilePath (Join-Path (Get-SteamPath) 'steam.exe') -ArgumentList '-silent'
    # Since Steam's update of 7 Dec 2026 ActiveUser can read 0 while signed in: its log then says so.
    $log = Join-Path (Get-SteamPath) 'logs\connection_log.txt'
    $started = (Get-Date).AddSeconds(-2)
    $signedIn = Wait-Until -Seconds 120 -PollMilliseconds 1000 {
        $active = Get-ItemProperty 'HKCU:\Software\Valve\Steam\ActiveProcess' -ErrorAction SilentlyContinue
        ($active.ActiveUser -and (Get-Process -Id $active.pid -ErrorAction SilentlyContinue).Name -eq 'steam') -or
            (Test-SteamLoggedOn $log $started)
    }
    if (-not $signedIn) { throw 'Steam started, but no account was signed in after 120 s' }
    Write-Host 'started Steam -silent'
    $true
}

# Returns once Steam has exited: a script run straight after would otherwise find Steam still running, not start it,
# and lose it while CS2 loads (two batches of 7 Nov 2026).
function Stop-Steam {
    Start-Process -FilePath (Join-Path (Get-SteamPath) 'steam.exe') -ArgumentList '-shutdown'
    $gone = Wait-Until -Seconds 90 -PollMilliseconds 1000 { -not (Get-Process steam -ErrorAction SilentlyContinue) }
    Write-Host "Steam shut down: $gone"
}

# "<path below $Dir> <SHA-256>" for every file in $Dir (only those that also exist in $Only, when given).
function Get-FolderHashes([string]$Dir, [string]$Only = '') {
    Get-ChildItem $Dir -Recurse -File |
        Where-Object { -not $Only -or (Test-Path (Join-Path $Only $_.FullName.Substring($Dir.Length))) } |
        ForEach-Object { "$($_.FullName.Substring($Dir.Length)) $((Get-FileHash $_.FullName).Hash)" }
}

# Backs up, restores or checks the Steam account's CS2 cfg folders (userdata\<id>\730\local\cfg) in -Store, byte for
# byte; one result per account. The test copy writes the account's cs2_machine_convars.vcfg within 30 s of starting,
# launch-option convars (+fps_max) and dev convars included, and the main install shares it. Files the game added
# since the backup are listed, not deleted.
function Sync-SteamCfg([ValidateSet('backup', 'restore', 'check')] [string]$Mode, [string]$Store) {
    New-Item -ItemType Directory -Force $Store | Out-Null
    $Store = (Resolve-Path $Store).Path
    $steam = Get-SteamPath
    $dirs = @(Get-ChildItem (Join-Path $steam 'userdata\*\730\local\cfg') -Directory)
    if (-not $dirs) { throw "no CS2 cfg folder under $steam\userdata" }
    foreach ($d in $dirs) {
        $id = $d.FullName.Split('\')[-4]
        $dst = Join-Path $Store $id
        $added = @()
        if ($Mode -eq 'backup') {
            New-Item -ItemType Directory -Force $dst | Out-Null
            Copy-Item "$($d.FullName)\*" $dst -Recurse -Force
        }
        if ($Mode -ne 'backup' -and -not (Test-Path $dst)) { throw "no backup for account $id in $Store" }
        if ($Mode -eq 'restore') {
            # The game writes the file when it exits.
            if (Get-Process cs2 -ErrorAction SilentlyContinue) { throw 'CS2 is running: close it before restoring' }
            $added = @(Get-ChildItem $d.FullName -Recurse -File |
                Where-Object { -not (Test-Path (Join-Path $dst $_.FullName.Substring($d.FullName.Length))) } |
                ForEach-Object { $_.FullName })
            Copy-Item "$dst\*" $d.FullName -Recurse -Force
        }
        $diff = Compare-Object @(Get-FolderHashes $dst) @(Get-FolderHashes $d.FullName $dst)
        [pscustomobject]@{
            Mode = $Mode; Account = $id; Files = @(Get-ChildItem $dst -Recurse -File).Count; Identical = -not $diff
            Diff = $diff; Added = $added
        }
    }
}

# Deletes a path; what it can't delete it prints to the host. On Ctrl+C, a finally stops at its first line of output or
# error, not at Write-Host.
function Remove-Quietly([string]$Path) {
    Remove-Item $Path -Recurse -Force -Confirm:$false -ErrorAction SilentlyContinue
    if (Test-Path $Path) { Write-Host "couldn't delete $Path" }
}

# Whether a Steam cfg store holds a backup: any file in it.
function Test-SteamCfgBackup([string]$Store) {
    [bool](Get-ChildItem $Store -Recurse -File -Force -ErrorAction SilentlyContinue | Select-Object -First 1)
}

# Sync-SteamCfg, printed as tools\ingame\steamcfg.ps1 prints it. True when the copies are identical. As testbench's
# store: a backup refuses a store that holds one, and a restore that worked deletes it, so a rerun can't overwrite a
# backup that wasn't put back. -Retry: the command a failed restore names.
function Invoke-SteamCfg([ValidateSet('backup', 'restore', 'check')] [string]$Mode, [string]$Store, [string]$Retry = '') {
    if (-not $Retry) { $Retry = "tools\ingame\steamcfg.ps1 -Mode restore -Store $Store" }
    if ($Mode -eq 'backup' -and (Test-SteamCfgBackup $Store)) {
        $made = (Get-Item $Store).LastWriteTime.ToString('d MMM yyyy HH:mm')
        throw "$Store holds a Steam cfg backup from $made. If the run that made it didn't finish or said STEAM CFG NOT " +
            "RESTORED, put it back: $Retry. If that run restored it, delete it (the tools before the refactor branch kept " +
            "every backup)."
    }
    try {
        $results = @(Sync-SteamCfg $Mode $Store)
    } catch {
        "Steam cfg ${Mode}: $_" | Out-Host
        $results = @()
    }
    $lines = foreach ($r in $results) {
        foreach ($file in $r.Added) { "added since the backup (left in place): $file" }
        "$($r.Mode) $($r.Account) : $($r.Files) files, identical=$($r.Identical)"
        if ($r.Diff) { $r.Diff | Format-Table -AutoSize | Out-String }
    }
    $lines | Out-Host
    $identical = $results.Count -gt 0 -and -not ($results | Where-Object { -not $_.Identical })
    if ($Mode -eq 'backup' -and -not $identical) {
        # The store held no file before: its account folders hold this failed copy only.
        foreach ($d in @(Get-ChildItem $Store -Directory -Force -ErrorAction SilentlyContinue)) {
            if ($d.Name -match '^\d+$') { Remove-Quietly $d.FullName }
        }
    } elseif ($Mode -eq 'restore' -and $identical) {
        foreach ($r in $results) { Remove-Quietly (Join-Path $Store $r.Account) }
        if (-not (Get-ChildItem $Store -Force -ErrorAction SilentlyContinue)) { Remove-Quietly $Store }
    } elseif ($Mode -eq 'restore') {
        "STEAM CFG NOT RESTORED: run $Retry" | Out-Host
    }
    $identical
}

Export-ModuleMember -Function * -Variable Repo, Workspace, SessionFolder, SessionMarker, JournalFolder, HudLogs, LogLines
