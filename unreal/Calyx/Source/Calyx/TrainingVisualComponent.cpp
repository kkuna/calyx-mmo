#include "TrainingVisualComponent.h"
#include "Calyx.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "ReachTraversal.h"
#include "TextureResource.h"

// RIG BEGIN  (scripts/training_check.py compiles everything between these markers on its own and compares it with the browser's)
/** rig.ts and motion.ts, line for line where it matters. Metres in the browser's frame: +Z forward, +X its right, +Y up. */
struct FAutomatonRig
{
	enum EBone : int32 { Leg = 1, Hip = 4, Spring, Trunk, Crown, Petal, Lamp = 14, Reel, Arm, Haul = 18, Rope = 20, Stone = 22, Sash = 24, NumBones };
	static constexpr double Stride = 0.66, HipY = 0.55, TrunkY = 0.74, NeckY = 1.69, WeakY = 1.93, ReelY = 1.13, ReelZ = -0.5;
	static constexpr double ArmX = 0.43, ArmY = 1.49, ArmZ = -0.13, ArmOut = 0.76, ArmHorn = 0.2, Cord = 0.43, StoneR = 0.13;
	static constexpr double ArmRest = -0.5, ArmRaised = 1.12, ArmStruck = -1.3, DropMs = 150, MaxLean = 0.085;

	struct FSpringy
	{
		double Stiffness, Damping, Limit, Value = 0, Speed = 0;
		FSpringy(double S, double D, double L) : Stiffness(S), Damping(D), Limit(L) {}
		void Step(double Dt, double Rest = 0)
		{
			Speed += ((Rest - Value) * Stiffness - Speed * Damping) * Dt;
			Value += Speed * Dt;
			const double Edge = Limit + FMath::Abs(Rest);
			if (FMath::Abs(Value) > Edge) { Value = Value < 0 ? -Edge : Edge; Speed *= -0.25; }
		}
		void Clear() { Value = Speed = 0; }
	};
	/** A lasting event seen only through its age. It counts again once it starts clearly later than the last one. */
	struct FOccurrence
	{
		double Start = -1e9;
		bool IsNew(double Now, double Age)
		{
			if (Age < 0 || Now - Age <= Start + 0.08) return false;
			Start = Now - Age;
			return Age < 0.5;
		}
	};

	FSpringy LeanZ{ 210, 11, MaxLean }, LeanX{ 210, 11, MaxLean }, Twist{ 95, 7.5, 0.5 }, Squat{ 420, 17, 0.075 }, NodZ{ 520, 15, 0.16 }, NodX{ 520, 15, 0.16 };
	double ArmTurn = ArmRest, ReelTurn = 0, Open = 0.42, LampOn = 1, Anger = 0, Cell = 0.5, Flash = 0, Slump = 0, Warning = -1, SinceStrike = 99, Clock = 0, Wake = 0;
	bool bExposed = false, bSpent = false;
	// the ground telegraph
	double Reach = 0, Alarm = 0, Wave = 99;
	FOccurrence Pulse, Blow;
	FVector Travel = FVector(0, 0, -1);
	double Power = 1;
	bool bCrown = false;

	double FootZ[3] = {}, FloorZ[2] = {};   // ground under each foot and each stone, from the post
	FTransform Bones[NumBones];
	FVector Stones[2] = { FVector(-1.1, 0.7, ArmZ), FVector(1.1, 0.7, ArmZ) }, Before[2] = { FVector(-1.1, 0.7, ArmZ), FVector(1.1, 0.7, ArmZ) };
	double Sway = 0, SwaySpeed = 0;

	static double Clamp01(double V) { return V < 0 ? 0 : V > 1 ? 1 : V; }
	static double Ease(double T) { return T * T * (3 - 2 * T); }
	static double Damp(double From, double To, double Rate, double Dt) { return From + (To - From) * (1 - FMath::Exp(-Rate * Dt)); }
	static double Bearing(int32 Foot) { return Foot == 0 ? -0.72 : Foot == 1 ? 0.72 : UE_DOUBLE_PI; }
	static FVector FootAt(int32 Foot) { return FVector(FMath::Sin(Bearing(Foot)) * Stride, 0, FMath::Cos(Bearing(Foot)) * Stride); }

