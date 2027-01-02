// The solid side of the Emerald Reach. What stands where is decided in EmeraldReach.cpp; this only makes it solid.
#include "ReachTraversal.h"
#include "CalyxValley.h"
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
UStaticMesh* WalkMesh(const TCHAR* Name, const TCHAR* Folder = TEXT("Reach"))
{
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/%s/Collision/SM_Walk%s.SM_Walk%s"), Folder, Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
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

	const bool bAuthorityNav = ReachNavigation::IsAuthorityNavWorld(GetWorld());
	bool bAffectNav = bAuthorityNav;
	auto Place = [Root, &bAffectNav](UPrimitiveComponent* C, const FTransform& At, const bool bStep)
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
	auto MakeBox = [Owner, &Place](const TCHAR* Name, const FVector& Half, const FTransform& At, const bool bStep, const bool bCamera = true)
	{
		UBoxComponent* C = NewObject<UBoxComponent>(Owner, Name);
		C->InitBoxExtent(Half);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		if (!bCamera) C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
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

	// ---- the rest of the valley, in pieces 128 m wide
	int32 Tiles = 0, Lost = 0;
	const bool bValley = Valley::Map().Z && West > 0;
	for (int32 Y = 0; bValley && Y < Valley::TilesY; ++Y)
		for (int32 X = 0; X < Valley::TilesX; ++X)
		{
			if (!Valley::IsTileSolid(X, Y)) continue;
			const FString Name = FString::Printf(TEXT("Valley_%02d_%02d"), X, Y);
			if (UStaticMesh* Ground = WalkMesh(*Name, TEXT("Valley"))) { MakeMesh(*Name, Ground, FTransform::Identity, true); ++Tiles; }
			else ++Lost;
		}
	if (Lost) UE_LOG(LogCalyx, Error, TEXT("Reach traversal: %d pieces of the valley have no collision. Run scripts/valley_import.py."), Lost);

	// ---- the edge of the walkable valley. It stops Seekers, never arrows or the camera
	auto MakeWall = [Owner, &Place](const TCHAR* Name, const FVector& Half, const FTransform& At)
	{
		UBoxComponent* C = NewObject<UBoxComponent>(Owner, Name);
		C->InitBoxExtent(Half);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Place(C, At, false);
	};
	if (bValley)
	{
		// Straight lengths along the foot of the banks. Each overlaps the next, so a corner leaves no gap.
		const TArray<Valley::FWall>& Walls = Valley::Walls();
		for (int32 I = 0; I < Walls.Num(); ++I)
		{
			const FVector2D Mid = (Walls[I].A + Walls[I].B) * 0.5, Along = Walls[I].B - Walls[I].A;
			MakeWall(*FString::Printf(TEXT("ValleyWall%d"), I), FVector(Along.Size() * 0.5 + 40, 40, 4000),
				FTransform(FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)), 0), FVector(Mid, Valley::Ground(Mid))));
		}
	}
	else
	{
		// Without the valley's data only the first region is open, as it was before.
		// Forty-eight straight lengths. The western half stands at the far end of the valley, and the two that face straight
		// out to either side are drawn out into the flanks, so both rounded ends run into them without a seam.
		constexpr int32 Sides = 48, Quarter = Sides / 4;
		for (int32 I = 0; I < Sides; ++I)
		{
			const FRotator Turn(0, I * 360.f / Sides, 0);
			const bool bFlank = I == Quarter || I == 3 * Quarter;
			const FVector Middle(bFlank ? -West * 0.5f : I > Quarter && I < 3 * Quarter ? -West : 0.f, 0, 1000);
			MakeWall(*FString::Printf(TEXT("ReachRim%d"), I), FVector(40, Rim * FMath::Tan(PI / Sides) + 20 + (bFlank ? West * 0.5f : 0.f), 3000),
				FTransform(Turn, Middle + Turn.Vector() * (Rim + 40)));
		}
	}

	// ---- stones, trunks, masonry, ford and relay. Names follow the list's order, so a missing asset shifts nothing
	TMap<FString, UStaticMesh*> Hulls;
	const TArray<FReachSolid> Solids = ReachSolids();
	const bool bBare = !UE_BUILD_SHIPPING && FParse::Param(FCommandLine::Get(), TEXT("CalyxNoPlants"));
	int32 Missing = 0, Planted = 0, LeftOut = 0;
	for (int32 I = 0; I < Solids.Num(); ++I)
	{
		const FReachSolid& S = Solids[I];
		Planted += S.bPlanted;
		if (S.bPlanted && bBare) { ++LeftOut; continue; }
		// The saved navigation already goes round whatever stands far out, so the server need not keep its shape for that a second time.
		bAffectNav = bAuthorityNav && ReachNavigation::NeedsSolidAt(S.At.GetLocation());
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
		else MakeBox(*Name, S.Half, S.At, S.bStep, S.bCamera);
	}
	if (bValley)
	{
		UE_LOG(LogCalyx, Display, TEXT("Reach traversal: %d solid pieces, %d of them planted past the first region, %d pieces of valley ground, %d walls"), Solids.Num() - Missing - LeftOut, Planted - LeftOut, Tiles, Valley::Walls().Num());
	}
	else
	{
		UE_LOG(LogCalyx, Display, TEXT("Reach traversal: %d solid pieces inside a %.0f m rim, open %.0f m to the west"), Solids.Num() - Missing, Rim / 100, West / 100);
	}
	if (bAuthorityNav) ReachNavigation::EnsureBoundsVolume(GetWorld());
	if (Missing) UE_LOG(LogCalyx, Error, TEXT("Reach traversal: %d stones have no hull. Run scripts/traversal_import.py."), Missing);
}
