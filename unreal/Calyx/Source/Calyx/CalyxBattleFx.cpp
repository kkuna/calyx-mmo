#include "CalyxBattleFx.h"
#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxRoleMoveRules.h"
#include "CalyxSupportComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HuntPlayerComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "ReachMachine.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "TextureResource.h"
#include "WestReach.h"

namespace BattleFx
{
// Linear colours. Turquoise shelters or strikes for the players. Nothing here uses the red and ember of a machine's warning.
const FLinearColor Arc(0.14f, 0.9f, 1.05f), Flame(1.35f, 0.4f, 0.06f), Ice(0.36f, 0.78f, 1.25f), Jade(0.62f, 1.f, 0.8f), Gold(1.2f, 0.74f, 0.2f), Pale(0.85f, 0.84f, 0.74f);

// Kinds, as the shaders number them. Floats, because that is how they are sent
constexpr float DomeKind = 0, WardKind = 1;
constexpr float EdgeKind = 0, TauntKind = 1, SlamKind = 2;
constexpr float PlainTape = 0, FireTape = 1, FrostTape = 2, TearTape = 3, VolleyTape = 4, LungeTape = 5;
constexpr float SteelBurst = 0, FireBurst = 1, FrostBurst = 2, TearBurst = 3, ArrowBurst = 4, HoldBurst = 5;

// The height map: one value every 70 cm, from a corner behind the far end of the western valley. LIFT in scripts/battlefx_import.py
// holds the same corner and size. Rings reach 650 cm past whoever stands at the edge, so the map runs 7.5 m beyond it.
constexpr float HeightCell = 70.f;
constexpr int32 HeightCellsX = 280, HeightCellsY = 160;
constexpr float HeightWest = -14000.f, HeightNorth = -5600.f;
static_assert(HeightWest <= -WestReach::Extension - WestReach::Radius - 685.f && HeightNorth <= -WestReach::Radius - 685.f);
static_assert(HeightWest + HeightCellsX * HeightCell >= WestReach::Radius + 685.f && HeightNorth + HeightCellsY * HeightCell >= WestReach::Radius + 685.f);
constexpr float DomeClose = 0.45f;      // how long a dome that is cut short takes to go
constexpr float OtherLevel = 0.65f;     // other players' strikes and arrows, next to one's own
constexpr int32 MaxLamps = 6;           // lit at once in one world
constexpr float BusySec = 0.6f;         // how long a strike counts towards the crowd
constexpr float SightCm = 7000.f, LampSightCm = 3500.f;

// Drawn by every character alike, so there is one of each. The components keep them alive.
TWeakObjectPtr<UTexture2D> SharedHeights;
TWeakObjectPtr<UMaterialInstanceDynamic> SharedGround;
TArray<TWeakObjectPtr<UCalyxBattleFx>> Live;

UTexture2D* MakeHeights()
{
	UTexture2D* Map = UTexture2D::CreateTransient(HeightCellsX, HeightCellsY, PF_FloatRGBA);
	if (!Map) return nullptr;
	Map->SRGB = false;
	Map->Filter = TF_Bilinear;
	Map->AddressX = Map->AddressY = TA_Clamp;
	Map->NeverStream = true;
	FTexture2DMipMap& Mip = Map->GetPlatformData()->Mips[0];
	FFloat16Color* Out = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 J = 0; J < HeightCellsY; ++J)
		for (int32 I = 0; I < HeightCellsX; ++I)
			*Out++ = FFloat16Color(FLinearColor(ReachTraversal::SurfaceZ(FVector2D(HeightWest + (I + 0.5f) * HeightCell, HeightNorth + (J + 0.5f) * HeightCell)), 0, 0, 1));
	Mip.BulkData.Unlock();
	Map->UpdateResource();
	return Map;
}
}

UCalyxBattleFx::UCalyxBattleFx() { PrimaryComponentTick.bCanEverTick = false; } // the owner calls Present

