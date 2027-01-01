#include "SeekerKin.h"
#include "Calyx.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "UObject/ConstructorHelpers.h"

namespace SeekerKinTable // named, since single words like these would clash in a unity build
{
	// Orders match the names below. scripts/kin_check.py reads every table in this file for its preview.
	enum EFace : uint8 { Broad, Long, Square, Almond, Heart };
	enum EStyle : uint8 { Knot, Crop, Puff, Coil, Plait };
	enum EHair : uint8 { Black, Umber, Chestnut, Auburn, Copper, Honey, Flax, Ash, Silver };
	enum EIris : uint8 { Dark, Hazel, Amber, Green, Blue, Grey };
	enum EMark : uint8 { Bare, Tears, Chin, Cheek, Scar };
	enum EPigment : uint8 { Bone, Ochre, Petrol, Rust };

	const TCHAR* const HeadPaths[] =
	{
		TEXT("/Game/Hunt/Kin/SKM_KinHead_Broad.SKM_KinHead_Broad"),
		TEXT("/Game/Hunt/Kin/SKM_KinHead_Long.SKM_KinHead_Long"),
		TEXT("/Game/Hunt/Kin/SKM_KinHead_Square.SKM_KinHead_Square"),
		TEXT("/Game/Hunt/Kin/SKM_KinHead_Almond.SKM_KinHead_Almond"),
		TEXT("/Game/Hunt/Kin/SKM_KinHead_Heart.SKM_KinHead_Heart"),
	};
	const TCHAR* const HairPaths[] =
	{
		TEXT("/Game/Hunt/Kin/SKM_KinHair_Knot.SKM_KinHair_Knot"),
		TEXT("/Game/Hunt/Kin/SKM_KinHair_Crop.SKM_KinHair_Crop"),
		TEXT("/Game/Hunt/Kin/SKM_KinHair_Puff.SKM_KinHair_Puff"),
		TEXT("/Game/Hunt/Kin/SKM_KinHair_Coil.SKM_KinHair_Coil"),
		TEXT("/Game/Hunt/Kin/SKM_KinHair_Plait.SKM_KinHair_Plait"),
	};
	const TCHAR* const BodyPath = TEXT("/Game/Hunt/Kin/SKM_KinBody.SKM_KinBody");

	// Skin and lips from fairest to deepest, sRGB, from the browser game's identity/traits.ts.
	struct FTone { uint32 Skin, Lip; };
	const FTone Tones[] =
	{
		{ 0xC48F73, 0xB26F62 }, { 0xC38C6C, 0xAB695B }, { 0xB27C5B, 0xA26153 }, { 0xA9714F, 0x985B4C }, { 0x8C5A3B, 0x854C40 }, { 0x6B4330, 0x6E4037 }, { 0x4E3024, 0x5C3832 },
	};
	const uint32 HairColours[] = { 0x1D1817, 0x45332A, 0x5C3B2B, 0x77432B, 0x9C5B31, 0x9C7042, 0xB89A68, 0x85705A, 0xA3A09A };
	const uint32 Pigments[] = { 0xD2C3A2, 0xB0743A, 0x3F5F66, 0x8A3F2C };

	// Linear light, beside the pupil and at the rim.
	struct FIris { FLinearColor Inner, Outer; };
	const FIris Irises[] =
	{
		{ FLinearColor(0.050f, 0.020f, 0.008f), FLinearColor(0.022f, 0.011f, 0.006f) },
		{ FLinearColor(0.115f, 0.046f, 0.014f), FLinearColor(0.050f, 0.037f, 0.017f) },
		{ FLinearColor(0.200f, 0.082f, 0.016f), FLinearColor(0.105f, 0.044f, 0.012f) },
		{ FLinearColor(0.105f, 0.075f, 0.022f), FLinearColor(0.040f, 0.072f, 0.036f) },
		{ FLinearColor(0.085f, 0.105f, 0.100f), FLinearColor(0.035f, 0.078f, 0.125f) },
		{ FLinearColor(0.100f, 0.105f, 0.100f), FLinearColor(0.060f, 0.078f, 0.090f) },
	};

