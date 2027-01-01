#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Controller.h"
#include "CalyxFightCheck.generated.h"

class UWorld;

/** Holds a scripted Seeker on the server. It has no player behind it, and only CalyxFightCheck makes one. */
UCLASS(NotPlaceable)
class ACalyxFightBot : public AController
{
	GENERATED_BODY()

public:
	ACalyxFightBot();
	virtual void PostInitializeComponents() override;
};

/**
 * How long a fight lasts and how much it hurts, run by scripts/check_fights.py. Editor builds only.
 * Scripted Seekers fight real machines on the server through the same weapons, stamina, cooldowns and dodges a player has,
 * many fights at once and faster than the clock.
 */
namespace CalyxFightCheck
{
#if WITH_EDITOR
	bool IsServerEnabled();
	void TickServer(UWorld* World, float Dt);
#else
	inline bool IsServerEnabled() { return false; }
	inline void TickServer(UWorld*, float) {}
#endif
}