bool UCalyxBattleFx::Build()
{
	if (bReady) { Now = GetWorld()->GetTimeSeconds(); return true; }
	if (bTried || !GetWorld() || !GetOwner() || !GetOwner()->GetRootComponent() || !IsRegistered()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return false;

	for (const TCHAR* Name : { TEXT("Ground"), TEXT("Dome"), TEXT("Streak"), TEXT("Burst") })
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/BattleFx/SM_BattleFx%s.SM_BattleFx%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh || !Mesh->GetMaterial(0))
		{
			static bool bSaid = false;
			if (!bSaid) UE_LOG(LogCalyx, Warning, TEXT("Combat effects: nothing to draw under /Game/Hunt/BattleFx. Run scripts/battlefx_import.py."));
			bSaid = true;
			return false;
		}
		Meshes.Add(Mesh);
	}
	Heights = BattleFx::SharedHeights.Get();
	if (!Heights) BattleFx::SharedHeights = Heights = BattleFx::MakeHeights();
	GroundLook = BattleFx::SharedGround.Get();
	if (!GroundLook)
	{
		BattleFx::SharedGround = GroundLook = UMaterialInstanceDynamic::Create(Meshes[0]->GetMaterial(0), GetTransientPackage());
		if (GroundLook && Heights) GroundLook->SetTextureParameterValue(TEXT("Heights"), Heights);
	}
	Pieces.SetNum(PieceCount);
	BattleFx::Live.RemoveAll([](const TWeakObjectPtr<UCalyxBattleFx>& Fx) { return !Fx.IsValid(); });
	BattleFx::Live.Add(this);
	bReady = true;
	Now = GetWorld()->GetTimeSeconds();
	return true;
}

// ---------------------------------------------------------------- pieces

int32 UCalyxBattleFx::Free(int32 First, int32 Count) const
{
	int32 Best = First;
	for (int32 I = First + 1; I < First + Count; ++I) if (Until[I] < Until[Best]) Best = I;
	return Best;
}

void UCalyxBattleFx::Hide(int32 Piece)
{
	Until[Piece] = 0;
	if (Pieces[Piece]) Pieces[Piece]->SetVisibility(false);
}

void UCalyxBattleFx::Show(int32 Piece, const FTransform& Where, const FLook& Look)
{
	TObjectPtr<UStaticMeshComponent>& C = Pieces[Piece];
	if (!C)
	{
		const int32 Mesh = Piece < Dome ? 0 : Piece < Streak ? 1 : Piece < Burst ? 2 : 3;
		C = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Meshes[Mesh]);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->CanCharacterStepUpOn = ECB_No;
		C->SetCastShadow(false);
		C->SetAffectDistanceFieldLighting(false);
		C->bAffectDynamicIndirectLighting = false;
		C->SetReceivesDecals(false);
		C->SetTranslucentSortPriority(Mesh); // the ground first, sparks over everything
		if (Piece != DomeEdge && Piece != Dome && Piece != CircleEdge && Piece != FireEdge) C->SetCullDistance(Mesh == 2 ? 12000.f : 9000.f);
		if (Mesh == 0 && GroundLook) C->SetMaterial(0, GroundLook);
		if (Piece == Ward || Piece == Bark) // these travel with the character
		{
			C->SetupAttachment(GetOwner()->GetRootComponent());
			C->SetUsingAbsoluteRotation(true);
			C->SetUsingAbsoluteScale(true);
		}
		C->SetVisibility(false);
		C->RegisterComponent();
	}
	if (Piece == Ward || Piece == Bark) C->SetRelativeTransform(Where);
	else C->SetWorldTransform(Where);
	C->SetCustomPrimitiveDataVector4(0, FVector4(Now - Look.Late, Look.Life, FMath::Frac(Now * 7.31 + Piece * 0.377), Look.Level));
	C->SetCustomPrimitiveDataVector4(4, FVector4(Look.Hue.R, Look.Hue.G, Look.Hue.B, Look.Kind));
	C->SetCustomPrimitiveDataVector4(8, Look.X);
	C->SetVisibility(true);
	Born[Piece] = Now - Look.Late;
	Sent[Piece] = Look;
	Until[Piece] = Born[Piece] + Look.Life + Look.Fade;
}

FVector UCalyxBattleFx::Feet() const
{
	const AActor* Owner = GetOwner();
	return Owner->GetActorLocation() - FVector(0, 0, Owner->GetSimpleCollisionHalfHeight());
}

bool UCalyxBattleFx::InSight(const FVector& At, float Reach) const
{
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	return !Viewer || !Viewer->PlayerCameraManager || FVector::DistSquared(Viewer->PlayerCameraManager->GetCameraLocation(), At) < FMath::Square((double)Reach);
}

