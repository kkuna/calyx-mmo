#include "SowerVisualComponent.h"
#include "Calyx.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "ReachTraversal.h"
#include "SowerMotion.h"

struct FSowerRig : SowerRig::Rig {};

namespace SowerParts
{
	// In the order of SowerRig::EPart. Springs, hooves and shanks are shared between legs.
	static const TCHAR* const PartMesh[] = {
		TEXT("Body"), TEXT("Drum"), TEXT("Neck1"), TEXT("Neck2"), TEXT("Head"), TEXT("EarL"), TEXT("EarR"), TEXT("Plow"), TEXT("Guard"), TEXT("Fuel"), TEXT("Spent"), TEXT("Boom"), TEXT("CombL"), TEXT("CombM"), TEXT("CombR"),
		TEXT("UpperFL"), TEXT("ShankF"), TEXT("Spring"), TEXT("Hoof"), TEXT("UpperFR"), TEXT("ShankF"), TEXT("Spring"), TEXT("Hoof"),
		TEXT("UpperRL"), TEXT("ShankR"), TEXT("Spring"), TEXT("Hoof"), TEXT("UpperRR"), TEXT("ShankR"), TEXT("Spring"), TEXT("Hoof"),
	};
	static_assert(UE_ARRAY_COUNT(PartMesh) == SowerRig::NumParts);

	static FVector ToVector(const SowerRig::V3& V) { return FVector(V.X, V.Y, V.Z); }
	static FTransform ToTransform(const SowerRig::Frame& F)
	{
		const double Stretch = SowerRig::Length(F.Z); // only the leaf springs are ever squeezed
		return FTransform(FMatrix(ToVector(F.X), ToVector(F.Y), ToVector(F.Z) / Stretch, FVector::ZeroVector).ToQuat(), ToVector(F.P), FVector(1, 1, Stretch));
	}
}

USowerVisualComponent::USowerVisualComponent() { PrimaryComponentTick.bCanEverTick = false; } // the owner calls Present

bool USowerVisualComponent::Build()
{
	if (Rig.IsValid()) return true;
	AActor* Owner = GetOwner();
	if (bTried || !Owner || !Owner->GetRootComponent() || !GetWorld() || !IsRegistered()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return false;

	int32 Missing = 0;
	auto Add = [&](const TCHAR* Name)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Sower/Meshes/SM_Sower%s.SM_Sower%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		Missing += Mesh ? 0 : 1;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		C->SetupAttachment(Owner->GetRootComponent());
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->CanCharacterStepUpOn = ECB_No;
		C->SetStaticMesh(Mesh);
		C->RegisterComponent();
		return C;
	};
	const float Own = Owner->GetUniqueID() % 64 * 0.61f; // no two animals, and no two parts, wear alike
	for (const TCHAR* Name : SowerParts::PartMesh)
	{
		Parts.Add(Add(Name));
		Parts.Last()->SetCustomPrimitiveDataFloat(4, Own + Parts.Num() * 0.37f);
	}
	Shown.Init(FVector4f(-1.f), Parts.Num());
	Seeds = Add(TEXT("Seeds"));
	Seeds->SetCastShadow(false);
	Seeds->SetCullDistance(5000.f);
	Seeds->SetVisibility(false);
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Sower: %d meshes missing under /Game/Hunt/Sower. Run scripts/sower_import.py."), Missing);
	Rig = MakeShared<FSowerRig>();
	return true;
}

void USowerVisualComponent::Present(float Dt, float Speed, float Alert, float Paw01, float Charge01, float Hurt01, float Down01, uint8 BrokenMask, float Turn, float ServerTime)
{
	const bool bFirst = !Rig.IsValid();
	if (!Build() || LastFrame == GFrameCounter) return;
	LastFrame = GFrameCounter;
	Waiting += FMath::Max(Dt, 0.f);

	// Far away, or behind the camera, a pose every few frames is enough. Members of a herd take turns.
	const FVector At = GetOwner()->GetActorLocation();
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (!bFirst && Viewer && Viewer->PlayerCameraManager)
	{
		const double Away = FVector::DistSquared(Viewer->PlayerCameraManager->GetCameraLocation(), At);
		const bool bSeen = Parts[SowerRig::Body]->WasRecentlyRendered(0.3f) || Rig->IsPlowLoose();
		const uint64 Every = Away > FMath::Square(9000.0) || (!bSeen && Away > FMath::Square(1500.0)) ? 4 : Away > FMath::Square(5000.0) ? 2 : 1;
		if ((GFrameCounter + GetUniqueID()) % Every && Waiting < 0.09f) return;
	}

	SowerRig::Input In;
	In.Dt = Waiting;
	In.At = { At.X, At.Y, At.Z };
	In.Yaw = FMath::DegreesToRadians(GetOwner()->GetActorRotation().Yaw);
	In.Speed = Speed; In.Alert = Alert; In.Paw = Paw01; In.Charge = Charge01; In.Hurt = Hurt01; In.Down = Down01;
	In.Turn = Turn; In.Time = ServerTime;
	In.bNoPlow = (BrokenMask & SowerBroken::Plow) != 0;
	In.bNoFuel = (BrokenMask & SowerBroken::Fuel) != 0;
	Waiting = 0.f;
	Rig->Update(In, [](double X, double Y) { return (double)ReachTraversal::SurfaceZ(FVector2D(X, Y)); });
	Apply();
}

void USowerVisualComponent::Apply()
{
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		UStaticMeshComponent* C = Parts[i];
		if (C->IsVisible() != Rig->bShown[i]) C->SetVisibility(Rig->bShown[i]);
		if (!Rig->bShown[i]) continue;
		C->SetWorldTransform(SowerParts::ToTransform(Rig->Part[i]));
		// Only the eyes redden before a charge, and the cartridge burns with a light of its own.
		const double Lamp = i == SowerRig::Fuel ? Rig->Cell : i == SowerRig::Spent ? Rig->Ember : Rig->Eyes;
		const FVector4f Look(Lamp, Lamp, i == SowerRig::Head ? Rig->Anger : 0.0, i == SowerRig::Plow && Rig->IsPlowLoose() ? 0.0 : Rig->Flash);
		if (Look.Equals(Shown[i], 0.004f)) continue;
		Shown[i] = Look;
		C->SetCustomPrimitiveDataVector4(0, FVector4(Look));
	}
	const bool bSow = Rig->Sow > 0.02;
	if (Seeds->IsVisible() != bSow) Seeds->SetVisibility(bSow);
	const FVector3f Fall(Rig->Sow, Rig->Pace, Rig->SeedDrop);
	if (!bSow || (FMath::Abs(Fall.X - ShownSeed.X) < 0.01f && FMath::Abs(Fall.Y - ShownSeed.Y) < 2.f && FMath::Abs(Fall.Z - ShownSeed.Z) < 1.f)) return;
	ShownSeed = Fall;
	Seeds->SetCustomPrimitiveDataVector3(0, FVector(Fall));
}

void USowerVisualComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UStaticMeshComponent* C : Parts) if (IsValid(C)) C->DestroyComponent();
	if (IsValid(Seeds)) Seeds->DestroyComponent();
	Parts.Reset();
	Shown.Reset();
	Seeds = nullptr;
	Rig.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