	/** A blow along (X, Z). Power 1 is an ordinary arrow. */
	void Hit(double X, double Z, double Strength, bool bWeak)
	{
		const double K = FMath::Min(2.6, Strength), L = FMath::Sqrt(X * X + Z * Z), D = L > 1e-6 ? L : 1;
		LeanX.Speed += X / D * 0.85 * K;
		LeanZ.Speed += Z / D * 0.85 * K;
		Twist.Speed += (X / D * 1.6 + 0.5) * K * (bWeak ? 0.5 : 1);
		Squat.Speed -= 0.34 * K;
		NodX.Speed += X / D * (bWeak ? 3.4 : 1.3) * K;
		NodZ.Speed += Z / D * (bWeak ? 3.4 : 1.3) * K;
		Flash = FMath::Min(1.0, Flash + (bWeak ? 1 : 0.45));
		if (bWeak) Open = FMath::Min(1.15, Open + 0.5);
	}
	void Strike() { SinceStrike = 0; ArmTurn = ArmStruck; Warning = -1; Squat.Speed -= 1.5; }

	void Update(double Dt)
	{
		Clock += Dt;
		SinceStrike += Dt;
		if (Warning >= 0) Warning = FMath::Max(0.0, Warning - Dt * 1000);
		const double Was = ArmTurn;
		const bool bWinding = Warning >= 0 && !bSpent;
		if (bSpent) ArmTurn = Damp(ArmTurn, -1.25 + (1.25 + ArmRest) * Ease(Wake), 7, Dt); // the ratchet lets go, then hauls level again
		else if (bWinding)
		{
			if (Warning > DropMs)
			{
				// Hauled up in pawl-clicks, then held shaking at the top.
				const double K = Clamp01(1 - (Warning - 380) / 770), Click = K * 7, Whole = (double)(int32)Click;
				const double Notch = (Whole + Ease(Clamp01((Click - Whole) * 1.7))) / 7;
				ArmTurn = Damp(ArmTurn, ArmRest + (ArmRaised - ArmRest) * FMath::Min(1.0, Notch) + (K >= 1 ? FMath::Sin(Clock * 74) * 0.014 : 0), 26, Dt);
			}
			else { const double T = 1 - Warning / DropMs; ArmTurn = FMath::Min(ArmTurn, ArmRaised + (ArmStruck - ArmRaised) * T * T); }
		}
		else if (SinceStrike > 0.16) ArmTurn = Damp(ArmTurn, ArmRest + FMath::Sin(Clock * 0.9) * 0.018, 3.4, Dt);
		ReelTurn += (ArmTurn - Was) * 5.2 + Dt * 0.12;

		Anger = Damp(Anger, bWinding ? 0.45 + 0.55 * Clamp01(1 - Warning / 1150) : 0, bWinding ? 16 : 5, Dt);
		Cell = Damp(Cell, bSpent ? 0.08 + 0.9 * Wake : bWinding ? 1.7 : 0.55, 6, Dt);
		Slump = Damp(Slump, bSpent ? 1 - Ease(Wake) : 0, bSpent ? 5.5 : 9, Dt);
		Open = Damp(Open, bSpent ? 0.05 + 0.35 * Wake : bExposed ? 1 : 0.42 + FMath::Sin(Clock * 1.15) * 0.035 - Anger * 0.16, bExposed && !bSpent ? 11 : 6, Dt);
		LampOn = Damp(LampOn, bSpent ? 0.04 + Wake * 0.7 : 1 + (bExposed ? 0.65 : 0) + Anger * (0.35 + 0.3 * FMath::Sin(Clock * 26)), 12, Dt);
		Flash *= FMath::Exp(-Dt * 11);
		for (double Left = Dt; Left > 1e-6; Left -= 1.0 / 120)
		{
			const double H = FMath::Min(Left, 1.0 / 120);
			LeanX.Step(H); LeanZ.Step(H); Twist.Step(H, FMath::Sin(Clock * 0.37) * 0.06);
			Squat.Step(H, Anger * 0.03); NodX.Step(H); NodZ.Step(H);
		}
	}
	void Stand() { LeanZ.Clear(); LeanX.Clear(); Twist.Clear(); Squat.Clear(); NodZ.Clear(); NodX.Clear(); Flash = 0; SinceStrike = 99; }