float UCalyxBattleFx::Floor(const FVector& At, bool& bTerrain) const
{
	const float Land = ReachTraversal::SurfaceZ(FVector2D(At));
	FHitResult Hit;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(CalyxBattleFx), false, GetOwner());
	const bool bHit = GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 30), At - FVector(0, 0, 260), FCollisionObjectQueryParams(ECC_WorldStatic), Query);
	bTerrain = !bHit || FMath::Abs(Hit.ImpactPoint.Z - Land) < 30.f;
	return bTerrain ? Land : Hit.ImpactPoint.Z; // on the relay's plinth or a fallen block the ring lies flat
}

void UCalyxBattleFx::ShowGround(int32 Piece, const FVector& At, float Yaw, float ReachCm, FLook Look)
{
	bool bTerrain = true;
	const float Z = Floor(At, bTerrain);
	Look.X.X = Z;
	Look.X.Y = bTerrain ? 1 : 0;
	Look.X.Z = ReachCm;
	Show(Piece, FTransform(FRotator(0, Yaw, 0), FVector(At.X, At.Y, Z), FVector(ReachCm / 100, ReachCm / 100, 1)), Look);
}

void UCalyxBattleFx::ShowStreak(const FVector& From, const FVector& To, FLook Look, float TailCm, float LeadCm)
{
	const FVector Way = To - From;
	const double Length = Way.Size();
	if (Length < 10) return;
	Look.X.X = FMath::Min(1.0, TailCm / Length);
	Look.X.Z = Look.Fade;
	Look.X.W = FMath::Min(1.0, LeadCm / Length);
	Show(Free(Streak, Ray - Streak), FTransform(FRotationMatrix::MakeFromX(Way).ToQuat(), From, FVector(Length / 100, 1, 1)), Look);
}

void UCalyxBattleFx::ShowBurst(const FVector& At, const FVector& Normal, const FLinearColor& Hue, float Kind, float Life, float Size, bool bWeak, float Level)
{
	FLook Look{ Hue, Kind, Life };
	const APawn* Pawn = Cast<APawn>(GetOwner());
	Look.Level = Level >= 0 ? Level : Pawn && Pawn->IsLocallyControlled() ? 1.f : BattleFx::OtherLevel;
	Look.X = FVector4(Size, bWeak ? 1 : 0, 0, 0);
	Show(Free(Burst, PieceCount - Burst), FTransform(FRotationMatrix::MakeFromZ(Normal).ToQuat(), At, FVector(Kind == BattleFx::TearBurst ? 1.6f : 1.f)), Look);
}

// ---------------------------------------------------------------- every tick

void UCalyxBattleFx::Present(float, ECalAction Action, float ActionAge, float DomeTimeLeft, FVector DomeCenter, float ShieldTimeLeft)
{
	if (!Build()) return;
	for (int32 I = 0; I < PieceCount; ++I) if (Until[I] > 0 && Now >= Until[I]) Hide(I);

	if (!CalyxWeapons::IsValid(Action) || Action == ECalAction::None || !(ActionAge >= 0)) LastAction = ECalAction::None;
	else
	{
		// The same action again counts as new once its age has clearly gone back. A corrected clock only nudges it.
		if (Action != LastAction || ActionAge < LastAge - 0.25f) { ActionFrom = Feet(); bStruck = false; bFresh = true; }
		LastAction = Action;
		LastAge = ActionAge;
		const float Late = ActionAge - CalyxWeapons::Get(Action).WindupSec;
		if (Action < ECalAction::MaulSwing && !bStruck && Late >= 0) // PresentKits times the rest
		{
			bStruck = true;
			if (Late < 0.35f) Strike(Action, Late); // otherwise it was over before this client saw it
		}
	}
	UpdateDome(DomeTimeLeft, DomeCenter);
	UpdateShell(Ward, WardShell, ShieldTimeLeft, BattleFx::Arc, FVector(0.66, 0.66, 1.05));
	if (bTearHeld && Now >= TearDue) BlowTear();
	UpdateLight();
}

