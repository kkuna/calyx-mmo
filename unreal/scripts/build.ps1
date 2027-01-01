# Waits for running checks to end and holds new ones off. Output stays in the project folder.
param(
    [string]$Target = 'CalyxEditor',
    [string]$Config = 'Development',
    [ValidateRange(1, 32)][int]$MaxJobs = 3
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"
$Python = Get-LocalPython
# A build of the editor that is killed leaves files no run may start against, so that is remembered until the next one.
$Slots = @("$PSScriptRoot\run_slots.py", 'alone', "build.ps1 $Target $Config")
if ($Target -eq 'CalyxEditor') { $Slots += '--builds-editor' }
& $Python @Slots -- "$UE\Engine\Build\BatchFiles\Build.bat" $Target Win64 $Config "-Project=$Root\Calyx\Calyx.uproject" -NoUBA -NoUBALocal -WaitMutex -NoHotReload "-MaxParallelActions=$MaxJobs" "-Log=$Root\cache\ubt-$Target.log"
exit $LASTEXITCODE
