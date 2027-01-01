#include "BullRig.h"
#include "BellowBull.h"
#include "BullPose.h"
#include "BullVisualComponent.h"
#include "HuntTelegraph.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Misc/App.h"

static_assert(Bull::LeftValve == BellowBullRules::LeftValvePart && Bull::RightValve == BellowBullRules::RightValvePart
	&& Bull::Throat == BellowBullRules::ThroatPart && Bull::BodyPart == INDEX_NONE && BellowBullRules::PartCount == 3);
static_assert(BellowBullRules::LeftValveBit == 1 && BellowBullRules::RightValveBit == 2); // as Bull::FInput::Broken counts them

namespace
{
FVector ToVector(const Bull::V3& V) { return FVector(V.X, V.Y, V.Z); }
}

UBullRig::UBullRig() { PrimaryComponentTick.bCanEverTick = false; } // the owner calls Present

bool UBullRig::Build()
{
	if (Poser.IsValid()) return true;
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->GetRootComponent() || !GetWorld() || !IsRegistered()) return false;
	Poser = MakeShared<Bull::FPoser>();

	Shapes.Reserve(Bull::NumShapes);
	for (int32 I = 0; I < Bull::NumShapes; ++I)
	{
		const Bull::FSpec& Spec = Bull::Specs[I];
		const FName Name(TEXT("BullHit"), I + 1); // the same on every machine
		UShapeComponent* C;
		if (Spec.Form == Bull::EForm::Box) { UBoxComponent* Box = NewObject<UBoxComponent>(Owner, Name, RF_Transient); Box->InitBoxExtent(ToVector(Spec.Half)); C = Box; }
		else if (Spec.Form == Bull::EForm::Capsule) { UCapsuleComponent* Rod = NewObject<UCapsuleComponent>(Owner, Name, RF_Transient); Rod->InitCapsuleSize(Spec.Half.X, Spec.Half.Z); C = Rod; }
		else { USphereComponent* Ball = NewObject<USphereComponent>(Owner, Name, RF_Transient); Ball->InitSphereRadius(Spec.Half.X); C = Ball; }
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionObjectType(ECC_WorldDynamic);
		C->SetCollisionResponseToAllChannels(ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision); // until it is in place
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->CanCharacterStepUpOn = ECB_No;
		C->SetupAttachment(Owner->GetRootComponent());
		C->RegisterComponent();
		Shapes.Add(C);
	}

	// The body is there on a server too, because the pose asks it for the ground. It loads and builds nothing until it is presented.
	Visual = NewObject<UBullVisualComponent>(Owner, TEXT("BullVisual"), RF_Transient);
	Visual->RegisterComponent();
	bDrawn = !IsNetMode(NM_DedicatedServer) && FApp::CanEverRender();
	if (!bDrawn) return true;
	Tell = NewObject<UHuntTelegraph>(Owner, TEXT("BullTell"), RF_Transient);
	Tell->RegisterComponent();
	return true;
}

Bull::FInput UBullRig::InputOf(const ABellowBull& Animal)
{
	Bull::FInput In;
	In.Speed = Animal.GetVelocity().Size2D();
	In.Turn = Animal.TurnRateDegPerSec();
	In.Time = Animal.SyncedServerTime();
	In.Alert = Animal.Alert01();
	In.Charge = Animal.Charge01();
	// The pose has nothing of its own for the gold ring. Below one half a charge only fills the chambers. Above that the head
	// swings round to aim a sweep, which would be the wrong warning.
	if (Animal.Phase() == EBellowBullPhase::Pressure) In.Charge = 0.5 * Animal.Pressure01();
	In.Vent = Animal.Vent01();
	In.Brace = Animal.Brace01();
	In.Rush = Animal.Rush01();
	In.Heave = Animal.Heave01();
	In.Smash = Animal.Smash01();
	In.Hurt = Animal.Hurt01();
	In.Stagger = Animal.Stagger01();
	In.Down = Animal.Down01();
	In.Broken = Animal.BrokenMask() & BellowBullRules::BothValvesMask;
	In.bCold = Animal.IsColdVapor();
	return In;
}

bool UBullRig::IsSolid(const ABellowBull& Animal, int32 Part) { return !Animal.IsDead() && !Animal.IsPartBroken(Part); }

void UBullRig::Pose(const Bull::FInput& In, float Dt)
{
	// The drawn body eases by the same springs on the same ground, and only adds steps and jolts.
	Poser->Update(In, FMath::Clamp(Dt, 0.f, 0.2f), &UBullVisualComponent::Ground, Visual.Get());
	const Bull::FVolumes V = Poser->Volumes();
	Core = ToVector(V.Centre);
	for (int32 I = 0; I < Bull::NumSides; ++I) Centre[I] = ToVector(V.Valve[I].Centre);
	Centre[Bull::Throat] = ToVector(V.ThroatAt);
	for (int32 I = 0; I < Shapes.Num(); ++I)
	{
		const Bull::Frame& F = V.At[I];
		Shapes[I]->SetRelativeLocationAndRotation(ToVector(F.P), FMatrix(ToVector(F.X), ToVector(F.Y), ToVector(F.Z), FVector::ZeroVector).ToQuat());
	}
}