void UCalyxBattleFx::Strike(ECalAction Action, float Late)
{
	const FCalMove& Move = CalyxWeapons::Get(Action);
	const FVector At = Feet();
	if (!InSight(At, BattleFx::SightCm)) return;
	Busy = Now + BattleFx::BusySec;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const float Yaw = GetOwner()->GetActorRotation().Yaw;
	FLook Look{ BattleFx::Arc };
	Look.Late = Late;
	Look.Level = Pawn && Pawn->IsLocallyControlled() ? 1.f : BattleFx::OtherLevel;
	if (Action == ECalAction::Taunt)
	{
		Look.Kind = BattleFx::TauntKind;
		Look.Life = 0.75f;
		ShowGround(Free(Wave, Dome - Wave), At, Yaw, Move.RadiusCm, Look);
	}
	else if (Action == ECalAction::Slam)
	{
		Look.Kind = BattleFx::SlamKind;
		Look.Life = 1.f;
		Look.X.W = FMath::DegreesToRadians(Move.HalfAngleDeg);
		ShowGround(Free(Wave, Dome - Wave), At, Yaw, Move.ReachCm, Look);
	}
	else if (Action == ECalAction::Lunge)
	{
		// From where the lunge began, if it carried the character, to the point of the spear.
		const FVector Ahead = FRotator(0, Yaw, 0).Vector(), Right(-Ahead.Y, Ahead.X, 0);
		const double Carried = FVector::Dist2D(ActionFrom, At);
		const FVector From = (Carried > 40 && Carried < 700 ? ActionFrom : At) - Ahead * 20, To = At + Ahead * Move.ReachCm;
		Look.Kind = BattleFx::LungeTape;
		Look.Life = 0.07f;
		Look.Fade = 0.26f;
		Look.X.Y = 30;
		ShowStreak(From + FVector(0, 0, 125), To + FVector(0, 0, 125), Look, 1e6f, 0);
		// Two low trails beside the feet. They are what the player behind the spear sees.
		Look.X.Y = 13;
		for (const double Side : { -42.0, 42.0 }) ShowStreak(From + Right * Side + FVector(0, 0, 38), To - Ahead * 90 + Right * Side * 0.4 + FVector(0, 0, 55), Look, 1e6f, 0);
	}
}

// ---------------------------------------------------------------- shelter

void UCalyxBattleFx::UpdateDome(float TimeLeft, const FVector& Center)
{
	const FCalMove& Move = CalyxWeapons::Get(ECalAction::Dome);
	FLook Look{ BattleFx::Arc };
	Look.Life = Move.FieldDurationSec;
	if (TimeLeft > 0 && FMath::IsFinite(TimeLeft) && !Center.ContainsNaN())
	{
		// Worked back from its end, so someone who arrives late finds it already standing.
		const double End = Now + FMath::Min(TimeLeft, Move.FieldDurationSec);
		if (!bDomeUp || FVector::DistSquared(Center, DomeAt) > FMath::Square(30.0) || FMath::Abs(End - DomeEnd) > 0.25)
		{
			bDomeUp = true;
			DomeAt = Center;
			DomeEnd = End;
			Look.Late = Now + Move.FieldDurationSec - End;
			ShowGround(DomeEdge, Center, 0, Move.RadiusCm, Look);
			ShownQuiet = 1;
			Look.X = FVector4(1, 0, 0, 0);
			Show(Dome, FTransform(FQuat::Identity, Pieces[DomeEdge]->GetComponentLocation(), FVector(Move.RadiusCm / 100)), Look);
		}
	}
	else if (bDomeUp)
	{
		bDomeUp = false;
		if (DomeEnd - Now > BattleFx::DomeClose) // taken down early: it closes as it always does, only now
		{
			for (const int32 Piece : { (int32)DomeEdge, (int32)Dome })
			{
				Pieces[Piece]->SetCustomPrimitiveDataFloat(0, Now + BattleFx::DomeClose - Move.FieldDurationSec);
				Until[Piece] = Now + BattleFx::DomeClose;
			}
			DomeEnd = Now + BattleFx::DomeClose;
		}
	}
	if (Until[Dome] <= 0) return;
	// Several domes at once each give up some of their light, and together stay clear enough to fight in.
	int32 Domes = 0;
	for (const TWeakObjectPtr<UCalyxBattleFx>& Fx : BattleFx::Live) Domes += Fx.IsValid() && Fx->GetWorld() == GetWorld() && Fx->Until[Dome] > Now ? 1 : 0;
	const float Quiet = FMath::Max(0.4f, 1 / FMath::Sqrt((float)FMath::Max(1, Domes)));
	if (Quiet == ShownQuiet) return;
	ShownQuiet = Quiet;
	Pieces[Dome]->SetCustomPrimitiveDataFloat(8, Quiet);
}

