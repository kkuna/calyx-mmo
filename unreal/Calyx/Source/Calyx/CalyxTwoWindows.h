#pragma once

#include "CoreMinimal.h"

namespace CalyxTwoWindows
{
	/** True only when -CalyxTwoWindows is opted in on a rendered (non-server, non-commandlet, non-nullrhi) process. */
	bool IsEnabled();

	/** Pure command-line check exposed for automation tests. */
	bool IsEnabledForCommandLine(const TCHAR* CmdLine, bool bDedicatedServer, bool bCommandlet);

	/**
	 * Applies temporary low scalability and tight pre-RHI / renderer memory caps for split-PC two-window runs.
	 * Safe to call repeatedly; runs once per process. Never persists to GameUserSettings.ini or Preferences.ini.
	 */
	void ApplyEarlyLimits();
}
