#include "SeekerAppearanceComponent.h"
#include "CalyxGearLooks.h"
#include "SeekerKin.h"
#include "SeekerWardrobe.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Calyx.h"
#include "CalyxAnim.h"
#include "CalyxCharacter.h"
#include "CalyxFitting.h"
#include "WeaverKitComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

static const TCHAR* SeekerPath = TEXT("/Game/Hunt/Seeker/SKM_Seeker.SKM_Seeker");
static const TCHAR* MantlePath = TEXT("/Game/Hunt/Seeker/SKM_SeekerMantle.SKM_SeekerMantle");
static const TCHAR* DrapePath = TEXT("/Game/Hunt/Outfit/SKM_SeekerDrape.SKM_SeekerDrape");

/** One wearer's wool: its dye, the second yarn of a figured weave, the shade it fades to, the border thread and the bone paint. */
struct FSeekerDye { const TCHAR* Name; uint32 Wool, Second, Shade, Trim, Paint; int32 Weave; }; // weave: 0 plain, 1 striped, 2 banded

// Ordered so that the first friends to join stand furthest apart. scripts/outfit_check.py reads this table for its preview.
static const FSeekerDye Dyes[] =
{
	{ TEXT("Oxblood"),  0x702E26, 0x451B1A, 0x451B1A, 0xA97C38, 0xC8B896, 0 },
	{ TEXT("Indigo"),   0x263B66, 0x8C93A0, 0x141E36, 0xA97C38, 0xCDC1A4, 1 },
	{ TEXT("Moss"),     0x4C5730, 0x8F6F38, 0x252D1B, 0xB0873F, 0xC8BC98, 2 },
	{ TEXT("Undyed"),   0x978A70, 0x5F4E3A, 0x5F4E3A, 0x1B5255, 0x35201A, 0 },
	{ TEXT("Ochre"),    0x8E6328, 0x5A2820, 0x4C3117, 0x5E241E, 0xD0C29E, 1 },
	{ TEXT("Plum"),     0x523558, 0x84687A, 0x27182D, 0xA98646, 0xC8B8A4, 2 },
	{ TEXT("Petrol"),   0x205659, 0x113235, 0x113235, 0xAC6A3E, 0xC4BA9A, 0 },
	{ TEXT("Charcoal"), 0x323135, 0x77716A, 0x17161A, 0x963A2A, 0xC2B79F, 1 },
};

USeekerAppearanceComponent::USeekerAppearanceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // only a worn drape needs it
	// Hard references, so a packaged build carries the meshes. Missing assets leave the mannequin on screen.
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> SeekerAsset(SeekerPath, LOAD_Quiet | LOAD_NoWarn);
	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> MantleAsset(MantlePath, LOAD_Quiet | LOAD_NoWarn);
	SeekerMesh = SeekerAsset.Get();
	MantleMesh = MantleAsset.Get();
	// Left out while an import script runs: Unreal refuses to rewrite a material that a class already holds.
	if (!IsRunningCommandlet() || IsRunningCookCommandlet())
	{
		static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> DrapeAsset(DrapePath, LOAD_Quiet | LOAD_NoWarn);
		DrapeMesh = DrapeAsset.Get();
	}
}

void USeekerAppearanceComponent::BeginPlay()
{
	Super::BeginPlay();
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender() ||
		FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) return;
	Driver = Character->GetMesh();
	// Assets imported after this editor session started are missing from the class defaults.
	if (!SeekerMesh) SeekerMesh = LoadObject<USkeletalMesh>(nullptr, SeekerPath);
	if (!MantleMesh) MantleMesh = LoadObject<USkeletalMesh>(nullptr, MantlePath);
	if (!DrapeMesh) DrapeMesh = LoadObject<USkeletalMesh>(nullptr, DrapePath);
	if (!Driver || !SeekerMesh)
	{
		UE_LOG(LogCalyx, Warning, TEXT("Seeker art is missing. Run scripts/seeker_import.py. Keeping the mannequin."));
		return;
	}
	// The hidden mannequin must go on posing every bone, fingers included. Its children keep their own visibility.
	Driver->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Driver->SetForcedLOD(1); // 1 means the most detailed level
	Driver->SetVisibility(false, false);
	Body = Wear(SeekerMesh, TEXT("SeekerBody"));
	Kin = NewObject<USeekerKin>(this, NAME_None, RF_Transient);
	// The character adds its trial gear right after this, in its own BeginPlay.
	GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this] { HidePlaceholderArmour(); WearWeapons(); }));
	WearDrape();
	ShowMantle();
	if (Profile.bActive) WearProfile(); // it can arrive before there is a body
}

void USeekerAppearanceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	SetComponentTickEnabled(false);
	WeaponLoad.Reset();
	if (Wardrobe) { Wardrobe->Release(); Wardrobe = nullptr; }
	if (Kin) { Kin->Release(); Kin = nullptr; }
	if (Mantle) Mantle->DestroyComponent();
	if (Drape) Drape->DestroyComponent();
	if (Body)
	{
		Body->DestroyComponent();
		if (Driver) { Driver->SetForcedLOD(0); Driver->SetVisibility(true, false); }
	}
	Mantle = Drape = Body = Driver = nullptr;
	Cloth = nullptr;
	Super::EndPlay(Reason);
}

void USeekerAppearanceComponent::SetMantleEquipped(bool bEquipped)
{
	if (bMantleEquipped == bEquipped) return;
	bMantleEquipped = bEquipped;
	ShowMantle();
}

void USeekerAppearanceComponent::ShowMantle()
{
	if (!Body) return; // BeginPlay calls this again once there is a body to wear it
	const bool bShow = IsMantleEquipped();
	if (bShow && !Mantle && MantleMesh) Mantle = Wear(MantleMesh, TEXT("SeekerMantle"));
	if (Mantle) Mantle->SetVisibility(bShow);
}

void USeekerAppearanceComponent::ApplyProfile(const FCalOutfit& Outfit)
{
	if (Profile == Outfit) return;
	const bool bWas = Profile.bActive;
	Profile = Outfit;
	if (!Body) return; // BeginPlay dresses whatever was asked for last
	HidePlaceholderArmour();
	WearWeapons();
	if (Profile.bActive) { WearProfile(); return; }
	if (!bWas) return;
	if (Wardrobe) Wardrobe->Release();
	if (Drape) Drape->SetVisibility(true);
	const ACalyxCharacter* Wearer = Cast<ACalyxCharacter>(GetOwner());
	Dye(Wearer ? Wearer->Seat : 0);
	ShowMantle();
	FitGuestKit();
}

void USeekerAppearanceComponent::WearProfile()
{
	// The person first: armour goes on over a body that already has its own mesh.
	if (Kin && !Kin->Dress(Body, Profile.Look)) UE_LOG(LogCalyx, Warning, TEXT("This Seeker kept the base look because the chosen face or hair did not load."));
	Tint(Cloth, Profile.Look.Dye);
	FitGuestKit();
	ShowMantle();
	if (Drape) Drape->SetVisibility(CalyxGearLooks::Dress(Profile).bCape); // a coat, a cuirass or pauldrons take the cape's place
	if (!Wardrobe) Wardrobe = NewObject<USeekerWardrobe>(this, NAME_None, RF_Transient);
	FCalOutfit Shown = Profile;
	if (Shown.Look.bHideHelmet) Shown.Head = 0;
	Wardrobe->Dress(Body, Shown);
}

/**
 * The character hangs the spear and the bow itself and moves them. Here they only get the look of their quality, which comes with the outfit:
 * a confirmed one, a draft on the gear sheet or a guest's plain kit. USeekerImplementsComponent asks the same table for the other weapons.
 */
void USeekerAppearanceComponent::WearWeapons()
{
	if (!Body) return;
	struct FWorn { ECalyxWeapon Weapon; ECalItem Kind; const TCHAR* Part; };
	static const FWorn Carried[] = { { ECalyxWeapon::Spear, ECalItem::ArcSpear, TEXT("Spear") }, { ECalyxWeapon::Bow, ECalItem::HunterBow, TEXT("Bow") } };
	CalyxGearLooks::FLook Looks[UE_ARRAY_COUNT(Carried)];
	TArray<FSoftObjectPath> Needed;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Carried); ++I)
	{
		Looks[I] = CalyxGearLooks::Of(Carried[I].Kind, CalyxGearLooks::QualityOf(Profile, Carried[I].Weapon));
		Needed.Add(Looks[I].Mesh);
		if (!Looks[I].Material.IsNull()) Needed.Add(Looks[I].Material);
	}
	const auto Show = [this, Looks]
	{
		TInlineComponentArray<UStaticMeshComponent*> Gear(GetOwner());
		for (UStaticMeshComponent* Piece : Gear)
			for (int32 I = 0; I < UE_ARRAY_COUNT(Carried); ++I)
			{
				if (Piece->GetFName() != Carried[I].Part) continue;
				UStaticMesh* Mesh = Cast<UStaticMesh>(Looks[I].Mesh.ResolveObject());
				if (!Mesh)
				{
					UE_LOG(LogCalyx, Warning, TEXT("%s is missing. The Seeker keeps the weapon as it was."), *Looks[I].Mesh.ToString());
					continue;
				}
				Piece->EmptyOverrideMaterials();
				Piece->SetStaticMesh(Mesh);
				if (UMaterialInterface* Finish = Cast<UMaterialInterface>(Looks[I].Material.ResolveObject())) Piece->SetMaterial(0, Finish);
			}
	};
	// The old look stays in her hand until the new one is here. A newer request replaces this one.
	TSharedPtr<FStreamableHandle> Before = WeaponLoad;
	WeaponLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(Needed);
	if (!WeaponLoad.IsValid()) return;
	if (WeaponLoad->HasLoadCompleted()) { Show(); return; }
	WeaponLoad->BindCompleteDelegate(FStreamableDelegate::CreateWeakLambda(this, [Show, Before] { Show(); }));
}