void UCalyxBattleFx::UpdateShell(int32 Piece, FShell& Shell, float TimeLeft, const FLinearColor& Hue, const FVector& Size)
{
	bool bShow = FMath::IsFinite(TimeLeft) && TimeLeft > (Shell.bUp ? 0.f : 0.1f);
	// A dome already says that everyone inside is safe.
	if (bShow)
		for (const TWeakObjectPtr<UCalyxBattleFx>& Fx : BattleFx::Live)
			if (Fx.IsValid() && Fx->bDomeUp && Fx->GetWorld() == GetWorld() && FVector::DistSquared2D(Fx->DomeAt, GetOwner()->GetActorLocation()) < FMath::Square((double)CalyxWeapons::Get(ECalAction::Dome).RadiusCm)) { bShow = false; break; }
	if (!bShow)
	{
		if (Shell.bUp) Hide(Piece);
		Shell.bUp = false;
		return;
	}
	const double End = Now + TimeLeft;
	if (Shell.bUp && FMath::Abs(End - Shell.End) < 0.25) return;
	if (!Shell.bUp) Shell.Start = Now;
	Shell.bUp = true;
	Shell.End = End;
	FLook Look{ Hue, BattleFx::WardKind, (float)(End - Shell.Start) };
	Look.Late = Now - Shell.Start;
	Look.X = FVector4(1, 0, 0, 0);
	Show(Piece, FTransform(FQuat::Identity, FVector(0, 0, -4), Size), Look);
}

// ---------------------------------------------------------------- arrows and hits

void UCalyxBattleFx::Arrow(ECalAction Action, FVector Start, FVector End, float Flight)
{
	if (!Build() || Start.ContainsNaN() || End.ContainsNaN() || !FMath::IsFinite(Flight)) return;
	if (!InSight(Start, BattleFx::SightCm) && !InSight(End, BattleFx::SightCm)) return;
	if (Action >= ECalAction::MaulSwing) { KitShot(Action, Start, End, Flight); return; }
	Busy = Now + BattleFx::BusySec;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	FLook Look{ BattleFx::Pale, BattleFx::PlainTape, FMath::Max(Flight, 0.02f) }; // ACalyxArrow's own shortest flight
	Look.Level = Pawn && Pawn->IsLocallyControlled() ? 1.f : BattleFx::OtherLevel;
	Look.Fade = 0.18f;
	float Wide = 2, Tail = 220;
	switch (Action)
	{
	case ECalAction::Fire: Look.Hue = BattleFx::Flame; Look.Kind = BattleFx::FireTape; Wide = 13; Tail = 420; break;
	case ECalAction::Frost: Look.Hue = BattleFx::Ice; Look.Kind = BattleFx::FrostTape; Wide = 11; Tail = 420; break;
	case ECalAction::Tear: Look.Hue = BattleFx::Jade; Look.Kind = BattleFx::TearTape; Wide = 11; Tail = 420; break;
	case ECalAction::Volley: Look.Hue = BattleFx::Gold; Look.Kind = BattleFx::VolleyTape; Wide = 4.5f; Tail = 300; break;
	default: break;
	}
	Look.X.Y = Wide;
	ShowStreak(Start, End, Look, Tail, 58); // the arrow's origin is its nock, 58 cm behind the point
	if (Wide > 10) Light(Start, End, Look.Life, Look.Hue);
}

