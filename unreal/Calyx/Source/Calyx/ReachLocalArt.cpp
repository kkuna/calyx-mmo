// Puts the optional scans over the generated scenery. The assets come from scripts/fab_world_import.py and stay out of Git.
#include "ReachLocalArt.h"
#include "Calyx.h"
#include "CalyxValley.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
/** One material slot with two looks, or one set of generated rocks and the scans that stand in the same places. Cliffs have no generated rock. */
struct FSwap
{
	TWeakObjectPtr<UStaticMeshComponent> Made;
	int32 Slot = 0;
	TStrongObjectPtr<UMaterialInterface> Plain, Scan; // the one not in use must stay loaded too
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Rocks;
};
TArray<FSwap> Swaps;

/**
 * Cliffs in the steep banks that close the valley. X and Y in cm, how far the top is over the ground there, which way each looks out, its pitch, its size and which of the two cuts it is (1 is the mirror image).
 * The scan is 13.3 m wide, 3.9 deep and 5.4 high. Each was fitted to its bank: about half the face shows, its lower edge lies close to the bank, and the foot and the open back are in the hill.
 */
struct FCliff { double X, Y; float Lift, Yaw, Pitch, Size; int32 Cut; };
const FCliff Cliffs[] = {
	{ -15838, -17443, 200, 104, -10, 1.70f, 0 }, { -14718, -17593, 415, 104, 0, 1.70f, 1 }, { -6687, -16917, 269, 75, 15, 1.70f, 1 },
	{ -7593, -16254, 389, 75, -10, 1.60f, 0 }, { -13340, -17105, 247, 113, 8, 1.70f, 0 }, { -12471, -16520, 456, 114, 0, 1.66f, 1 },
	{ -1367, -19241, 203, 68, 15, 1.70f, 1 }, { -2079, -18211, 418, 59, -20, 1.45f, 0 }, { -10418, -16134, 279, 90, 0, 1.70f, 0 },
	{ -9361, -16432, 359, 90, 15, 1.70f, 1 }, { 13444, -17898, 296, 116, 0, 1.70f, 1 }, { 12631, -18513, 336, 123, 15, 1.56f, 0 },
	{ 15776, -17257, 399, 96, 0, 1.70f, 0 }, { 11330, -19183, 477, 108, 15, 1.70f, 1 }, { 10163, -18901, 321, 97, 0, 1.70f, 0 },
	{ -4239, -17985, 328, 68, 15, 1.70f, 0 }, { -4941, -16888, 374, 75, -10, 1.70f, 1 },
};
/** At least 2.5 m outside the walkable ground, up a bank too steep to stand on. So nobody can reach one, and none of them has to be solid. */
bool StandCliff(const FCliff& C, FTransform& Out)
{
	const FVector2D At(C.X, C.Y);
	if (!Valley::Covers(At)) return false;
	for (int32 I = -2; I <= 2; ++I)
	{
		const FVector2D Front = At + FVector2D(FRotator(0, C.Yaw, 0).RotateVector(FVector(150, 320 * I, 0) * C.Size));
		if (!Valley::Covers(Front) || Valley::Inside(Front) > -250.f) return false; // the valley has changed since
	}
	Out = FTransform(FRotator(C.Pitch, C.Yaw, 0), FVector(At, Valley::Ground(At) + C.Lift), FVector(C.Size));
	return true;
}

void Show();
TAutoConsoleVariable<int32> ScannedGround(TEXT("calyx.ScannedGround"), 1, TEXT("Draw the scanned ground where it has been imported."), FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { Show(); }));
TAutoConsoleVariable<int32> ScannedRocks(TEXT("calyx.ScannedRocks"), 1, TEXT("Draw the scanned boulders and cliffs where they have been imported."), FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { Show(); }));

/** Both looks stay loaded, so check_perf.py can compare them inside one session. */
void Show()
{
	const bool bGround = ScannedGround.GetValueOnGameThread() != 0, bRocks = ScannedRocks.GetValueOnGameThread() != 0;
	for (const FSwap& S : Swaps)
	{
		UStaticMeshComponent* Made = S.Made.Get();
		if (Made && S.Rocks.IsEmpty()) { Made->SetMaterial(S.Slot, bGround ? S.Scan.Get() : S.Plain.Get()); continue; }
		if (Made) Made->SetVisibility(!bRocks);
		for (const TWeakObjectPtr<UStaticMeshComponent>& R : S.Rocks) if (R.IsValid()) R->SetVisibility(bRocks);
	}
}

