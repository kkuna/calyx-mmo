# One build owner at a time. Output stays in the project folder.
param([string]$Target = 'CalyxEditor', [string]$Config = 'Development')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"
Assert-Closed
& "$UE\Engine\Build\BatchFiles\Build.bat" $Target Win64 $Config "-Project=$Root\Calyx\Calyx.uproject" -NoUBA -NoUBALocal -WaitMutex -NoHotReload -MaxParallelActions=3 "-Log=$Root\cache\ubt-$Target.log"
exit $LASTEXITCODE
