# Build, cook, stage, and verify a loose local Win64 Shipping client under cache/staged/Windows.
param(
    [ValidateSet('All', 'Build', 'Cook', 'Stage', 'Verify')]
    [string]$Phase = 'All'
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

$ShipExe = "$Root\Calyx\Binaries\Win64\Calyx-Win64-Shipping.exe"
$ShipTarget = "$Root\Calyx\Binaries\Win64\Calyx-Win64-Shipping.target"
$CookDir = "$Root\Calyx\Saved\Cooked\Windows"
$StageBase = "$Root\cache\staged"
$StageWin = "$StageBase\Windows"
$StagedExe = "$StageWin\Calyx\Binaries\Win64\Calyx-Win64-Shipping.exe"
$UatLogs = "$Root\cache\uat-logs"
$UatSaved = "$Root\cache\uat-engine-saved"
$RunUAT = "$UE\Engine\Build\BatchFiles\RunUAT.bat"

function Fail([string]$Message, [int]$Code = 1) {
    [Console]::Error.WriteLine($Message)
    exit $Code
}

function Assert-StagedClosed {
    $stagedBin = [IO.Path]::GetFullPath("$StageWin\Calyx\Binaries\Win64")
    $stagedBoot = [IO.Path]::GetFullPath("$StageWin\Calyx.exe")
    $live = @(Get-Process -Name 'Calyx-Win64-Shipping', 'Calyx' -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Path -and (
                [IO.Path]::GetDirectoryName($_.Path) -eq $stagedBin -or
                [IO.Path]::GetFullPath($_.Path) -eq $stagedBoot
            )
        })
    if ($live) {
        Fail "A staged Calyx client from $StageWin is running. Close it before continuing."
    }
}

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
        Fail 'Python 3.10+ with psutil was not found. Run scripts/setup.ps1 or activate your Python environment.'
    }
    & $python -c 'import sys, psutil; assert sys.version_info >= (3, 10)' | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Fail "Python interpreter $python does not meet Python 3.10+ with psutil."
    }
    return $python
}

$Python = $null
if ($Phase -in 'All', 'Cook', 'Verify') {
    $Python = Get-LocalPython
}

if ($Phase -in 'All', 'Build') {
    Assert-Closed
    if (-not (Test-Path -LiteralPath $Project)) { Fail "Missing project file: $Project" }
    if (-not (Test-Path -LiteralPath "$UE\Engine\Build\BatchFiles\Build.bat")) {
        Fail "Missing Unreal Build.bat under $UE. Check CALYX_UE."
    }
    Write-Host '=== Phase: Build (Calyx Win64 Shipping) ==='
    & "$PSScriptRoot\build.ps1" -Target Calyx -Config Shipping
    if ($LASTEXITCODE -ne 0) { Fail "Calyx Shipping build failed (exit $LASTEXITCODE)." $LASTEXITCODE }
    if (-not (Test-Path -LiteralPath $ShipExe) -or -not (Test-Path -LiteralPath $ShipTarget)) {
        Fail 'Shipping build completed without expected Calyx-Win64-Shipping.exe and .target receipt.'
    }
}

if ($Phase -in 'All', 'Cook') {
    Assert-Closed
    $localCmd = "$Root\cache\local\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
    if (-not (Test-Path -LiteralPath $localCmd)) {
        Fail 'Local editor runtime is not prepared. Run scripts/setup.ps1 (or scripts/local_editor.py) first.'
    }
    Write-Host '=== Phase: Cook (isolated single-process Win64 loose cook) ==='
    & $Python "$PSScriptRoot\cook_client.py"
    if ($LASTEXITCODE -ne 0) { Fail "Client cook failed (exit $LASTEXITCODE)." $LASTEXITCODE }
}

if ($Phase -in 'All', 'Stage') {
    Assert-Closed
    Assert-StagedClosed
    if (-not (Test-Path -LiteralPath $RunUAT)) {
        Fail "Missing RunUAT.bat under $UE. Check CALYX_UE."
    }
    foreach ($req in @(
        $ShipExe,
        $ShipTarget,
        "$CookDir\Calyx\AssetRegistry.bin",
        "$CookDir\Calyx\Content\Calyx\Clearing.umap"
    )) {
        if (-not (Test-Path -LiteralPath $req)) {
            Fail "Missing staging prerequisite: $req (run Build and Cook phases first)."
        }
    }

    New-Item -ItemType Directory -Force $StageBase, $UatLogs, $UatSaved | Out-Null
    Write-Host "=== Phase: Stage (loose Win64 Shipping -> $StageWin) ==="

    $prevLogFolder = $env:uebp_LogFolder
    $prevEngineSaved = $env:uebp_EngineSavedFolder
    $code = 1
    try {
        $env:uebp_LogFolder = $UatLogs
        $env:uebp_EngineSavedFolder = $UatSaved
        & $RunUAT BuildCookRun `
            "-project=$Project" `
            -platform=Win64 `
            -clientconfig=Shipping `
            -skipbuild `
            -skipcook `
            -stage `
            -skipiostore `
            -nodebuginfo `
            -nocompileuat `
            -noturnkeyvariables `
            -NoP4 `
            -unattended `
            -utf8output `
            "-stagingdirectory=$StageBase"
        $code = $LASTEXITCODE
    } finally {
        if ($null -eq $prevLogFolder) { Remove-Item Env:\uebp_LogFolder -ErrorAction SilentlyContinue } else { $env:uebp_LogFolder = $prevLogFolder }
        if ($null -eq $prevEngineSaved) { Remove-Item Env:\uebp_EngineSavedFolder -ErrorAction SilentlyContinue } else { $env:uebp_EngineSavedFolder = $prevEngineSaved }
    }

    if ($code -ne 0) { Fail "UAT Stage failed (exit $code). Check logs in $UatLogs." $code }
    if (-not (Test-Path -LiteralPath $StagedExe) -or -not (Test-Path -LiteralPath "$StageWin\Calyx\Content\Calyx\Clearing.umap")) {
        Fail "Staging completed without expected outputs under $StageWin."
    }
    Write-Host "Staged loose Shipping client: $StageWin"
}

if ($Phase -in 'All', 'Verify') {
    Assert-StagedClosed
    if (-not (Test-Path -LiteralPath $StagedExe)) {
        Fail "Missing staged executable: $StagedExe (run Stage phase first)."
    }
    Write-Host '=== Phase: Verify (offscreen Shipping capture + loopback check) ==='
    & $Python "$PSScriptRoot\check_package.py" --profiles
    if ($LASTEXITCODE -ne 0) { Fail "Staged package verification failed (exit $LASTEXITCODE)." $LASTEXITCODE }
}

exit 0