template <class T> T* Find(const TCHAR* Folder, const FString& Name)
{
	const FString Path = FString::Printf(TEXT("/Game/Hunt/LocalFab/World/%s/%s"), Folder, *Name);
	return FPackageName::DoesPackageExist(Path) ? LoadObject<T>(nullptr, *(Path + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
}
}

void ReachLocalArt::Apply(AActor* Owner)
{
	Swaps.Reset();
	if (!Owner || FParse::Param(FCommandLine::Get(), TEXT("CalyxNoScans"))) return;

	UMaterialInterface* Near = Find<UMaterialInterface>(TEXT("Materials"), TEXT("M_ScanGround")), * Verge = Find<UMaterialInterface>(TEXT("Materials"), TEXT("MI_ScanVerge")),
		* Land = Find<UMaterialInterface>(TEXT("Materials"), TEXT("M_ScanValley"));
	const bool bGround = Near && Verge && Land; // all or none: two kinds of ground side by side would show a seam
	struct FRock { const TCHAR* Made; const TCHAR* Scan; int32 Looks; TArray<UStaticMesh*> Meshes; };
	FRock Rocks[] = { { TEXT("SM_ReachBoulderA"), TEXT("SM_ScanBoulderA"), 3 }, { TEXT("SM_ReachBoulderB"), TEXT("SM_ScanBoulderB"), 3 }, { nullptr, TEXT("SM_ScanCliff"), 2 } };
	bool bRocks = true;
	for (FRock& R : Rocks)
		for (int32 I = 0; I < R.Looks; ++I)
		{
			R.Meshes.Add(Find<UStaticMesh>(TEXT("Meshes"), FString::Printf(TEXT("%s_%d"), R.Scan, I)));
			bRocks &= R.Meshes.Last() != nullptr;
		}

	auto Draw = [Owner](UStaticMeshComponent* Made, const FRock& Rock, const TArray<TArray<FTransform>>& Places, const bool bShadow)
	{
		FSwap& S = Swaps.AddDefaulted_GetRef();
		S.Made = Made;
		for (int32 I = 0; I < Rock.Looks; ++I)
		{
			if (Places[I].IsEmpty()) continue;
			UHierarchicalInstancedStaticMeshComponent* H = NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner);
			H->SetupAttachment(Owner->GetRootComponent());
			H->SetMobility(EComponentMobility::Static);
			H->SetStaticMesh(Rock.Meshes[I]);
			H->SetCollisionEnabled(ECollisionEnabled::NoCollision); // the generated shapes stay solid, on the server and here
			H->SetGenerateOverlapEvents(false);
			H->SetCanEverAffectNavigation(false);
			H->SetCastShadow(bShadow);
			if (const UInstancedStaticMeshComponent* Like = Cast<UInstancedStaticMeshComponent>(Made)) H->SetCullDistances(Like->InstanceStartCullDistance, Like->InstanceEndCullDistance);
			H->RegisterComponent();
			H->AddInstances(Places[I], false);
			S.Rocks.Add(H);
		}
	};

	int32 Pieces = 0, Stones = 0;
	TInlineComponentArray<UStaticMeshComponent*> Parts(Owner);
	for (UStaticMeshComponent* C : Parts)
	{
		const UStaticMesh* Mesh = C->GetStaticMesh();
		if (!Mesh) continue;
		for (int32 Slot = 0; bGround && Slot < C->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Plain = C->GetMaterial(Slot);
			const FName Name = Plain ? Plain->GetFName() : NAME_None;
			UMaterialInterface* Scan = Name == TEXT("M_ValleyGround") ? Land : Name != TEXT("M_ReachGround") ? nullptr : Mesh->GetFName() == TEXT("SM_ReachGround") ? Near : Verge;
			if (!Scan) continue;
			FSwap& S = Swaps.AddDefaulted_GetRef();
			S.Made = C; S.Slot = Slot; S.Plain.Reset(Plain); S.Scan.Reset(Scan);
			++Pieces;
		}
		const UInstancedStaticMeshComponent* Made = Cast<UInstancedStaticMeshComponent>(C);
		// The low blocks along the western road are drawn far smaller than any block of the ruins, and a stone suits them better.
		FTransform First;
		const bool bKerb = bRocks && Made && Mesh->GetName() == TEXT("SM_ReachBlock") && Made->GetInstanceTransform(0, First) && First.GetScale3D().Y < .35;
		const FRock* Rock = bKerb ? &Rocks[1] : bRocks && Made ? Algo::FindByPredicate(Rocks, [Mesh](const FRock& R) { return R.Made && Mesh->GetName() == R.Made; }) : nullptr;
		if (!Rock) continue;
		TArray<TArray<FTransform>> Places;
		Places.SetNum(Rock->Looks);
		for (int32 I = 0; I < Made->GetInstanceCount(); ++I)
		{
			FTransform At;
			if (!Made->GetInstanceTransform(I, At)) continue;
			const FVector P = At.GetLocation(); // the place picks the look, so a rock keeps it in every session
			FTransform& Stone = Places[FMath::Abs(FMath::FloorToInt32(P.X * 0.37 + P.Y * 0.73)) % Rock->Looks].Add_GetRef(At);
			if (bKerb) // a boulder of the same size, with its top where the block's was
			{
				const FVector Size = At.GetScale3D();
				Stone.SetScale3D(Size * FVector(0.62, 0.7, 0.95));
				Stone.AddToTranslation(FVector(0, 0, Size.Z * (41 - 67 * 0.95)));
			}
			++Stones;
		}
		Draw(C, *Rock, Places, C->CastShadow);
	}

	TArray<TArray<FTransform>> Banks;
	Banks.SetNum(2);
	for (int32 I = 0; bRocks && I < UE_ARRAY_COUNT(Cliffs); ++I)
	{
		FTransform At;
		if (StandCliff(Cliffs[I], At)) Banks[Cliffs[I].Cut].Add(At);
	}
	if (bRocks) Draw(nullptr, Rocks[2], Banks, true);
	Show();
	UE_LOG(LogCalyx, Display, TEXT("Reach scans: %d pieces of ground, %d boulders, %d cliffs%s"), Pieces, Stones, Banks[0].Num() + Banks[1].Num(), bGround && bRocks ? TEXT("") : TEXT(". Some are not imported, so the generated ones are drawn. See art/README.md"));
}