	/** Turns what the server says into motion. Returns with every bone posed. */
	void Present(double Dt, double Charge01, double PulseAge, double Down01, double HitAge, bool bCrownOpen)
	{
		const bool bDown = Down01 > 0.001, bDue = Charge01 > 0 && !bDown;
		if (bSpent && !bDown) Stand();
		bSpent = bDown;
		Wake = Clamp01(1 - Down01);
		bExposed = bCrownOpen;
		const double Left = (1 - Clamp01(Charge01)) * 1150;
		Warning = bDue ? Left + Dt * 1000 : -1; // Update takes this frame off again
		const double Now = Clock + Dt;
		Wave += Dt;
		if (Blow.IsNew(Now, HitAge)) { Hit(Travel.X, Travel.Z, Power, bCrown); Travel = FVector(0, 0, -1); Power = 1; bCrown = false; }
		if (Pulse.IsNew(Now, PulseAge) && !bDown) { Strike(); Alarm = 0; Wave = PulseAge; }
		else
		{
			Alarm = Clamp01(Alarm + Dt * (bDue ? 7 : -6));
			if (bDue) Reach = Clamp01(Charge01);
		}
		Update(Dt);
		Solve(Dt);
	}

	void Place(int32 Bone, int32 Parent, const FVector& At, double Rx = 0, double Ry = 0, double Rz = 0, double Scale = 1)
	{
		const FQuat Q = FQuat(FVector(0, 1, 0), Ry) * FQuat(FVector(1, 0, 0), Rx) * FQuat(FVector(0, 0, 1), Rz);
		if (Parent < 0) { Bones[Bone] = FTransform(Q, At, FVector(Scale)); return; }
		const FTransform& P = Bones[Parent];
		Bones[Bone] = FTransform(P.GetRotation() * Q, P.TransformPosition(At), FVector(Scale));
	}
	/** Lays a bone's own X from A to B. Spans are one metre long and stretch. */
	void Span(int32 Bone, const FVector& A, const FVector& B)
	{
		const FVector X = B - A;
		const double L = X.Size();
		const FVector Z = FMath::Abs(X.Z) > 0.9 * L ? FVector(1, 0, 0) : FVector(0, 0, 1);
		Bones[Bone] = FTransform(FRotationMatrix::MakeFromXZ(X, Z).ToQuat(), A, FVector(L, 1, 1));
	}
	void Solve(double Dt)
	{
		const double Drop = Slump * 0.07 - Squat.Value, Tau = UE_DOUBLE_PI * 2;
		Place(Hip, -1, FVector(0, HipY - Drop * 0.25, 0), LeanZ.Value * 0.3, Twist.Value * 0.25, -LeanX.Value * 0.3);
		for (int32 i = 0; i < 3; ++i)
			Span(Leg + i, FootAt(i) + FVector(0, FootZ[i] + 0.05, 0), Bones[Hip].TransformPosition(FVector(FMath::Sin(Bearing(i)) * 0.15, 0, FMath::Cos(Bearing(i)) * 0.15)));
		Place(Trunk, -1, FVector(0, TrunkY - Drop, 0.05 * Slump), LeanZ.Value + Slump * 0.42, Twist.Value, -LeanX.Value + Slump * 0.07);
		Span(Spring, Bones[Hip].TransformPosition(FVector(0, 0.06, 0)), Bones[Trunk].GetLocation());
		// The neck gives back part of the trunk's lean, so the lamp stays near the line of its post.
		Place(Crown, Trunk, FVector(0, NeckY - TrunkY, 0), NodZ.Value - LeanZ.Value * 0.5 + Slump * 0.5, Twist.Value * -0.3, -NodX.Value + LeanX.Value * 0.5);
		for (int32 i = 0; i < 6; ++i)
		{
			const double Turn = (i + 0.5) / 6 * Tau, Lag = FMath::Sin(ReelTurn * 1.7 + i * 2.1) * 0.02 * Anger;
			Place(Petal + i, Crown, FVector(FMath::Sin(Turn) * 0.082, 0.065, FMath::Cos(Turn) * 0.082), (Open - 0.42) * 0.85 + Lag, Turn, 0);
		}
		Place(Lamp, Crown, FVector(0, WeakY - NeckY, 0), 0, ReelTurn * 0.1, 0, 0.94 + 0.06 * LampOn + 0.16 * Flash);
		Place(Reel, Trunk, FVector(0, ReelY - TrunkY, ReelZ), ReelTurn, 0, 0);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const double S = Side ? 1 : -1;
			Place(Arm + Side, Trunk, FVector(S * ArmX, ArmY - TrunkY, ArmZ), 0, Side ? 0 : UE_DOUBLE_PI, ArmTurn - Slump * 0.1);
			Span(Haul + Side, Bones[Trunk].TransformPosition(FVector(S * 0.11, ReelY - TrunkY + 0.085, ReelZ + 0.02)), Bones[Arm + Side].TransformPosition(FVector(-ArmHorn, 0.02, 0)));
			Swing(Side, Dt);
		}
		const double H = FMath::Min(Dt, 0.03);
		SwaySpeed += ((-LeanZ.Value * 2.2 - Sway) * 60 - SwaySpeed * 4) * H;
		Sway = FMath::Max(-0.5, FMath::Min(0.5, Sway + SwaySpeed * H));
		Place(Sash, Trunk, FVector(0, 0.13, 0.36), Sway * 0.5 - Slump * 0.4, 0, Sway * 0.35);
	}
	/** One stone on its rope: falls, swings, stops at the end of the cord and rests on the turf. */
	void Swing(int32 Side, double Dt)
	{
		FVector& At = Stones[Side]; FVector& Was = Before[Side];
		const FVector Top = Bones[Arm + Side].TransformPosition(FVector(ArmOut, -0.03, 0));
		for (double Left = FMath::Min(Dt, 0.1); Left > 1e-6; Left -= 1.0 / 90)
		{
			const double H = FMath::Min(Left, 1.0 / 90);
			FVector Move = (At - Was) * FMath::Exp(-H * 1.5);
			if (Move.SizeSquared() > 0.05) Move = Move * (0.22 / Move.Size());
			Was = At;
			At = At + Move - FVector(0, 15 * H * H, 0);
			const double D = (At - Top).Size();
			if (D > Cord) At = Top + (At - Top) * (Cord / D);
			const double Floor = FloorZ[Side] + StoneR * 0.8;
			if (At.Y < Floor) { At.Y = Floor; Was = Was + (At - Was) * 0.6; Was.Y = At.Y; }
		}
		Span(Rope + Side, Top, At);
		Bones[Stone + Side] = FTransform(Bones[Rope + Side].GetRotation(), At, FVector(1));
	}
	/** Browser frame in metres to Unreal's in cm. The mirror flips the sense of every turn. */
	static FTransform ToUnreal(const FTransform& T)
	{
		const FQuat Q = T.GetRotation(); const FVector P = T.GetLocation(), S = T.GetScale3D();
		return FTransform(FQuat(-Q.Z, Q.X, -Q.Y, Q.W), FVector(P.Z, -P.X, P.Y) * 100, FVector(S.Z, S.X, S.Y));
	}
};
// RIG END

