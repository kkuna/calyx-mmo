#include "ReachMachine.h"
#include "ReachMachineRig.h"

// This component supplies the same moving hit volumes on headless and rendered worlds.
// Its presentation layer is a client-only concern.
void AReachMachine::UpdateRig(float Dt)
{
	if (!Rig)
	{
		Rig = NewObject<UReachMachineRig>(this, TEXT("MachineRig"));
		Rig->SetNetAddressable();
		Rig->RegisterComponent();
	}
	Rig->Present(Kind(), Dt, GetVelocity().Size2D(), Alert01(), RigWindup01(), RigAttack01(),
		Hurt01(), IsDead() ? 1.f : 0.f, BrokenMask(), TurnRateDegPerSec(), static_cast<float>(SyncedServerTime()));
}

int32 AReachMachine::HitPart(const FHitResult& Hit) const
{
	return Rig ? Rig->HitPart(Hit) : INDEX_NONE;
}

FVector AReachMachine::TargetCenter() const
{
	return Rig ? Rig->TargetCenter() : GetActorLocation() + FVector(0, 0, 100);
}

FVector AReachMachine::PartCenter(int32 PartIndex) const
{
	return Rig ? Rig->PartCenter(PartIndex) : TargetCenter();
}
