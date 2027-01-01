# One build owner at a time. Output stays in the project folder.
param(
    [string]$Target = 'CalyxEditor',
    [string]$Config = 'Development',
    [ValidateRange(1, 32)][int]$MaxJobs = 3
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"
Assert-Closed
& "$UE\Engine\Build\BatchFiles\Build.bat" $Target Win64 $Config "-Project=$Root\Calyx\Calyx.uproject" -NoUBA -NoUBALocal -WaitMutex -NoHotReload "-MaxParallelActions=$MaxJobs" "-Log=$Root\cache\ubt-$Target.log"
exit $LASTEXITCODE