namespace AutomatonParts
{
	using R = FAutomatonRig;
	struct FPartInfo { const TCHAR* Mesh; int32 Bone; };
	// Bone 0 is the ground: those parts are set down once.
	static const FPartInfo Info[] = {
		{ TEXT("Foot0"), 0 }, { TEXT("Foot1"), 0 }, { TEXT("Foot2"), 0 }, { TEXT("Ties"), 0 },
		{ TEXT("Leg0"), R::Leg }, { TEXT("Leg1"), R::Leg + 1 }, { TEXT("Leg2"), R::Leg + 2 }, { TEXT("Hip"), R::Hip }, { TEXT("Spring"), R::Spring }, { TEXT("Trunk"), R::Trunk }, { TEXT("Crown"), R::Crown },
		{ TEXT("Petal0"), R::Petal }, { TEXT("Petal1"), R::Petal + 1 }, { TEXT("Petal2"), R::Petal + 2 }, { TEXT("Petal3"), R::Petal + 3 }, { TEXT("Petal4"), R::Petal + 4 }, { TEXT("Petal5"), R::Petal + 5 },
		{ TEXT("Lamp"), R::Lamp }, { TEXT("Reel"), R::Reel }, { TEXT("Arm0"), R::Arm }, { TEXT("Arm1"), R::Arm + 1 }, { TEXT("Haul"), R::Haul }, { TEXT("Haul"), R::Haul + 1 },
		{ TEXT("Rope"), R::Rope }, { TEXT("Rope"), R::Rope + 1 }, { TEXT("Stone0"), R::Stone }, { TEXT("Stone1"), R::Stone + 1 }, { TEXT("Sash"), R::Sash },
	};
	constexpr int32 HeightCells = 48;
	constexpr float HeightHalf = 390.f;   // the same number stands in scripts/training_import.py
	constexpr double WaveSeconds = 0.42;

