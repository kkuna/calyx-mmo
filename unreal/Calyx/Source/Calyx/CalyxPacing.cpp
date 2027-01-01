#include "CalyxPacing.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxWeaponData.h"
#include "Calyx.h"
#include "Engine/World.h"
#include "EngineUtils.h"

/** Lets the override hand its rules to the component each client owns. */
struct FCalyxPacingAccess
{
	static void Send(ACalyxCharacter& Hunter, const FCalPacing& Rules)
	{
		if (!Hunter.Combat || Hunter.Combat->Pacing == Rules) return;
		Hunter.Combat->Pacing = Rules;
		Hunter.ForceNetUpdate();
	}
};

namespace
{
// Unset means the file's rules. Static initialisation order rules out a copy of them here.
TOptional<FCalPacing> GOverride;
TWeakObjectPtr<const UWorld> GOverrideWorld;

/** An override must not outlive the map it was set on. */
void WatchWorld()
{
	static bool bWatching = false;
	if (bWatching) return;
	bWatching = true;
	FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld* World, bool, bool)
	{
		if (!GOverride.IsSet() || (GOverrideWorld.IsValid() && GOverrideWorld.Get() != World)) return;
		if (!World || !World->IsGameWorld()) return;
		GOverride.Reset();
		GOverrideWorld.Reset();
	});
}

float Within(float Value, float Low, float High, float Otherwise)
{
	return FMath::IsFinite(Value) ? FMath::Clamp(Value, Low, High) : Otherwise;
}
}

bool FCalPacing::operator==(const FCalPacing& Other) const
{
	return FCalPacing::StaticStruct()->CompareScriptStruct(this, &Other, PPF_None);
}

namespace CalyxPacing
{
const FCalPacing& Defaults()
{
	return CalyxWeapons::Pacing();
}

const FCalPacing& Get()
{
	return GOverride.IsSet() ? GOverride.GetValue() : Defaults();
}

FCalPacing Checked(const FCalPacing& Rules)
{
	const FCalPacing& File = Defaults();
	FCalPacing Out;
	Out.AttackTimeScale = Within(Rules.AttackTimeScale, .25f, 4.f, File.AttackTimeScale);
	Out.SharedCooldownSec = Within(Rules.SharedCooldownSec, 0.f, 10.f, File.SharedCooldownSec);
	Out.KeptPressSec = Within(Rules.KeptPressSec, 0.f, 1.f, File.KeptPressSec);
	Out.FullDrawSec = Within(Rules.FullDrawSec, .1f, 5.f, File.FullDrawSec);
	Out.FullDrawAt = Within(Rules.FullDrawAt, .1f, 1.f, File.FullDrawAt);
	Out.SnapDrawAt = Within(Rules.SnapDrawAt, .05f, Out.FullDrawAt, FMath::Min(File.SnapDrawAt, Out.FullDrawAt));
	Out.SteadyDrawTimeScale = Within(Rules.SteadyDrawTimeScale, .25f, 1.f, File.SteadyDrawTimeScale);
	Out.SteadyWeakScale = Within(Rules.SteadyWeakScale, 1.f, 4.f, File.SteadyWeakScale);
	// Never above walking speed: the server trusts a client that claims to be slower than it thinks.
	Out.MeleeMoveShare = Within(Rules.MeleeMoveShare, 0.f, 1.f, File.MeleeMoveShare);
	Out.CastMoveShare = Within(Rules.CastMoveShare, 0.f, 1.f, File.CastMoveShare);
	Out.DrawnMoveShare = Within(Rules.DrawnMoveShare, 0.f, 1.f, File.DrawnMoveShare);
	Out.ChargingMoveShare = Within(Rules.ChargingMoveShare, 0.f, 1.f, File.ChargingMoveShare);
	Out.HealBeamMoveShare = Within(Rules.HealBeamMoveShare, 0.f, 1.f, File.HealBeamMoveShare);
	Out.MeleeStepCm = Within(Rules.MeleeStepCm, 0.f, 200.f, File.MeleeStepCm);
	Out.MeleeStepSpeedCmPerSec = Within(Rules.MeleeStepSpeedCmPerSec, 50.f, 550.f, File.MeleeStepSpeedCmPerSec);
	Out.HeavyHitShare = Within(Rules.HeavyHitShare, .01f, 10.f, File.HeavyHitShare);
	return Out;
}

void SetLocal(const FCalPacing& Rules)
{
	const FCalPacing Next = Checked(Rules);
	if (Next == Defaults())
	{
		GOverride.Reset();
		GOverrideWorld.Reset();
		return;
	}
	WatchWorld();
	GOverride = Next;
}

bool ServerOverride(UWorld& World, const FCalPacing& Rules)
{
	check(IsInGameThread());
	if (World.GetNetMode() == NM_Client) return false;
	SetLocal(Rules);
	GOverrideWorld = &World;
	const FCalPacing Now = Get();
	for (TActorIterator<ACalyxCharacter> It(&World); It; ++It) FCalyxPacingAccess::Send(**It, Now);
	UE_LOG(LogCalyx, Display, TEXT("Combat pacing %s: attack time x%.2f, shared cooldown %.2f s, full draw %.2f s"),
		Now == Defaults() ? TEXT("back to the weapon file") : TEXT("overridden"), Now.AttackTimeScale, Now.SharedCooldownSec, Now.FullDrawSec);
	return true;
}

bool ServerClearOverride(UWorld& World)
{
	return ServerOverride(World, Defaults());
}

float MoveShare(ECalMoveClass Class)
{
	const FCalPacing& Rules = Get();
	switch (Class)
	{
	// The step drives itself at its own speed; this is what is left if it cannot.
	case ECalMoveClass::Step:
	case ECalMoveClass::Melee: return Rules.MeleeMoveShare;
	case ECalMoveClass::Cast: return Rules.CastMoveShare;
	case ECalMoveClass::Drawn: return Rules.DrawnMoveShare;
	case ECalMoveClass::Charging: return Rules.ChargingMoveShare;
	case ECalMoveClass::HealBeam: return Rules.HealBeamMoveShare;
	case ECalMoveClass::Spin: return CalyxWeapons::Maul().Whirlwind.MoveSpeedMultiplier;
	default: return 1.f;
	}
}
}