	// Undercut: 1 clips the sides and nape, 2 the whole scalp beneath cropped hair.
	struct FPerson { EFace Face; uint8 Tone; EHair Colour; EStyle Style; EIris Iris; float Freckles, Beard, Undercut; EMark Mark; EPigment Pigment; };

	// Seats 1 to 19, beside the dye each seat already wears. Neighbours differ in face, complexion and hair at once.
	const FPerson People[] =
	{
		{ Broad,  5, Black,    Puff,  Dark,  0.0f, 0.0f, 0.0f, Chin,  Bone   }, // 1 indigo
		{ Long,   0, Copper,   Plait, Green, 1.0f, 0.0f, 0.0f, Bare,  Rust   }, // 2 moss
		{ Almond, 3, Black,    Coil,  Dark,  0.0f, 0.0f, 0.0f, Chin,  Petrol }, // 3 undyed
		{ Square, 6, Silver,   Crop,  Dark,  0.0f, 0.5f, 2.0f, Cheek, Bone   }, // 4 ochre
		{ Heart,  4, Auburn,   Knot,  Amber, 0.2f, 0.0f, 0.0f, Tears, Ochre  }, // 5 plum
		{ Broad,  1, Flax,     Crop,  Blue,  0.5f, 0.6f, 2.0f, Scar,  Bone   }, // 6 petrol
		{ Long,   3, Silver,   Knot,  Green, 0.0f, 0.0f, 0.0f, Tears, Rust   }, // 7 charcoal
		{ Almond, 5, Umber,    Puff,  Amber, 0.0f, 0.0f, 0.0f, Cheek, Ochre  }, // 8 oxblood
		{ Square, 2, Chestnut, Crop,  Hazel, 0.0f, 0.9f, 2.0f, Bare,  Bone   }, // 9 indigo
		{ Heart,  6, Black,    Coil,  Hazel, 0.0f, 0.0f, 0.0f, Tears, Bone   }, // 10 moss
		{ Long,   4, Black,    Crop,  Dark,  0.0f, 0.8f, 2.0f, Chin,  Bone   }, // 11 undyed
		{ Broad,  0, Auburn,   Plait, Blue,  1.0f, 0.0f, 0.0f, Cheek, Petrol }, // 12 ochre
		{ Almond, 1, Ash,      Knot,  Hazel, 0.4f, 0.0f, 1.0f, Tears, Rust   }, // 13 plum
		{ Square, 5, Black,    Plait, Amber, 0.0f, 0.0f, 0.0f, Chin,  Ochre  }, // 14 petrol
		{ Heart,  2, Umber,    Coil,  Hazel, 0.0f, 0.0f, 0.0f, Scar,  Bone   }, // 15 charcoal
		{ Long,   6, Umber,    Puff,  Dark,  0.0f, 0.0f, 0.0f, Tears, Ochre  }, // 16 oxblood
		{ Broad,  3, Chestnut, Crop,  Dark,  0.0f, 1.0f, 2.0f, Bare,  Bone   }, // 17 indigo
		{ Heart,  0, Flax,     Coil,  Grey,  0.8f, 0.0f, 0.0f, Cheek, Rust   }, // 18 moss
		{ Square, 4, Silver,   Knot,  Grey,  0.0f, 0.0f, 1.0f, Scar,  Bone   }, // 19 undyed
	};

	FLinearColor FromHex(uint32 Hex) { return FLinearColor::FromSRGBColor(FColor(uint8(Hex >> 16), uint8(Hex >> 8), uint8(Hex))); }
	float Brightness(const FLinearColor& C) { return 0.3f * C.R + 0.6f * C.G + 0.1f * C.B; }

	USkeletalMesh* FindMesh(TObjectPtr<USkeletalMesh>& Mesh, const TCHAR* Path)
	{
		// Assets imported after this editor session started are missing from the class defaults.
		if (!Mesh) Mesh = LoadObject<USkeletalMesh>(nullptr, Path, nullptr, LOAD_Quiet | LOAD_NoWarn);
		if (!Mesh) UE_LOG(LogCalyx, Warning, TEXT("%s is missing. Run scripts/kin_import.py. This seat keeps the first Seeker's face."), Path);
		return Mesh;
	}
}
static_assert(UE_ARRAY_COUNT(SeekerKinTable::People) == 19, "One row for each of the seats 1 to 19");