	static UStaticMesh* LoadPart(const TCHAR* Name) { return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Hunt/Training/Meshes/SM_Training%s.SM_Training%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet); }
}

UTrainingVisualComponent::UTrainingVisualComponent() { PrimaryComponentTick.bCanEverTick = false; } // the owner calls Present

bool UTrainingVisualComponent::Build()
{
	if (Rig.IsValid()) return true;
	AActor* Owner = GetOwner();
	if (bTried || !Owner || !Owner->GetRootComponent() || !GetWorld() || !IsRegistered()) return false;
	bTried = true;
	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return false;

	int32 Missing = 0;
	auto Add = [&](const TCHAR* Name)
	{
		UStaticMesh* Mesh = AutomatonParts::LoadPart(Name);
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
	for (const AutomatonParts::FPartInfo& P : AutomatonParts::Info)
	{
		Parts.Add(Add(P.Mesh));
		Parts.Last()->SetCustomPrimitiveDataFloat(4, Parts.Num() * 0.37f); // no two parts wear alike
	}
	Ring = Add(TEXT("Ring"));
	Ring->SetCastShadow(false);
	Ring->SetVisibility(false);
	RingLook = Ring->CreateDynamicMaterialInstance(0);

	Glow = NewObject<UPointLightComponent>(Owner, NAME_None, RF_Transient);
	Glow->SetupAttachment(Owner->GetRootComponent());
	Glow->SetMobility(EComponentMobility::Movable);
	Glow->SetCastShadows(false);
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetAttenuationRadius(260.f);
	Glow->RegisterComponent();
	if (Missing) UE_LOG(LogCalyx, Warning, TEXT("Training automaton: %d meshes missing under /Game/Hunt/Training. Run scripts/training_import.py."), Missing);

	Rig = MakeShared<FAutomatonRig>();
	Settle();
	for (int32 i = 0; i < 90; ++i) Rig->Solve(1.0 / 60); // let the stones hang still
	return true;
}

/** Reads the ground round the post: under the feet and stones, and a small height map that the telegraph is draped over. */
void UTrainingVisualComponent::Settle()
{
	SettledAt = GetOwner()->GetActorTransform();
	auto Ground = [this](double X, double Y) { const FVector P = SettledAt.TransformPositionNoScale(FVector(X, Y, 0)); return ReachTraversal::SurfaceZ(FVector2D(P)) - SettledAt.GetLocation().Z; };
	for (int32 i = 0; i < 3; ++i)
	{
		const FVector F = FAutomatonRig::FootAt(i);
		const double Z = Ground(F.Z * 100, -F.X * 100);
		Rig->FootZ[i] = Z / 100;
		Parts[i]->SetRelativeLocation(FVector(0, 0, Z));
	}
	Parts[3]->SetRelativeLocation(FVector(0, 0, (Rig->FootZ[0] + Rig->FootZ[1] + Rig->FootZ[2]) * 22)); // the cords hang a third of the way up the legs
	for (int32 Side = 0; Side < 2; ++Side) Rig->FloorZ[Side] = Ground(FAutomatonRig::ArmZ * 100, Side ? -110 : 110) / 100;

	if (!Heights)
	{
		Heights = UTexture2D::CreateTransient(AutomatonParts::HeightCells, AutomatonParts::HeightCells, PF_FloatRGBA);
		if (!Heights) return;
		Heights->SRGB = false;
		Heights->Filter = TF_Bilinear;
		Heights->AddressX = Heights->AddressY = TA_Clamp;
		Heights->NeverStream = true;
	}
	FTexture2DMipMap& Mip = Heights->GetPlatformData()->Mips[0];
	FFloat16Color* Out = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 j = 0; j < AutomatonParts::HeightCells; ++j)
		for (int32 i = 0; i < AutomatonParts::HeightCells; ++i)
		{
			const float X = (2.f * i / (AutomatonParts::HeightCells - 1) - 1) * AutomatonParts::HeightHalf, Y = (2.f * j / (AutomatonParts::HeightCells - 1) - 1) * AutomatonParts::HeightHalf;
			*Out++ = FFloat16Color(FLinearColor((float)Ground(X, Y), 0, 0, 1));
		}
	Mip.BulkData.Unlock();
	Heights->UpdateResource();
	if (RingLook) RingLook->SetTextureParameterValue(TEXT("Heights"), Heights);
}

