// The solid side of the Emerald Reach. What stands where is decided in EmeraldReach.cpp; this only makes it solid.
#include "ReachTraversal.h"
#include "ReachNavigation.h"
#include "WestReach.h"
#include "Calyx.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif

namespace
{
UStaticMesh* WalkMesh(const TCHAR* Name)
{
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Reach/Collision/SM_Walk%s.SM_Walk%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (Mesh) // an uncooked build may still be preparing the mesh, and a component has no collision until that is done
	{
		UStaticMesh* Wanted[] = { Mesh };
		FStaticMeshCompilingManager::Get().FinishCompilation(Wanted);
	}
#endif
	return Mesh;
}
}

UReachTraversalComponent::UReachTraversalComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
}

void UReachTraversalComponent::InitializeComponent()
{
	Super::InitializeComponent();
	AActor* Owner = GetOwner();
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	if (!Root || !GetWorld() || !GetWorld()->IsGameWorld()) return;

	const bool bAffectNav = ReachNavigation::IsAuthorityNavWorld(GetWorld());
	auto Place = [Root, bAffectNav](UPrimitiveComponent* C, const FTransform& At, const bool bStep)
	{
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Static);
		C->CanCharacterStepUpOn = bStep ? ECB_Yes : ECB_No;
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(bAffectNav);
		C->SetHiddenInGame(true);
		C->SetCastShadow(false);
		C->SetupAttachment(Root);
		C->SetRelativeTransform(At);
		C->RegisterComponent();
	};
	auto MakeMesh = [Owner, &Place](const TCHAR* Name, UStaticMesh* Mesh, const FTransform& At, const bool bStep)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, Name);
		C->SetStaticMesh(Mesh);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		Place(C, At, bStep);
	};
	auto MakeBox = [Owner, &Place](const TCHAR* Name, const FVector& Half, const FTransform& At, const bool bStep)
	{
		UBoxComponent* C = NewObject<UBoxComponent>(Owner, Name);
		C->InitBoxExtent(Half);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		Place(C, At, bStep);
	};

	// ---- the ground: the same triangles as the visible meadow, creek bed and slopes
	float Rim = ReachTraversal::Rim, West = WestReach::Extension;
	if (UStaticMesh* Ground = WalkMesh(TEXT("Ground"))) MakeMesh(TEXT("ReachGround"), Ground, FTransform::Identity, true);
	else
	{
		// without the asset there is only the flat hunting ground, so keep everyone on it
		UE_LOG(LogCalyx, Error, TEXT("Reach traversal: SM_WalkGround is missing. Run scripts/traversal_import.py. Falling back to the hunting ground."));
		MakeBox(TEXT("ReachGround"), FVector(3000, 3000, 50), FTransform(FVector(0, 0, -50)), true);
		Rim = 2080.f;
		West = 0.f;
	}

	// ---- the edge of the walkable valley. It stops Seekers, never arrows or the camera
	// Forty-eight straight lengths. The western half stands at the far end of the valley, and the two that face straight
	// out to either side are drawn out into the flanks, so both rounded ends run into them without a seam.
	constexpr int32 Sides = 48, Quarter = Sides / 4;
	for (int32 I = 0; I < Sides; ++I)
	{
		const FRotator Turn(0, I * 360.f / Sides, 0);
		const bool bFlank = I == Quarter || I == 3 * Quarter;
		const FVector Middle(bFlank ? -West * 0.5f : I > Quarter && I < 3 * Quarter ? -West : 0.f, 0, 1000);
		UBoxComponent* C = NewObject<UBoxComponent>(Owner, *FString::Printf(TEXT("ReachRim%d"), I));
		C->InitBoxExtent(FVector(40, Rim * FMath::Tan(PI / Sides) + 20 + (bFlank ? West * 0.5f : 0.f), 3000));
		C->SetCollisionProfileName(TEXT("BlockAll"));
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Place(C, FTransform(Turn, Middle + Turn.Vector() * (Rim + 40)), false);
	}

	// ---- stones, trunks, masonry, ford and relay. Names follow the list's order, so a missing asset shifts nothing
	TMap<FString, UStaticMesh*> Hulls;
	const TArray<FReachSolid> Solids = ReachSolids();
	int32 Missing = 0;
	for (int32 I = 0; I < Solids.Num(); ++I)
	{
		const FReachSolid& S = Solids[I];
		const FString Name = FString::Printf(TEXT("ReachSolid%d"), I);
		if (S.Shape == EReachShape::Hull)
		{
			UStaticMesh** Known = Hulls.Find(S.Hull);
			UStaticMesh* Mesh = Known ? *Known : Hulls.Add(S.Hull, WalkMesh(S.Hull));
			if (Mesh) MakeMesh(*Name, Mesh, S.At, S.bStep);
			else ++Missing;
		}
		else if (S.Shape == EReachShape::Trunk)
		{
			UCapsuleComponent* C = NewObject<UCapsuleComponent>(Owner, *Name);
			C->InitCapsuleSize((float)S.Half.X, (float)S.Half.Z);
			C->SetCollisionProfileName(TEXT("BlockAll"));
			if (!S.bCamera) C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			Place(C, S.At, S.bStep);
		}
		else MakeBox(*Name, S.Half, S.At, S.bStep);
	}
	UE_LOG(LogCalyx, Display, TEXT("Reach traversal: %d solid pieces inside a %.0f m rim, open %.0f m to the west"), Solids.Num() - Missing, Rim / 100, West / 100);
	if (bAffectNav) ReachNavigation::EnsureBoundsVolume(GetWorld());
	if (Missing) UE_LOG(LogCalyx, Error, TEXT("Reach traversal: %d stones have no hull. Run scripts/traversal_import.py."), Missing);
}