/** The loom's crown and guards belong to guests. A profile wears its own, and the guest's come back afterwards. */
void USeekerAppearanceComponent::FitGuestKit() const
{
	UWeaverKitComponent* Kit = GetOwner()->FindComponentByClass<UWeaverKitComponent>();
	const UCalyxFittingComponent* Fitting = GetOwner()->FindComponentByClass<UCalyxFittingComponent>();
	if (Kit && Fitting) Kit->SetFitting(!Profile.bActive && Fitting->ShowsCrown(), !Profile.bActive && Fitting->ShowsGuards());
}

void USeekerAppearanceComponent::WearDrape()
{
	if (!DrapeMesh)
	{
		UE_LOG(LogCalyx, Warning, TEXT("The Seeker's drape is missing. Run scripts/outfit_import.py. She goes without it."));
		return;
	}
	Drape = Wear(DrapeMesh, TEXT("SeekerDrape"));
	Drape->SetBoundsScale(1.25f); // hems swing past the posed mesh
	const int32 Slot = Drape->GetMaterialIndex(TEXT("M_SeekerDrape"));
	Cloth = Drape->CreateDynamicMaterialInstance(Slot == INDEX_NONE ? 0 : Slot);
	const ACalyxCharacter* Wearer = Cast<ACalyxCharacter>(GetOwner());
	Dye(Wearer ? Wearer->Seat : 0);
	SetComponentTickEnabled(Cloth != nullptr);
}

void USeekerAppearanceComponent::Dye(uint8 Seat)
{
	DyedSeat = Seat;
	if (Kin && !Kin->Dress(Body, Seat)) UE_LOG(LogCalyx, Warning, TEXT("Seeker %u kept the base look because her face or hair did not load."), uint32(Seat));
	Tint(Cloth, Seat);
}

void USeekerAppearanceComponent::Tint(UMaterialInstanceDynamic* Fabric, int32 Dye)
{
	if (!Fabric) return;
	const int32 Count = UE_ARRAY_COUNT(Dyes);
	const FSeekerDye& Kit = Dyes[Dye % Count];
	// Past the last dye the wools repeat in another weave, so all twenty seats stay distinct.
	const int32 Weave = (Kit.Weave + Dye / Count) % 3;
	const auto Colour = [Fabric](const TCHAR* Name, uint32 Hex)
	{
		Fabric->SetVectorParameterValue(Name, FLinearColor::FromSRGBColor(FColor(uint8(Hex >> 16), uint8(Hex >> 8), uint8(Hex))));
	};
	Colour(TEXT("Wool"), Kit.Wool);
	Colour(TEXT("Second"), Kit.Second);
	Colour(TEXT("Shade"), Kit.Shade);
	Colour(TEXT("Trim"), Kit.Trim);
	Colour(TEXT("Paint"), Kit.Paint);
	Fabric->SetScalarParameterValue(TEXT("Stripes"), Weave == 1 ? 1.f : 0.f);
	Fabric->SetScalarParameterValue(TEXT("Bands"), Weave == 2 ? 1.f : 0.f);
}