void UCalyxBattleFx::Impact(ECalAction Action, FVector At, FVector Normal, bool bWeak)
{
	if (!Build() || At.ContainsNaN() || Normal.ContainsNaN()) return;
	Normal = Normal.GetSafeNormal(UE_SMALL_NUMBER, (GetOwner()->GetActorLocation() - At).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
	if (Action >= ECalAction::MaulSwing) { KitHit(Action, At, Normal, bWeak); return; }
	if (Action == ECalAction::Tear)
	{
		// The head takes hold, hums, and goes off. A second call for the blast itself lands on the same one.
		if (Now < TearDue + 0.35 && FVector::DistSquared(At, TearAt) < FMath::Square(150.0))
		{
			if (bTearHeld) BlowTear();
			return;
		}
		if (bTearHeld) BlowTear();
		const float Delay = CalyxWeapons::Get(ECalAction::Tear).BlastDelaySec;
		TearAt = At;
		TearDue = Now + Delay;
		bTearHeld = true;
		if (InSight(At, BattleFx::SightCm)) ShowBurst(At, Normal, BattleFx::Jade, BattleFx::HoldBurst, FMath::Max(Delay, 0.1f), 1, bWeak);
		return;
	}
	if (!InSight(At, BattleFx::SightCm)) return;
	switch (Action)
	{
	case ECalAction::Fire: ShowBurst(At, Normal, BattleFx::Flame, BattleFx::FireBurst, 0.7f, 1, bWeak); Light(At, At, 0, BattleFx::Flame); break;
	case ECalAction::Frost: ShowBurst(At, Normal, BattleFx::Ice, BattleFx::FrostBurst, 0.85f, 1, bWeak); Light(At, At, 0, BattleFx::Ice); break;
	case ECalAction::Arrow: ShowBurst(At, Normal, BattleFx::Pale, BattleFx::ArrowBurst, 0.35f, 0.8f, bWeak); break;
	case ECalAction::Volley: ShowBurst(At, Normal, BattleFx::Gold, BattleFx::ArrowBurst, 0.35f, 1, bWeak); break;
	case ECalAction::Thrust3: case ECalAction::Lunge: case ECalAction::Slam: ShowBurst(At, Normal, BattleFx::Arc, BattleFx::SteelBurst, 0.42f, 1.2f, bWeak); break;
	default: ShowBurst(At, Normal, BattleFx::Arc, BattleFx::SteelBurst, 0.36f, Action == ECalAction::Taunt ? 0.6f : 0.85f, bWeak); break;
	}
}

void UCalyxBattleFx::BlowTear()
{
	bTearHeld = false;
	TearDue = FMath::Min(TearDue, Now);
	if (!InSight(TearAt, BattleFx::SightCm)) return;
	ShowBurst(TearAt, FVector::UpVector, BattleFx::Jade, BattleFx::TearBurst, 0.6f, 1, false);
	Light(TearAt, TearAt, 0, BattleFx::Jade);
}

// ---------------------------------------------------------------- one small light

void UCalyxBattleFx::Light(const FVector& From, const FVector& To, float Travel, const FLinearColor& Hue)
{
	if (!InSight(From, BattleFx::LampSightCm)) return;
	if (LampEnd <= Now)
	{
		int32 Lit = 0;
		for (const TWeakObjectPtr<UCalyxBattleFx>& Fx : BattleFx::Live) Lit += Fx.IsValid() && Fx->GetWorld() == GetWorld() && Fx->LampEnd > Now ? 1 : 0;
		if (Lit >= BattleFx::MaxLamps) return;
	}
	if (!Lamp)
	{
		Lamp = NewObject<UPointLightComponent>(GetOwner(), NAME_None, RF_Transient);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetCastShadows(false);
		Lamp->SetIntensityUnits(ELightUnits::Candelas);
		Lamp->SetIntensity(0);
		Lamp->SetAttenuationRadius(380.f);
		Lamp->SetVisibility(false);
		Lamp->RegisterComponent();
	}
	LampFrom = From;
	LampTo = To;
	LampTravel = Travel;
	LampHue = Hue;
	LampStart = Now;
	LampEnd = Now + Travel + 0.22;
	Lamp->SetLightColor(Hue.GetClamped(0.f, 1.f));
	UpdateLight();
	Lamp->SetVisibility(true);
}

void UCalyxBattleFx::UpdateLight()
{
	if (!Lamp || LampEnd <= 0) return;
	if (Now >= LampEnd) { LampEnd = 0; Lamp->SetVisibility(false); return; }
	const double Age = Now - LampStart, Fade = FMath::Clamp((LampEnd - Now) / 0.22, 0.0, 1.0);
	Lamp->SetWorldLocation(LampTravel > 0 ? FMath::Lerp(LampFrom, LampTo, FMath::Min(1.0, Age / LampTravel)) : LampTo);
	Lamp->SetIntensity((LampTravel > 0 ? 9.f : 26.f) * Fade * Fade);
}

void UCalyxBattleFx::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UStaticMeshComponent* C : Pieces) if (IsValid(C)) C->DestroyComponent();
	if (IsValid(Lamp)) Lamp->DestroyComponent();
	Pieces.Reset();
	Meshes.Reset();
	Lamp = nullptr;
	Heights = nullptr;
	GroundLook = nullptr;
	bReady = false;
	bTried = true;
	BattleFx::Live.RemoveAll([this](const TWeakObjectPtr<UCalyxBattleFx>& Fx) { return !Fx.IsValid() || Fx.Get() == this; });
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

#include "CalyxRoleFx.inl"
