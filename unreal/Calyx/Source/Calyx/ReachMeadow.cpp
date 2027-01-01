// Draws the meadow in squares round the camera. Where plants grow is in EmeraldReach.cpp and ReachPlanting.inl. See design/planting.md.
#include "ReachMeadow.h"
#include "Calyx.h"
#include "Async/ParallelFor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
constexpr double DrawnTo = 6500, KeptTo = 8200;  // cm to the nearest corner. Grass fades out before 64 m, so a square arrives unseen
constexpr double FrameBudget = 0.0008, LateBudget = 0.005; // seconds. Late is after fast travel, when the ground underfoot is still bare

double Gap(const FIntPoint& Tile, const FVector2D& P)
{
	const double Size = ReachMeadow::TileSize(), X = Tile.X * Size, Y = Tile.Y * Size;
	return FVector2D(FMath::Max3(X - P.X, P.X - X - Size, 0.0), FMath::Max3(Y - P.Y, P.Y - Y - Size, 0.0)).Size();
}

/** The player's foliage quality. Epic and High plant everything, Medium half, and Low three plants in ten, so no place goes back to bare ground. */
float WantedDensity()
{
	static const IConsoleVariable* Scale = IConsoleManager::Get().FindConsoleVariable(TEXT("foliage.DensityScale"));
	return Scale ? FMath::Clamp(Scale->GetFloat() * 1.25f, 0.3f, 1.f) : 1.f;
}
}

UReachMeadowComponent::UReachMeadowComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork; // after the camera has moved
}

void UReachMeadowComponent::OnRegister()
{
	Super::OnRegister();
	if (Kept.IsEmpty() && GetWorld() && GetWorld()->IsGameWorld()) for (UStaticMesh* Mesh : ReachMeadow::Meshes()) Kept.Add(Mesh);
}

void UReachMeadowComponent::Clear(FTile& Tile)
{
	for (const auto& Part : Tile.Parts)
		if (UHierarchicalInstancedStaticMeshComponent* C = Part.Value.Get()) { C->ClearInstances(); Spare.FindOrAdd(Part.Key).Add(C); }
	Tile.Parts.Reset();
}

bool UReachMeadowComponent::Place(FTile& Tile, const double Until)
{
	const TArray<ReachMeadow::FGroup>& Groups = Tile.Work.GetResult();
	while (Tile.Placed < Groups.Num())
	{
		const ReachMeadow::FGroup& G = Groups[Tile.Placed++];
		UHierarchicalInstancedStaticMeshComponent* C = nullptr;
		if (TArray<TWeakObjectPtr<UHierarchicalInstancedStaticMeshComponent>>* Free = Spare.Find(G.Look)) while (!C && Free->Num()) C = Free->Pop(EAllowShrinking::No).Get();
		if (!C) C = ReachMeadow::Make(*GetOwner(), G.Look);
		if (C) { C->AddInstances(G.At, false); Tile.Parts.Emplace(G.Look, C); }
		if (FPlatformTime::Seconds() > Until) break;
	}
	if (Tile.Placed < Groups.Num()) return false;
	Tile.bDone = true;
	Tile.Work = {};
	return true;
}

void UReachMeadowComponent::TickComponent(const float Dt, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!GetOwner() || !PC || !PC->PlayerCameraManager || (!bStarted && !PC->GetPawn())) return;
	const FVector2D Eye(PC->PlayerCameraManager->GetCameraLocation());

	if (const float Wanted = WantedDensity(); Wanted != Density)
	{
		Density = Wanted;
		for (auto& Tile : Tiles) Clear(Tile.Value);
		Tiles.Reset();
	}
	for (auto It = Tiles.CreateIterator(); It; ++It) if (Gap(It.Key(), Eye) > KeptTo) { Clear(It.Value()); It.RemoveCurrent(); }

	const double Size = ReachMeadow::TileSize();
	TArray<FIntPoint> New;
	for (int32 Y = FMath::FloorToInt32((Eye.Y - DrawnTo) / Size); Y <= FMath::FloorToInt32((Eye.Y + DrawnTo) / Size); ++Y)
		for (int32 X = FMath::FloorToInt32((Eye.X - DrawnTo) / Size); X <= FMath::FloorToInt32((Eye.X + DrawnTo) / Size); ++X)
			if (const FIntPoint At(X, Y); Gap(At, Eye) < DrawnTo && !Tiles.Contains(At)) New.Add(At);
	New.Sort([&Eye](const FIntPoint& A, const FIntPoint& B) { return Gap(A, Eye) < Gap(B, Eye); });
	for (const FIntPoint& At : New)
		Tiles.Add(At).Work = UE::Tasks::Launch(UE_SOURCE_LOCATION, [At, Full = Density] { return ReachMeadow::Plant(At, Full); });

	// The very first time everything is placed at once, behind the loading screen.
	const double Now = FPlatformTime::Seconds();
	bool bLate = false;
	TArray<TPair<double, FIntPoint>> Open;
	for (const auto& Tile : Tiles) if (!Tile.Value.bDone) { const double D = Gap(Tile.Key, Eye); Open.Emplace(D, Tile.Key); bLate |= D < 2500; }
	Open.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	const double Until = bStarted ? Now + (bLate ? LateBudget : FrameBudget) : MAX_dbl;
	for (const auto& Next : Open)
	{
		FTile& Tile = Tiles[Next.Value];
		if (!bStarted) Tile.Work.Wait();
		else if (!Tile.Work.IsCompleted()) continue;
		if (!Place(Tile, Until) || FPlatformTime::Seconds() > Until) break;
	}
	if (!bStarted)
	{
		bStarted = true;
		int32 Plants = 0, Parts = 0;
		for (const auto& Tile : Tiles) for (const auto& Part : Tile.Value.Parts) { ++Parts; if (Part.Value.IsValid()) Plants += Part.Value->GetInstanceCount(); }
		UE_LOG(LogCalyx, Display, TEXT("Reach meadow: %d plants in %d squares and %d groups, placed in %.0f ms"), Plants, Tiles.Num(), Parts, (FPlatformTime::Seconds() - Now) * 1000);
	}
}
