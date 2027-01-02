// Puts the Broken Overpass and the Aqueduct Gate where scripts/landmarks_build.py says. Meshes come from scripts/landmarks_import.py.
#include "CalyxLandmarks.h"
#include "Calyx.h"
#include "CalyxValley.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ReachTraversal.h"

namespace
{
struct FPiece { int32 Mesh; float X, Y, Z, Pitch, Yaw, Roll, SX, SY, SZ; };
struct FBlock { EReachShape Shape; float X, Y, Z, Pitch, Yaw, Roll, HX, HY, HZ; bool bStep, bCamera; }; // a hull's last three numbers are its scale
#include "LandmarkTable.inl"

struct FLandmark { const TCHAR* Name; FVector Spot; TConstArrayView<FPiece> Pieces; TConstArrayView<FBlock> Blocks; };
const FLandmark All[] = { { TEXT("Overpass"), OverpassSpot, OverpassPieces, OverpassBlocks }, { TEXT("Gate"), GateSpot, GatePieces, GateBlocks } };

/** X along the landmark, Y to the right of it, Z up from the ground at its spot. */
FTransform Frame(const FLandmark& L)
{
	const FVector2D At(L.Spot);
	return FTransform(FRotator(0, L.Spot.Z, 0), FVector(At, Valley::Ground(At)));
}

/** Plants that are ordinary meshes. None casts a shadow but the saplings, and there are five of those. */
struct FPlant { const TCHAR* Name; int32 Cull, Wind; bool bShadow; TConstArrayView<const TCHAR*> Finer; };
const TCHAR* const Blades[] = { TEXT("SM_MeadowBladeA"), TEXT("SM_MeadowBladeB") };
const TCHAR* const Seeds[] = { TEXT("SM_MeadowSeedA"), TEXT("SM_MeadowSeedB"), TEXT("SM_MeadowSeedC") };
const FPlant Plants[] = { // distances in cm, as for the same plants in EmeraldReach.cpp
	{ TEXT("SM_ReachGrassA"), 6400, 4000, false, Blades }, { TEXT("SM_ReachGrassSeed"), 6400, 4000, false, Seeds }, { TEXT("SM_ReachGrassShort"), 3600, 2500, false, {} },
	{ TEXT("SM_ReachClover"), 3200, 2000, false, {} }, { TEXT("SM_ReachFern"), 5600, 3000, false, {} }, { TEXT("SM_ReachBush"), 11000, 3000, false, {} },
	{ TEXT("SM_ReachIvyHang"), 0, 2500, false, {} }, { TEXT("SM_ReachIvyWall"), 0, 2500, false, {} },
	{ TEXT("SM_ReachOakA"), 0, 4500, true, {} }, { TEXT("SM_ReachOakB"), 0, 4500, true, {} }, { TEXT("SM_ReachPineA"), 0, 4500, true, {} }, { TEXT("SM_ReachPineB"), 0, 4500, true, {} },
};

template <class T> T* Load(const TCHAR* Folder, const TCHAR* Name)
{
	return LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/Hunt/%s/%s.%s"), Folder, Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
}

FTransform Landmarks::Frame(const bool bGate) { return ::Frame(All[bGate]); }

void Landmarks::AppendSolids(TArray<FReachSolid>& Out)
{
	if (!Valley::Map().Z) return;
	for (const FLandmark& L : All)
	{
		const FTransform Place = ::Frame(L);
		for (const FBlock& B : L.Blocks)
		{
			FReachSolid& S = Out.AddDefaulted_GetRef();
			const FVector Size(B.HX, B.HY, B.HZ);
			const bool bHull = B.Shape == EReachShape::Hull;
			S.Shape = B.Shape;
			S.At = FTransform(FRotator(B.Pitch, B.Yaw, B.Roll), FVector(B.X, B.Y, B.Z), bHull ? Size : FVector::OneVector) * Place;
			if (bHull) S.Hull = TEXT("Rubble"); else S.Half = Size;
			S.bStep = B.bStep;
			S.bCamera = B.bCamera;
		}
	}
}

void Landmarks::Build(AActor* Owner)
{
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	if (!Root || !Valley::Map().Z) return;
	UMaterialInterface* GateStone = Load<UMaterialInterface>(TEXT("Landmarks/Materials"), TEXT("M_LandmarkGateStone"));
	int32 Drawn = 0, Missing = !GateStone;
	auto Draw = [&](UStaticMesh* Mesh, const TArray<FTransform>& Places, const FPlant* Plant, UMaterialInterface* Skin)
	{
		if (!Mesh) { ++Missing; return; }
		if (Places.IsEmpty()) return;
		// Nanite sorts out its own distances. Ordinary plants need the tree of a hierarchical component for theirs
		UInstancedStaticMeshComponent* C = Plant ? NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner) : NewObject<UInstancedStaticMeshComponent>(Owner);
		const bool bShadow = Plant ? Plant->bShadow : Mesh->HasValidNaniteData(); // the rags over the road move, and cast none
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(Mesh);
		if (Skin) C->SetMaterial(0, Skin);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(bShadow);
		if (!bShadow) C->SetAffectDistanceFieldLighting(false);
		if (Plant)
		{
			if (Plant->Cull) C->SetCullDistances(Plant->Cull * 7 / 10, Plant->Cull);
			C->SetWorldPositionOffsetDisableDistance(Plant->Wind);
			C->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid;
		}
		C->RegisterComponent();
		C->AddInstances(Places, false);
		Drawn += Places.Num();
	};
	for (const FLandmark& L : All)
	{
		const FTransform Place = ::Frame(L);
		TArray<FTransform> Places[UE_ARRAY_COUNT(Meshes)];
		for (const FPiece& P : L.Pieces) Places[P.Mesh].Add(FTransform(FRotator(P.Pitch, P.Yaw, P.Roll), FVector(P.X, P.Y, P.Z), FVector(P.SX, P.SY, P.SZ)) * Place);
		for (int32 K = 0; K < UE_ARRAY_COUNT(Meshes); ++K)
		{
			if (Places[K].IsEmpty()) continue;
			const FString Name = Meshes[K];
			const FPlant* Plant = Algo::FindByPredicate(Plants, [&Name](const FPlant& P) { return Name == P.Name; });
			if (Plant && Plant->Finer.Num()) // the meadow's own looks, taking turns
			{
				TArray<TArray<FTransform>> Turns;
				Turns.SetNum(Plant->Finer.Num());
				for (int32 I = 0; I < Places[K].Num(); ++I) Turns[I % Turns.Num()].Add(Places[K][I]);
				for (int32 I = 0; I < Turns.Num(); ++I) Draw(Load<UStaticMesh>(TEXT("Meadow/Meshes"), Plant->Finer[I]), Turns[I], Plant, nullptr);
				continue;
			}
			const bool bOld = Name.StartsWith(TEXT("SM_Reach")); // arches and plants the Reach already had
			Draw(Load<UStaticMesh>(bOld ? TEXT("Reach/Meshes") : TEXT("Landmarks/Meshes"), Meshes[K]), Places[K], Plant, bOld && !Plant ? GateStone : nullptr);
		}
	}
	UE_LOG(LogCalyx, Display, TEXT("Landmarks: %d pieces at %d places"), Drawn, (int32)UE_ARRAY_COUNT(All));
	if (Missing) UE_LOG(LogCalyx, Error, TEXT("Landmarks: %d meshes or materials missing. Run scripts/landmarks_import.py."), Missing);
}