USeekerKin::USeekerKin()
{
	using namespace SeekerKinTable;
	// Hard references, so a packaged build carries the meshes and their materials.
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> BodyAsset(BodyPath, LOAD_Quiet | LOAD_NoWarn);
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> HeadAssets[] =
	{
		{ HeadPaths[0], LOAD_Quiet | LOAD_NoWarn }, { HeadPaths[1], LOAD_Quiet | LOAD_NoWarn }, { HeadPaths[2], LOAD_Quiet | LOAD_NoWarn }, { HeadPaths[3], LOAD_Quiet | LOAD_NoWarn }, { HeadPaths[4], LOAD_Quiet | LOAD_NoWarn },
	};
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> HairAssets[] =
	{
		{ HairPaths[0], LOAD_Quiet | LOAD_NoWarn }, { HairPaths[1], LOAD_Quiet | LOAD_NoWarn }, { HairPaths[2], LOAD_Quiet | LOAD_NoWarn }, { HairPaths[3], LOAD_Quiet | LOAD_NoWarn }, { HairPaths[4], LOAD_Quiet | LOAD_NoWarn },
	};
	BodyMesh = BodyAsset.Get();
	for (auto& Asset : HeadAssets) Heads.Add(Asset.Get());
	for (auto& Asset : HairAssets) Hairs.Add(Asset.Get());
}

bool USeekerKin::Dress(USkeletalMeshComponent* Body, uint8 Seat)
{
	using namespace SeekerKinTable;
	if (!IsValid(Body)) return false;
	if (Worn == Body && DressedSeat == Seat) return true;
	Release();
	if (Seat == 0)
	{
		Worn = Body;
		DressedSeat = 0;
		return true;
	}
	if (!Become(Body, People[(Seat - 1) % UE_ARRAY_COUNT(People)])) return false;
	DressedSeat = Seat;
	return true;
}

bool USeekerKin::Dress(USkeletalMeshComponent* Body, const FCalLook& Look)
{
	using namespace SeekerKinTable;
	if (!IsValid(Body)) return false;
	// A look arrives over the network, so every choice is brought into its table first.
	const EStyle Style = EStyle(FMath::Min<int32>(Look.Style, Plait));
	const FPerson Person =
	{
		EFace(FMath::Min<int32>(Look.Face, Heart)), uint8(FMath::Min<int32>(Look.Tone, UE_ARRAY_COUNT(Tones) - 1)), EHair(FMath::Min<int32>(Look.Hair, Silver)),
		Style, EIris(FMath::Min<int32>(Look.Iris, Grey)), 0.5f * FMath::Min<int32>(Look.Freckles, 2), 0.f,
		Style == Crop ? 2.f : 0.f, // cropped hair needs the painted scalp beneath it
		EMark(FMath::Min<int32>(Look.Mark, Scar)), EPigment(FMath::Min<int32>(Look.Pigment, Rust))
	};
	DressedSeat = INDEX_NONE;
	if (Become(Body, Person)) return true;
	Release();
	return false;
}

