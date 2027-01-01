// Puts the two people of Sunreach into a world that somebody is looking at. See people.md.
#include "SunreachPeople.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "SunreachVisitor.h"
#include "RoadCart.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void BuildSunreachPeople(ACalyxClearing* Clearing)
{
	UWorld* World = Clearing ? Clearing->GetWorld() : nullptr;
	if (!World || Clearing->IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender() || FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	const double Began = FPlatformTime::Seconds();
	int32 Made = 0;
	for (const bool bSmith : { true, false })
	{
		const FTransform Where(SunreachMechanicStand() + FVector(0, 0, 92));
		ASunreachVisitor* Who = World->SpawnActorDeferred<ASunreachVisitor>(ASunreachVisitor::StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Who) continue;
		Who->SetFlags(RF_Transient);
		Who->Become(bSmith, bSmith ? nullptr : Clearing->FindComponentByClass<URoadCartComponent>());
		Who->FinishSpawning(Where);
		++Made;
	}
	UE_LOG(LogCalyx, Display, TEXT("Sunreach people: %d of 2 in %.0f ms, mechanic at %s"), Made, (FPlatformTime::Seconds() - Began) * 1000, *SunreachMechanicStand().ToCompactString());
}
