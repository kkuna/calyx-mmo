#include "Calyx.h"
#include "CalyxTwoWindows.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogCalyx);

class FCalyxModule final : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FDefaultGameModuleImpl::StartupModule();
		CalyxTwoWindows::ApplyEarlyLimits();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FCalyxModule, Calyx, "Calyx");
