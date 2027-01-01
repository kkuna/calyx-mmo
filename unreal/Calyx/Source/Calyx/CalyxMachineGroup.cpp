#include "CalyxMachineGroup.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "GameFramework/Actor.h"

namespace CalyxGroups
{
ECalGroupRole Role(ECalMachine Kind, int32 Holders, uint32 AliveMask, int32 Member)
{
	if (Kind == ECalMachine::Sower) return ECalGroupRole::Run;
	if (Kind != ECalMachine::Hound || Member < 0) return ECalGroupRole::Hold;
	const int32 Before = FMath::CountBits(AliveMask & ((1u << Member) - 1u));
	return Before < Holders ? ECalGroupRole::Hold : ECalGroupRole::Circle;
}

bool CirclePoint(const FVector& Target, const FVector& Holders, const FVector& Me, float RadiusCm, FVector& OutGoal)
{
	const FVector Front = (Holders - Target).GetSafeNormal2D(), Mine = (Me - Target).GetSafeNormal2D();
	if (Front.IsNearlyZero() || Mine.IsNearlyZero())
	{
		OutGoal = Target;
		return true;
	}
	const double At = Mine.Rotation().Yaw, Left = FMath::FindDeltaAngleDegrees(At, Front.Rotation().Yaw + 180.0);
	OutGoal = Target + FRotator(0, At + FMath::Clamp(Left, -55.0, 55.0), 0).Vector() * RadiusCm;
	return FMath::Abs(Left) <= 45.0;
}

FVector PartDirection(const FVector& Noise, const FVector& HerdCentre, const FVector& Me)
{
	const FVector Through = (HerdCentre - Noise).GetSafeNormal2D(), Away = (Me - Noise).GetSafeNormal2D();
	if (Through.IsNearlyZero() || Away.IsNearlyZero()) return Away;
	const double Side = Through.X * Away.Y - Through.Y * Away.X;
	return Through.RotateAngleAxis(Side < 0 ? -62.0 : 62.0, FVector::UpVector);
}

FVector2D Spot(const FVector2D& Centre, float YawDeg, float SpacingCm, int32 Count, int32 Member)
{
	if (Member <= 0) return Centre;
	const float Turn = Count <= 3 ? (Member == 1 ? 145.f : -145.f) : 360.f * (Member - 1) / (Count - 1);
	const float Rad = FMath::DegreesToRadians(YawDeg + Turn);
	return Centre + FVector2D(FMath::Cos(Rad), FMath::Sin(Rad)) * SpacingCm;
}
}

int32 FCalyxMachineGroup::IndexOf(const AActor& Actor) const
{
	return Members.IndexOfByPredicate([&Actor](const FMember& M) { return M.Actor.Get() == &Actor; });
}

uint32 FCalyxMachineGroup::AliveMask() const
{
	uint32 Mask = 0;
	for (int32 I = 0; I < Members.Num(); ++I)
		if (Members[I].Actor.IsValid() && !Members[I].Machine->IsDown()) Mask |= 1u << I;
	return Mask;
}

bool FCalyxMachineGroup::AnyFighting() const
{
	return Members.ContainsByPredicate([](const FMember& M) { return M.Actor.IsValid() && M.Machine->IsFighting(); });
}

FVector FCalyxMachineGroup::Centre(const FVector& Fallback, int32 HoldersOnly) const
{
	const uint32 Alive = AliveMask();
	FVector Sum = FVector::ZeroVector;
	int32 Count = 0;
	for (int32 I = 0; I < Members.Num(); ++I)
	{
		if (!(Alive & (1u << I)) || (HoldersOnly > 0 && CalyxGroups::Role(Kind, HoldersOnly, Alive, I) != ECalGroupRole::Hold)) continue;
		Sum += Members[I].Actor->GetActorLocation();
		++Count;
	}
	return Count ? Sum / Count : Fallback;
}

uint32 FCalyxMachineGroup::Raise(ACalyxCharacter* Target, const FVector& Place, bool bStampede)
{
	++Alarm.Serial;
	Alarm.Target = Target;
	Alarm.Place = Place;
	Alarm.bStampede = bStampede;
	UE_LOG(LogCalyx, Display, TEXT("Group[%s] alarm %u%s"), Id, Alarm.Serial, bStampede ? TEXT(" stampede") : TEXT(""));
	return Alarm.Serial;
}

bool FCalyxMachineGroup::TryWindup(double Now, float GapSec)
{
	if (Now < NextWindupAt) return false;
	NextWindupAt = Now + GapSec;
	return true;
}

bool FCalyxMachineGroup::TryRelease(double Now, float GapSec)
{
	if (Now < NextReleaseAt) return false;
	NextReleaseAt = Now + GapSec * 0.5;
	return true;
}
