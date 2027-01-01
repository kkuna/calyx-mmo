#pragma once

#include "CoreMinimal.h"

class ACalyxController;

/** Checks of the machines that live in the valley, run by scripts/check_population.py. Editor builds only. */
namespace CalyxPopulationCheck
{
#if WITH_EDITOR
/** -CalyxServerCost: the server logs its own work per tick and its memory, and how many machines are awake. */
void TickCost(UWorld* World);

/** -CalyxPopulationCheck on the server moves two Seekers through the valley and reads what the machines do. */
bool IsServerEnabled();
void TickServer(UWorld* World);

/** -CalyxPopulationRole=1 or 2 on a client reports what it is sent and turns the view to it. 0 in ordinary play. */
int32 ClientRole();
void TickClient(ACalyxController& PC);

/** The HUD drew this machine's level. */
void NotePlate(const AActor* Machine, int32 Gap);
#else
inline void NotePlate(const AActor*, int32) {}
#endif
}