void UBullRig::Present(float Dt)
{
	const ABellowBull* Animal = Cast<ABellowBull>(GetOwner());
	if (!Animal || !Build()) return;
	const bool bFresh = !bPosed || Life != Animal->Epoch(); // a new life stands at home at once, rather than rising from where it fell
	const bool bMoves = bFresh || Dt > 0;
	Bull::FInput In;
	if (bMoves)
	{
		In = InputOf(*Animal);
		if (bFresh)
		{
			Poser->Reset();
			Visual->ResetPose();
		}
		Pose(In, Dt);
		bPosed = true;
		Life = Animal->Epoch();
	}
	for (int32 I = 0; I < Shapes.Num(); ++I)
	{
		const ECollisionEnabled::Type Want = IsSolid(*Animal, Bull::Specs[I].Part) ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision;
		if (Shapes[I]->GetCollisionEnabled() != Want) Shapes[I]->SetCollisionEnabled(Want);
	}
	if (!bMoves) return;
	if (!bDrawn) return;
	Visual->Present(Dt, In);
	Warn(*Animal);
}

/** Draws exactly the ground that the cast can hit, from the geometry that was locked and replicated when it began. */
void UBullRig::Warn(const ABellowBull& Animal)
{
	using namespace BellowBullRules;
	const FVector Origin = Animal.CastOrigin(), Ahead = Animal.CastDir();
	const float Yaw = Ahead.Rotation().Yaw;
	// Progress starts again when a windup turns into its strike. The ground stays full until the strike is over.
	const bool bStriking = Animal.Phase() == EBellowBullPhase::Vent || Animal.Phase() == EBellowBullPhase::Rush;
	const float Progress = bStriking ? 1.f : Animal.CastProgress01();
	switch (Animal.ActiveTelegraph())
	{
	case EBellowBullTelegraph::Cone:
		if (Animal.Vent01() < VentActiveEnd01) Tell->ShowSector(Origin, Yaw, Animal.CastArcFromDeg(), Animal.CastArcToDeg(), Animal.CastLength(), Progress);
		else Tell->Hide(); // the last of the breath hurts nobody
		break;
	case EBellowBullTelegraph::Line: // it hits with its whole body, which reaches past both ends of the run
		Tell->ShowLane(Origin - Ahead * RushBodyBackPadCm, Yaw, RushBodyBackPadCm + Animal.CastLength() + RushBodyFrontPadCm, Animal.CastRadius(), Progress);
		break;
	case EBellowBullTelegraph::Circle: Tell->ShowCircle(Origin, Animal.CastRadius(), Progress); break;
	case EBellowBullTelegraph::GoldRing: Tell->ShowShared(Origin, Animal.CastRadius(), Progress); break;
	default: Tell->Hide(); break;
	}
}

int32 UBullRig::HitPart(const FHitResult& Hit) const
{
	const ABellowBull* Animal = Cast<ABellowBull>(GetOwner());
	const UPrimitiveComponent* Struck = Hit.GetComponent();
	if (!Animal || !Struck) return INDEX_NONE;
	for (int32 I = 0; I < Shapes.Num(); ++I)
		if (Shapes[I] == Struck) return IsSolid(*Animal, Bull::Specs[I].Part) ? Bull::Specs[I].Part : INDEX_NONE;
	return INDEX_NONE;
}

FVector UBullRig::ToWorld(const FVector& Local) const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorTransform().TransformPositionNoScale(Local) : Local;
}

FVector UBullRig::TargetCenter() const { return ToWorld(Core); }

FVector UBullRig::PartCenter(int32 PartIndex) const
{
	return bPosed && PartIndex >= 0 && PartIndex < BellowBullRules::PartCount ? ToWorld(Centre[PartIndex]) : TargetCenter();
}

void UBullRig::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UShapeComponent* C : Shapes) if (IsValid(C)) C->DestroyComponent();
	if (IsValid(Visual)) Visual->DestroyComponent();
	if (IsValid(Tell)) Tell->DestroyComponent();
	Shapes.Reset();
	Visual = nullptr;
	Tell = nullptr;
	Poser.Reset();
	bPosed = bDrawn = false;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

// ---------------------------------------------------------------- the bull's side of it

void ABellowBull::UpdateRig(float Dt)
{
	if (!Rig)
	{
		Rig = NewObject<UBullRig>(this, TEXT("BullRig"));
		Rig->SetNetAddressable();
		Rig->RegisterComponent();
	}
	Rig->Present(Dt);
}

int32 ABellowBull::HitPart(const FHitResult& Hit) const { return Rig ? Rig->HitPart(Hit) : INDEX_NONE; }

FVector ABellowBull::TargetCenter() const
{
	return Rig ? Rig->TargetCenter() : GetActorTransform().TransformPositionNoScale(UBullRig::RestingCenter());
}

FVector ABellowBull::PartCenter(int32 Part) const { return Rig ? Rig->PartCenter(Part) : TargetCenter(); }
