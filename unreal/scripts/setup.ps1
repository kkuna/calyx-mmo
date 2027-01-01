# Prepare the local development launcher after a Git LFS checkout.
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"
Assert-Closed
$python = (Get-Command python.exe -CommandType Application | Select-Object -First 1).Source
& $python -c 'import sys, psutil; assert sys.version_info >= (3,10)'
if ($LASTEXITCODE -ne 0) { throw 'Use Python 3.10+ with psutil in the active environment.' }
& $python "$PSScriptRoot\restore_templates.py"
if ($LASTEXITCODE -ne 0) { throw 'Check the local Unreal template installation.' }
& "$PSScriptRoot\build.ps1"
if ($LASTEXITCODE -ne 0) { throw 'CalyxEditor build failed.' }
& $python "$PSScriptRoot\local_editor.py"
if ($LASTEXITCODE -ne 0) { throw 'Local editor staging failed.' }
& $python "$PSScriptRoot\local_runtime.py" verify_content.py
if ($LASTEXITCODE -ne 0) { throw 'Map or content verification failed.' }
[IO.File]::WriteAllText("$Root\cache\python-path.txt", $python, [Text.UTF8Encoding]::new($false))
Write-Host "Ready to play from $Root\Play-Calyx.cmd"