bool USeekerKin::Become(USkeletalMeshComponent* Body, const SeekerKinTable::FPerson& P)
{
	using namespace SeekerKinTable;
	if (!FApp::CanEverRender()) return false;
	USkeletalMesh* Torso = FindMesh(BodyMesh, BodyPath);
	USkeletalMesh* Face = FindMesh(Heads[P.Face], HeadPaths[P.Face]);
	USkeletalMesh* Style = FindMesh(Hairs[P.Style], HairPaths[P.Style]);
	if (!Torso || !Face || !Style) return false;

	if (Worn != Body || !FirstMesh)
	{
		Release();
		Worn = Body;
		FirstMesh = Body->GetSkeletalMeshAsset();
		Body->SetSkeletalMeshAsset(Torso);
	}
	const auto Put = [this](TObjectPtr<USkeletalMeshComponent>& Part, USkeletalMesh* Mesh, const TCHAR* Name)
	{
		if (Part && Part->GetSkeletalMeshAsset() == Mesh) return;
		if (Part) Part->DestroyComponent();
		Part = Follow(Mesh, Name);
	};
	Put(Head, Face, TEXT("KinHead"));
	Put(Hair, Style, TEXT("KinHair"));

	const FLinearColor Skin = FromHex(Tones[P.Tone].Skin), Lock = FromHex(HairColours[P.Colour]);
	// Brows run darker and warmer than light hair, and always stand out from the skin.
	FLinearColor Brow = Lock * FLinearColor(0.62f, 0.52f, 0.46f);
	Brow *= FMath::Min(1.f, 0.3f * Brightness(Skin) / FMath::Max(Brightness(Brow), 1e-4f));
	// A scar is skin healed paler, and no pigment at all.
	const FLinearColor Paint = P.Mark == Scar ? Skin * 1.3f + FLinearColor(0.03f, 0.02f, 0.02f) : FromHex(Pigments[P.Pigment]);
	const auto Colour = [&](USkeletalMeshComponent* Part, int32 Slot)
	{
		UMaterialInstanceDynamic* M = Part->CreateDynamicMaterialInstance(Slot);
		if (!M) return;
		M->SetVectorParameterValue(TEXT("Skin"), Skin);
		M->SetVectorParameterValue(TEXT("Lip"), FromHex(Tones[P.Tone].Lip));
		M->SetVectorParameterValue(TEXT("Hair"), Lock);
		M->SetVectorParameterValue(TEXT("Brow"), Brow);
		M->SetVectorParameterValue(TEXT("IrisInner"), Irises[P.Iris].Inner);
		M->SetVectorParameterValue(TEXT("IrisOuter"), Irises[P.Iris].Outer);
		M->SetVectorParameterValue(TEXT("Paint"), Paint);
		M->SetVectorParameterValue(TEXT("Mark"), FLinearColor(P.Mark == Tears, P.Mark == Chin, P.Mark == Cheek, P.Mark == Scar));
		M->SetVectorParameterValue(TEXT("Tie"), FromHex(Pigments[P.Pigment]));
		M->SetScalarParameterValue(TEXT("Freckles"), P.Freckles);
		M->SetScalarParameterValue(TEXT("Beard"), P.Beard);
		M->SetScalarParameterValue(TEXT("Undercut"), P.Undercut);
	};
	// Only the hands of the shared body change colour. Its suit keeps the one material everybody draws with.
	const int32 Hands = Body->GetMaterialIndex(TEXT("M_KinSkin"));
	if (Hands != INDEX_NONE) Colour(Body, Hands);
	Colour(Head, 0);
	Colour(Hair, 0);
	return true;
}

void USeekerKin::Release()
{
	if (Head) Head->DestroyComponent();
	if (Hair) Hair->DestroyComponent();
	if (IsValid(Worn) && FirstMesh)
	{
		Worn->EmptyOverrideMaterials();
		Worn->SetSkeletalMeshAsset(FirstMesh);
	}
	Head = Hair = Worn = nullptr;
	FirstMesh = nullptr;
	DressedSeat = INDEX_NONE;
}

USkeletalMeshComponent* USeekerKin::Follow(USkeletalMesh* Mesh, const TCHAR* Name) const
{
	// The body follows the animated mannequin and has no pose of its own, so head and hair follow the same leader.
	USkeletalMeshComponent* Leader = Cast<USkeletalMeshComponent>(Worn->LeaderPoseComponent.Get());
	if (!Leader) Leader = Worn;
	AActor* Owner = Worn->GetOwner();
	// A removed piece keeps its name until it is collected, so each new one takes a fresh name.
	USkeletalMeshComponent* Part = NewObject<USkeletalMeshComponent>(Owner, MakeUniqueObjectName(Owner, USkeletalMeshComponent::StaticClass(), FName(Name)), RF_Transient);
	Part->SetSkeletalMeshAsset(Mesh);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetGenerateOverlapEvents(false);
	Part->SetCanEverAffectNavigation(false);
	Part->bIgnoreLeaderPoseComponentLOD = true; // the driver is pinned to its best level, these drop detail with distance
	Part->SetupAttachment(Leader);
	Part->RegisterComponent();
	Part->SetLeaderPoseComponent(Leader);
	Part->SetVisibility(Worn->IsVisible());
	return Part;
}
