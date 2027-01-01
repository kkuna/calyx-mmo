# Build settings only. Interactive and test sessions use scripts/local_runtime.py.
$Root = Split-Path $PSScriptRoot
$UE = if ($env:CALYX_UE) { $env:CALYX_UE } else { 'C:\Program Files\Epic Games\UE_5.9' }
$Project = "$Root\Calyx\Calyx.uproject"
New-Item -ItemType Directory -Force "$Root\cache" | Out-Null

function Assert-Closed {
    $runtime = [IO.Path]::GetFullPath("$Root\cache\local\Engine\Binaries\Win64")
    $live = @(Get-Process -Name 'UnrealEditor', 'UnrealEditor-Cmd' -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and [IO.Path]::GetDirectoryName($_.Path) -eq $runtime })
    if ($live) { throw 'The local Calyx trial is running. Wait until it has closed to rebuild.' }
}