void USeekerAppearanceComponent::TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function)
{
	Super::TickComponent(Dt, Type, Function);
	if (!Drape || !Cloth) return;
	// The seat has no notification of its own and can arrive after this character, or change when a friend rejoins.
	if (const ACalyxCharacter* Wearer = Cast<ACalyxCharacter>(GetOwner()); Wearer && !Profile.bActive && Wearer->Seat != DyedSeat) Dye(Wearer->Seat);
	if (SizedBuild != Build() && GetOwner()->GetGameTimeSinceCreation() > 0.2f) SizeGear(); // the armory hangs its quiver in the first frames
	if (!Body || !Body->WasRecentlyRendered(0.5f)) { Swing = SwingSpeed = CapeAt = CapeSpeed = FVector::ZeroVector; return; }

	// Loose hems trail the run on a damped spring. The material moves them by this much at the hem and not at all where they are pinned.
	const FVector Velocity = GetOwner()->GetVelocity(), Ahead = GetOwner()->GetActorForwardVector();
	FVector Goal = (-0.034f * Velocity).GetClampedToMaxSize(20.f);
	Goal.Z = FMath::Clamp(Goal.Z, -4.f, 8.f) + 0.25f * Goal.Size2D();
	Goal -= Ahead * FMath::Max(0.f, float(Goal | Ahead) - 2.f); // backing away must not push the tails through her legs
	const float Step = FMath::Min(Dt, 1.f / 30.f);
	SwingSpeed += ((Goal - Swing) * 70.f - SwingSpeed * 9.f) * Step;
	Swing = (Swing + SwingSpeed * Step).GetClampedToMaxSize(26.f);
	Cloth->SetVectorParameterValue(TEXT("Swing"), FLinearColor(Swing));

	// The cape is skinned to the upper arm and would copy each swing of it like a plate. Its hem comes late instead, gives up the
	// lift that the belt tails get, and hangs lower the further the arm is raised.
	const FTransform Upper = Driver->GetSocketTransform(TEXT("upperarm_l"));
	const FVector Along = (Driver->GetSocketLocation(TEXT("lowerarm_l")) - Upper.GetLocation()).GetSafeNormal();
	const FVector Arm = Upper.GetLocation() + Along * 28.f - GetOwner()->GetActorLocation();
	if (CapeAt.IsZero()) CapeAt = Arm;
	CapeSpeed += ((Arm - CapeAt) * 196.f - CapeSpeed * 16.f) * Step;
	CapeAt = Arm + (CapeAt + CapeSpeed * Step - Arm).GetClampedToMaxSize(16.f);
	const FVector Late = CapeAt - Arm - FVector(0, 0, FMath::Max(Swing.Z, 0.f) + 12.f * FMath::Clamp(1.f + float(Along.Z), 0.f, 1.f));
	Cloth->SetVectorParameterValue(TEXT("Cape"), FLinearColor(Late));
	if (Wardrobe) Wardrobe->Sway(Swing);
}

USkeletalMeshComponent* USeekerAppearanceComponent::Wear(USkeletalMesh* Asset, FName Name)
{
	USkeletalMeshComponent* Part = NewObject<USkeletalMeshComponent>(GetOwner(), Name, RF_Transient);
	Part->SetSkeletalMeshAsset(Asset);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetGenerateOverlapEvents(false);
	Part->SetCanEverAffectNavigation(false);
	Part->bIgnoreLeaderPoseComponentLOD = true; // the driver is pinned to its best level, this one may drop detail with distance
	Part->SetupAttachment(Driver);
	Part->RegisterComponent();
	Part->SetLeaderPoseComponent(Driver);
	return Part;
}

void USeekerAppearanceComponent::HidePlaceholderArmour()
{
	// The stand-in guard overlaps the shoulder plates. Both coats cover the satchel at the hip.
	TInlineComponentArray<UStaticMeshComponent*> Gear(GetOwner());
	for (UStaticMeshComponent* Piece : Gear)
	{
		if (Piece->GetFName() == TEXT("Pauldron")) Piece->SetVisibility(false);
		else if (Piece->GetFName() == TEXT("Satchel")) Piece->SetVisibility(!Profile.bActive || Profile.Chest == 0);
	}
}

/** Gear hung on the trunk moves out with a fuller back, but a bow or a satchel must not stretch with it. */
void USeekerAppearanceComponent::SizeGear()
{
	SizedBuild = Build();
	const FVector Trunk = CalyxGirth(TEXT("spine_03"), SizedBuild);
	TInlineComponentArray<UStaticMeshComponent*> Gear(GetOwner());
	for (UStaticMeshComponent* Piece : Gear)
	{
		const FString Name = Piece->GetName();
		const bool bQuiver = Name == TEXT("Quiver") || Name.StartsWith(TEXT("ArmoryQuiver"));
		if (!bQuiver && Name != TEXT("Bow") && Name != TEXT("Spear") && Name != TEXT("Satchel")) continue;
		Piece->SetUsingAbsoluteScale(SizedBuild != 1);
		// The quiver wears enamel that belongs to the drape and grows with the back. It leans, so most of the width goes to its side and a little to its length.
		if (bQuiver) Piece->SetRelativeScale3D(FVector(Trunk.Y, FMath::Lerp(1.0, Trunk.Z, 0.8), FMath::Lerp(1.0, Trunk.Z, 0.2)));
	}
}
