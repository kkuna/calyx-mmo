# Build settings only. Interactive and test sessions use scripts/local_runtime.py.
$Root = Split-Path $PSScriptRoot
$UE = if ($env:CALYX_UE) { $env:CALYX_UE } else { 'C:\Program Files\Epic Games\UE_5.9' }
$Project = "$Root\Calyx\Calyx.uproject"
New-Item -ItemType Directory -Force "$Root\cache" | Out-Null

function Get-LocalPython {
    $python = $null
    $recorded = "$Root\cache\python-path.txt"
    if (Test-Path -LiteralPath $recorded) {
        $raw = Get-Content -LiteralPath $recorded -Raw
        $candidate = if ($raw) { $raw.Trim() } else { $null }
        if ($candidate -and (Test-Path -LiteralPath $candidate)) {
            $python = $candidate
        }
    }
    if (-not $python) {
        $cmd = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($cmd) { $python = $cmd.Source }
    }
    if (-not $python) {
        throw 'Python 3.10+ with psutil was not found. Run scripts/setup.ps1 or activate your Python environment.'
    }
    & $python -c 'import sys, psutil; assert sys.version_info >= (3, 10)' | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Python interpreter $python does not meet Python 3.10+ with psutil."
    }
    return $python
}

# Builds, cooks and packaging run while nothing else of ours uses Unreal. scripts/run_slots.py keeps the rules for
# PowerShell and Python alike: it waits for the running checks, lets no new one start, and then runs the command.
# A script that runs as part of such a job does not wait for it a second time.
function Test-RunsAlone([string]$Python) {
    if (-not $env:CALYX_TURN) { return $false }
    & $Python "$PSScriptRoot\run_slots.py" held | Out-Null
    return $LASTEXITCODE -eq 0
}