void UTrainingVisualComponent::Present(float Charge01, float PulseAge, float Down01, float HitAge, bool bExposed)
{
	if (!Build() || LastFrame == GFrameCounter) return;
	LastFrame = GFrameCounter;
	if (!SettledAt.Equals(GetOwner()->GetActorTransform(), 0.5)) Settle();
	Rig->Present(FMath::Min(GetWorld()->GetDeltaSeconds(), 0.1f), Charge01, PulseAge, Down01, HitAge, bExposed);
	Apply();
}

void UTrainingVisualComponent::AimHit(const FVector& WorldTravel, bool bCrown, float Power)
{
	if (!Build()) return;
	const FVector Local = GetOwner()->GetActorTransform().InverseTransformVectorNoScale(WorldTravel);
	Rig->Travel = FVector(-Local.Y, 0, Local.X);
	Rig->bCrown = bCrown;
	Rig->Power = FMath::Max(0.f, Power);
}

void UTrainingVisualComponent::Apply()
{
	const bool bRing = Rig->Alarm > 0.01 || Rig->Wave < AutomatonParts::WaveSeconds;
	if (Ring->IsVisible() != bRing) Ring->SetVisibility(bRing);
	if (bRing)
	{
		const double T = FMath::Clamp(Rig->Wave / AutomatonParts::WaveSeconds, 0.0, 1.0);
		Ring->SetCustomPrimitiveDataVector4(0, FVector4(Rig->Reach, Rig->Alarm, 1 - FMath::Pow(1 - T, 1.9), T < 1 ? 1 : 0));
	}

	// A small, slow target far away needs no more than a few poses a second.
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (Viewer && Viewer->PlayerCameraManager && GFrameCounter % 4 && FVector::DistSquared(Viewer->PlayerCameraManager->GetCameraLocation(), SettledAt.GetLocation()) > FMath::Square(4500.0)) return;
	for (int32 i = 0; i < Parts.Num(); ++i)
		if (AutomatonParts::Info[i].Bone) Parts[i]->SetRelativeTransform(FAutomatonRig::ToUnreal(Rig->Bones[AutomatonParts::Info[i].Bone]));
	Glow->SetRelativeLocation(Parts[17]->GetRelativeLocation() + FVector(6, 0, 4));

	const FVector4f Look(Rig->LampOn + Rig->Flash * 0.8, Rig->Cell, Rig->Anger, Rig->Flash);
	if (Look.Equals(Shown, 0.004f)) return;
	Shown = Look;
	for (UStaticMeshComponent* C : Parts) C->SetCustomPrimitiveDataVector4(0, FVector4(Look));
	Glow->SetLightColor(FMath::Lerp(FLinearColor(1.f, 0.5f, 0.14f), FLinearColor(1.f, 0.1f, 0.02f), Look.Z * 0.8f));
	Glow->SetIntensity(Look.X * 5.f);
}

void UTrainingVisualComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UStaticMeshComponent* C : Parts) if (IsValid(C)) C->DestroyComponent();
	if (IsValid(Ring)) Ring->DestroyComponent();
	if (IsValid(Glow)) Glow->DestroyComponent();
	Parts.Reset();
	Ring = nullptr; RingLook = nullptr; Heights = nullptr; Glow = nullptr;
	Rig.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
