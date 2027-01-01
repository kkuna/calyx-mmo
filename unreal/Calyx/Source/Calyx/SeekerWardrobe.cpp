#include "SeekerWardrobe.h"
#include "Calyx.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "SeekerAppearanceComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace SeekerWardrobe // named, since a unity build shares short names between files
{
	// scripts/wardrobe_check.py draws the same choices. Change both together.
	enum EMesh : int32
	{
		Bare = INDEX_NONE,
		ReedCrown, ForgeVisor, WeaverCoat, FoundryCuirass, WeaverEpaulettes, FoundrySpaulders, CopperGuards, BullGauntlets, ReedGaiters, FurnaceGreaves, ReedCharm,
		NumMeshes
	};
	enum EPlace : int32 { Head, Chest, Shoulders, Arms, Legs, Back, NumPlaces };

	const TCHAR* const Paths[] =
	{
		TEXT("/Game/Hunt/Fitting/SKM_ReedCrown.SKM_ReedCrown"),
		TEXT("/Game/Hunt/Wardrobe/SKM_ForgeVisor.SKM_ForgeVisor"),
		TEXT("/Game/Hunt/Wardrobe/SKM_WeaverCoat.SKM_WeaverCoat"),
		TEXT("/Game/Hunt/Wardrobe/SKM_FoundryCuirass.SKM_FoundryCuirass"),
		TEXT("/Game/Hunt/Wardrobe/SKM_WeaverEpaulettes.SKM_WeaverEpaulettes"),
		TEXT("/Game/Hunt/Wardrobe/SKM_FoundrySpaulders.SKM_FoundrySpaulders"),
		TEXT("/Game/Hunt/Fitting/SKM_SpoolGuards.SKM_SpoolGuards"),
		TEXT("/Game/Hunt/Wardrobe/SKM_BullGauntlets.SKM_BullGauntlets"),
		TEXT("/Game/Hunt/Wardrobe/SKM_ReedGaiters.SKM_ReedGaiters"),
		TEXT("/Game/Hunt/Wardrobe/SKM_FurnaceGreaves.SKM_FurnaceGreaves"),
		TEXT("/Game/Hunt/Wardrobe/SKM_ReedCharm.SKM_ReedCharm"),
	};
	static_assert(UE_ARRAY_COUNT(Paths) == NumMeshes, "One path for each mesh");

	/** 0 is the clothed base. An unknown design from a newer server shows that too. */
	CalyxGearLooks::FLook Pick(uint8 Design, int32 First, int32 Second)
	{
		const int32 Mesh = Design == 1 ? First : Design == 2 ? Second : int32(Bare);
		return Mesh == Bare ? CalyxGearLooks::FLook() : CalyxGearLooks::FLook{ FSoftObjectPath(Paths[Mesh]), {} };
	}
	/** The look of a good piece where it has one, the wardrobe's own otherwise. */
	CalyxGearLooks::FLook Better(const CalyxGearLooks::FLook& Look, const CalyxGearLooks::FLook& Own) { return Look.Mesh.IsNull() ? Own : Look; }

	constexpr float ReedShare = 0.1f; // reeds and cords are stiffer than cloth. WeaverKitComponent moves the crown about as far
}

USeekerWardrobe::USeekerWardrobe()
{
	// Hard references, so a packaged build carries the meshes and their materials.
	for (const TCHAR* Path : SeekerWardrobe::Paths)
	{
		ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> Found(Path, LOAD_Quiet | LOAD_NoWarn);
		Kept.Add(Found.Get());
	}
	// Ready before the first look, so putting a piece on never waits for the disk. A server shows nothing, and an import could not rewrite what its own class holds.
	if (IsRunningCommandlet() || IsRunningDedicatedServer()) return;
	for (const FSoftObjectPath& Path : CalyxGearLooks::Armour())
	{
		const FString Name = Path.ToString(); // the finder keeps only a pointer to it
		ConstructorHelpers::FObjectFinderOptional<UObject> Found(*Name, LOAD_Quiet | LOAD_NoWarn);
		Kept.Add(Found.Get());
	}
}

void USeekerWardrobe::Dress(USkeletalMeshComponent* Body, const FCalOutfit& Outfit)
{
	using namespace SeekerWardrobe;
	if (!IsValid(Body) || !Outfit.bActive || !FApp::CanEverRender())
	{
		Release();
		return;
	}
	// The body is a follower without a pose of its own, so the armour follows the same leader.
	USkeletalMeshComponent* Lead = Cast<USkeletalMeshComponent>(Body->LeaderPoseComponent.Get());
	if (!Lead) Lead = Body;
	if (Leader != Lead)
	{
		Release();
		Leader = Lead;
	}
	if (Worn.Num() != NumPlaces)
	{
		Worn.SetNum(NumPlaces);
		Cloth.SetNum(NumPlaces);
		Loose.SetNum(NumPlaces);
		Shown.Init(CalyxGearLooks::FLook(), NumPlaces);
	}
	const CalyxGearLooks::FDress Top = CalyxGearLooks::Dress(Outfit);
	Fit(Head, Outfit.Look.bHideHelmet ? CalyxGearLooks::FLook() : Better(Top.Head, Pick(Outfit.Head, ReedCrown, ForgeVisor)), Outfit.Look.Dye);
	Fit(Chest, Pick(Outfit.Chest, WeaverCoat, FoundryCuirass), Outfit.Look.Dye);
	Fit(Shoulders, Top.bShoulders ? Better(Top.Shoulders, Pick(Outfit.Chest, WeaverEpaulettes, FoundrySpaulders)) : CalyxGearLooks::FLook(), Outfit.Look.Dye);
	Fit(Arms, Pick(Outfit.Gloves, CopperGuards, BullGauntlets), Outfit.Look.Dye);
	Fit(Legs, Pick(Outfit.Legs, ReedGaiters, FurnaceGreaves), Outfit.Look.Dye);
	Fit(Back, Pick(Outfit.Back, ReedCharm, Bare), Outfit.Look.Dye);
	Dyed = Outfit.Look.Dye;
	for (USkeletalMeshComponent* Piece : Worn) if (Piece) Piece->SetVisibility(Body->IsVisible());
}

