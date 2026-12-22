<#
.SYNOPSIS
  Builds the plugin, CS:GO plugin, history reader, launcher, its window and unit tests, and runs the tests.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1 [-Ci [-Parallel]] [-Clean] [-NoTests] [-Version <x.y.z>]
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1 -Upstream [-Clean]

  -Ci adds every CI check. -Parallel overlaps the plugin build with independent work on CI.
  -Clean rebuilds from nothing: use this to compare clean builds.
  -NoTests skips the unit tests.
  -Version: the launcher's version, x.y.z or x.y.z-suffix. Default "dev".
  -Upstream builds only the plugin as upstream CS Demo Manager does (HudMinimal=false), into
  out\plugin-upstream-Release.
#>
param(
    [switch]$Ci,
    [switch]$Parallel,
    [switch]$Clean,
    [switch]$NoTests,
    [string]$Version = '',
    [switch]$Upstream
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
$root = $Repo
Set-Location $root
if ($Parallel -and (-not $Ci -or $Version)) { throw '-Parallel requires -Ci without -Version' }
if ($Upstream -and ($Ci -or $Version)) { throw '-Upstream builds only the plugin: no -Ci or -Version with it' }
if ($Version -and $Version -notmatch '^\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?$') { throw "Version '$Version' isn't x.y.z or x.y.z-suffix" }
$env:GOTOOLCHAIN = Get-Pin go_toolchain
$env:GOFLAGS = '-mod=readonly'

$results = New-Object System.Collections.Generic.List[string]
$started = Get-Date
$binaries = if ($Upstream) { @('out\plugin-upstream-Release\server.dll') } else {
    @('out\plugin-hud-Release\server.dll', 'out\launcher-Release\hud-csgo.dll', 'out\launcher-Release\hud-history.exe',
      'out\launcher-Release\hud-launcher.exe', 'out\launcher-Release\cs-demo-ui.exe')
}
$buildInfo = Join-Path $root 'out\build-info.json'

function Summary {
    ''
    '===== SUMMARY ====='
    $results
    foreach ($binary in $binaries) {
        if (Test-Path $binary) { '{0}  {1}' -f (Get-FileHash $binary).Hash.Substring(0, 8), $binary }
    }
    if (-not $Upstream -and (Test-Path $buildInfo)) { (Get-Content $buildInfo -Raw | ConvertFrom-Json) | Format-List | Out-String }
    $total = 'total {0:N0} s' -f ((Get-Date) - $started).TotalSeconds
    $total
    if ($env:GITHUB_STEP_SUMMARY -and ($Parallel -or $Upstream)) {
        $lines = @('## Build timings', '', '```text') + @($results | Where-Object { $_ -match '^(PASS|CACHED) ' }) + @($total, '```', '')
        [IO.File]::AppendAllLines($env:GITHUB_STEP_SUMMARY, [string[]]$lines)
    }
}

function Step([string]$Name, [scriptblock]$Body) {
    "===== $Name"
    $start = Get-Date
    $global:LASTEXITCODE = 0
    try {
        & $Body
        if ($LASTEXITCODE) { throw "exit code $LASTEXITCODE" }
    } catch {
        $results.Add("FAIL  $Name : $_")
        Summary
        exit 1
    }
    $results.Add(('PASS  {0}  ({1:N0} s)' -f $Name, ((Get-Date) - $start).TotalSeconds))
}

# A partial restore is a miss. Local, clean and versioned builds always use MSBuild.
function Restored([string]$Name, [string]$Hit, [string[]]$Files) {
    if ($Clean -or -not ($Parallel -or $Upstream) -or $Hit -ne 'true') { return $false }
    foreach ($file in $Files) {
        if (-not (Test-Path -Path $file -PathType Leaf)) { return $false }
    }
    $results.Add("CACHED  $Name")
    return $true
}

# Without -products *, vswhere skips the Build Tools.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath | Select-Object -First 1
$msbuild = if ($vs) { Join-Path $vs 'MSBuild\Current\Bin\amd64\MSBuild.exe' }
if (-not $msbuild -or -not (Test-Path $msbuild)) { throw 'MSBuild not found (Visual Studio 2026 or its Build Tools)' }
$target = if ($Clean) { 'Rebuild' } else { 'Build' }
$configuration = @('-p:Configuration=Release', '-p:Platform=x64')

function Build([string]$Project, [string[]]$Properties = @()) {
    & $msbuild $Project "-t:$target" @configuration @Properties -m -v:minimal -nologo
}

$required = @('plugin\cs2-server-plugin\deps\s2sdk\public')
if (-not $Upstream) { $required += 'tests\deps\doctest\doctest\doctest.h', 'csgo-plugin\deps\hl2sdk\public' }
if ($required | Where-Object { -not (Test-Path $_) }) {
    # Not --recursive: nested checkouts hit Windows' path length limit, and the build needs none.
    Step 'submodules' {
        if ($Upstream) { git submodule update --init -- plugin }
        else { git submodule update --init }
    }
}

if ($Upstream) {
    if (-not (Restored 'plugin (upstream)' $env:CACHED_UPSTREAM @(
        'out/plugin-upstream-Release/server.dll', 'out/plugin-upstream-Release/server.pdb'))) {
        Step 'plugin (upstream)' { Build 'plugin\cs2-server-plugin.sln' '-p:HudMinimal=false' }
    }
    Summary
    exit 0
}

if ($Ci) {
    Step 'format C++' { python -I tools\format.py --check --install }
    Step 'gofmt' {
        $unformatted = gofmt -l tools\history tools\reference tools\shotreport tools\g2\match tools\csgo\probe
        if ($unformatted) { throw "run gofmt -w on: $unformatted" }
    }
}

function BuildCsgo {
    if (Restored 'CS:GO plugin' $env:CACHED_CSGO 'out/csgo-plugin-Release/hud-csgo.dll') { return }
    Step 'CS:GO plugin' {
        & $msbuild csgo-plugin\csgo-plugin.vcxproj "-t:$target" -p:Configuration=Release -p:Platform=Win32 -m -v:minimal -nologo
    }
}

function BuildHistory {
    if ($Ci) {
        Step 'history: go vet, go test' {
            Push-Location tools\history
            try { go vet .; if (-not $LASTEXITCODE) { go test . } } finally { Pop-Location }
        }
    }
    Step 'history reader' { & powershell -NoProfile -ExecutionPolicy Bypass -File tools\history\build.ps1 }
    if ($Ci) { Step 'history: Go modules = notices' { python -I tools\third_party.py go-check out\history\hud-history.exe } }
}

function CheckGoTools {
    Step 'reference parser' {
        Push-Location tools\reference
        try {
            go vet .
            if (-not $LASTEXITCODE) { go test . }
            if (-not $LASTEXITCODE) { go build -o ..\..\out\reference\reference.exe . }
        } finally { Pop-Location }
    }
    Step 'shot report' {
        Push-Location tools\shotreport
        try {
            go vet .
            if (-not $LASTEXITCODE) { go test . }
            if (-not $LASTEXITCODE) { go build -o ..\..\out\shotreport\shotreport.exe . }
        } finally { Pop-Location }
    }
}

function RunChecks {
    if (-not $NoTests) {
        if (-not (Restored 'unit tests: build' $env:CACHED_TESTS @(
            'out/tests-Release/hud_tests.exe', 'out/tests-Release/clang_rt.asan*_dynamic-x86_64.dll'))) {
            Step 'unit tests: build' { Build 'tests\tests.vcxproj' }
        }
        Step 'unit tests: run' { & out\tests-Release\hud_tests.exe }
    }

    if ($Ci) {
        if (-not (Restored 'panel preview' $env:CACHED_PREVIEW 'out/hud_preview-Release/hud_preview.exe')) {
            Step 'panel preview' { Build 'tools\hud_preview\hud_preview.vcxproj' }
        }
        Step 'Python tests' { python -I -m unittest discover -s tools -p 'test_*.py' }
    }
}

$solution = 'plugin\cs2-server-plugin.sln'
$pluginCached = Restored 'plugin' $env:CACHED_HUD @('out/plugin-hud-Release/server.dll', 'out/plugin-hud-Release/server.pdb')
function IndependentBuilds {
    BuildHistory
    # Finish Go checks before the plugin linker takes the CPUs.
    CheckGoTools
    RunChecks
    BuildCsgo
}

if ($Parallel -and -not $pluginCached) {
    # These projects have separate output folders. Only the launcher needs the finished DLLs and history reader.
    '===== plugin (parallel)'
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = $msbuild
    $start.Arguments = "$solution -t:$target $configuration -m -v:minimal -nologo"
    $start.WorkingDirectory = $root
    $start.UseShellExecute = $false
    $pluginStarted = Get-Date
    $plugin = [Diagnostics.Process]::Start($start)
    try {
        IndependentBuilds
    } finally {
        $plugin.WaitForExit()
    }
    if ($plugin.ExitCode -ne 0) {
        $results.Add("FAIL  plugin : exit code $($plugin.ExitCode)")
        Summary
        exit 1
    }
    $results.Add(('PASS  plugin  ({0:N0} s)' -f ($plugin.ExitTime - $pluginStarted).TotalSeconds))
} elseif ($pluginCached) {
    IndependentBuilds
} else {
    Step 'plugin' { Build $solution }
    BuildCsgo
    BuildHistory
}

Step 'launcher' {
    Build 'launcher\launcher.vcxproj' @(if ($Version) { "-p:HudVersion=$Version" })
    if (-not $LASTEXITCODE) { Assert-LauncherHashes out\launcher-Release\hud-launcher.exe $(if ($Version) { $Version } else { 'dev' }) }
}
Step 'window' {
    Build 'launcher\window\window.vcxproj' @(if ($Version) { "-p:HudVersion=$Version" })
    if (-not $LASTEXITCODE) { Assert-WindowHash out\launcher-Release\cs-demo-ui.exe $(if ($Version) { $Version } else { 'dev' }) }
}

if ($Ci) { Step 'launcher checks' { python -I tools\launcher_checks.py } }

Step 'build info' {
    $properties = (& $msbuild launcher\launcher.vcxproj @configuration -getProperty:VCToolsVersion `
            -getProperty:TargetPlatformVersion -nologo | Out-String | ConvertFrom-Json).Properties
    $go = (& go version out\history\hud-history.exe) -join ''
    if ($go -notmatch ': (go\S+)$') { throw "no Go version in: $go" }
    $info = [ordered]@{ msvc = $properties.VCToolsVersion; windowsSdk = $properties.TargetPlatformVersion; go = $Matches[1] }
    [IO.File]::WriteAllText($buildInfo, ($info | ConvertTo-Json) + "`n")
}

if ($Ci) {
    Step 'imports (no networking)' {
        $msvc = (Get-Content $buildInfo -Raw | ConvertFrom-Json).msvc
        $dumpbin = Join-Path $vs "VC\Tools\MSVC\$msvc\bin\Hostx64\x64\dumpbin.exe"
        foreach ($binary in $binaries) {
            $deps = & $dumpbin /nologo /dependents $binary
            if ($LASTEXITCODE) { throw "dumpbin exited with $LASTEXITCODE on $binary" }
            if ($deps -match '(?i)ws2_32|wsock32|winhttp|wininet|urlmon') { throw "$binary links a networking library" }
        }
    }
    Step 'no build folder in the binaries' {
        $latin1 = [Text.Encoding]::GetEncoding(28591)
        $paths = @($root, $latin1.GetString([Text.Encoding]::Unicode.GetBytes($root)))
        foreach ($binary in $binaries) {
            $text = $latin1.GetString([IO.File]::ReadAllBytes((Join-Path $root $binary)))
            foreach ($path in $paths) {
                if ($text.IndexOf($path, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw "$binary holds the build folder" }
            }
        }
    }
    Step 'THIRD-PARTY-NOTICES.md' { python -I tools\third_party.py notices --check }
}

if (-not $Parallel) {
    RunChecks
    if ($Ci) { CheckGoTools }
}
Summary
