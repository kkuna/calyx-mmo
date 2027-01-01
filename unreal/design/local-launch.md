# Private development launch

[Setup](../README.md#first-setup-on-a-development-pc) builds a small private copy of the editor runtime under the ignored `cache/local/` directory. The installed engine stays intact. This project uses no firewall changes or administrator actions to play locally.

## Why the runtime is separate

The installed 5.9 editor can start the TraceLog TCP control listener before game code runs. Disabling trace capture alone left that listener available in the first trial. [local_editor.py](../scripts/local_editor.py) builds the trace module from the local engine sources with TCP control disabled, checks that its exports match the installed module and stages it alongside the local editor executable. Normal resources still resolve from the installed engine. Rerun setup after engine or compiler changes.

## One game session at a time

[local_runtime.py](../scripts/local_runtime.py) owns the development process lock, editor arguments and exit cleanup. It starts each client and the optional local server on loopback. The launcher checks their sockets and stops its own run if it observes a listener outside loopback. The checks sample process state. They cannot establish that a shorter-lived listener never existed. Close the running game before any build, cook, import or second test.

- Use [Play Calyx](../../Play-Calyx.cmd) or [Play Together](../../Play-Together.cmd) for the local editor build.
- For asset work, use `python.exe scripts/local_runtime.py verify_content.py` or the appropriate import script from the Unreal project directory. Review the importer before running it as it can rewrite game assets.
- Use [package.ps1](../scripts/package.ps1) for a loose Windows Shipping client. The editor runtime stays out of the staged game. [check_package.py](../scripts/check_package.py) has its own startup and socket checks for that executable.

For separate machines and internet play, see the [hosting prerequisites](../../docs/07-platform-and-hosting.md).