void USeekerWardrobe::Fit(int32 Place, const CalyxGearLooks::FLook& Look, uint8 Dye)
{
	using namespace SeekerWardrobe;
	const bool bBare = Look.Mesh.IsNull(), bAskedBefore = Shown[Place] == Look;
	if (bAskedBefore && (bBare || Worn[Place]))
	{
		if (Dye != Dyed) USeekerAppearanceComponent::Tint(Cloth[Place], Dye);
		return;
	}
	if (Worn[Place]) Worn[Place]->DestroyComponent();
	Worn[Place] = nullptr;
	Cloth[Place] = Loose[Place] = nullptr;
	Shown[Place] = Look;
	if (bBare) return;

	// Already in memory, except for assets imported after this editor session started.
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Look.Mesh.ToString(), nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Mesh)
	{
		if (!bAskedBefore) UE_LOG(LogCalyx, Warning, TEXT("%s is missing. Run scripts/wardrobe_import.py or salvor_import.py. The Seeker goes without it."), *Look.Mesh.ToString());
		return;
	}
	AActor* Owner = Leader->GetOwner();
	// A removed piece keeps its name until it is collected, so each new one takes a fresh name.
	USkeletalMeshComponent* Piece = NewObject<USkeletalMeshComponent>(Owner, MakeUniqueObjectName(Owner, USkeletalMeshComponent::StaticClass(), TEXT("WardrobePiece")), RF_Transient);
	Piece->SetSkeletalMeshAsset(Mesh);
	if (!Look.Material.IsNull())
		if (UMaterialInterface* Finish = LoadObject<UMaterialInterface>(nullptr, *Look.Material.ToString(), nullptr, LOAD_Quiet | LOAD_NoWarn)) Piece->SetMaterial(0, Finish);
	Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Piece->SetGenerateOverlapEvents(false);
	Piece->SetCanEverAffectNavigation(false);
	Piece->bIgnoreLeaderPoseComponentLOD = true; // the driver is pinned to its best level, these drop detail with distance
	Piece->SetBoundsScale(1.25f); // hems and reeds move past the pose that gives these bounds
	Piece->SetupAttachment(Leader);
	Piece->RegisterComponent();
	Piece->SetLeaderPoseComponent(Leader);
	Worn[Place] = Piece;

	if (const int32 Slot = Piece->GetMaterialIndex(TEXT("M_WardrobeCloth")); Slot != INDEX_NONE)
	{
		Cloth[Place] = Piece->CreateDynamicMaterialInstance(Slot);
		USeekerAppearanceComponent::Tint(Cloth[Place], Dye);
		if (Cloth[Place]) Cloth[Place]->SetVectorParameterValue(TEXT("Swing"), FLinearColor(Trail));
	}
	// The copper guards are rigid and keep the one material everybody draws with.
	if (const int32 Slot = Look.Mesh == FSoftObjectPath(Paths[CopperGuards]) ? INDEX_NONE : Piece->GetMaterialIndex(TEXT("M_Fitting")); Slot != INDEX_NONE)
	{
		Loose[Place] = Piece->CreateDynamicMaterialInstance(Slot);
		if (Loose[Place]) Loose[Place]->SetVectorParameterValue(TEXT("Swing"), FLinearColor(Trail * ReedShare));
	}
}

void USeekerWardrobe::Sway(const FVector& Swing)
{
	if (Trail.Equals(Swing, 0.02)) return;
	Trail = Swing;
	for (UMaterialInstanceDynamic* Fabric : Cloth) if (Fabric) Fabric->SetVectorParameterValue(TEXT("Swing"), FLinearColor(Trail));
	for (UMaterialInstanceDynamic* Reeds : Loose) if (Reeds) Reeds->SetVectorParameterValue(TEXT("Swing"), FLinearColor(Trail * SeekerWardrobe::ReedShare));
}

void USeekerWardrobe::Release()
{
	for (USkeletalMeshComponent* Piece : Worn) if (Piece) Piece->DestroyComponent();
	Worn.Reset();
	Cloth.Reset();
	Loose.Reset();
	Shown.Reset();
	Leader = nullptr;
	Trail = FVector::ZeroVector;
}
