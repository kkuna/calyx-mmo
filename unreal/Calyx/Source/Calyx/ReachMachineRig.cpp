#include "ReachMachineRig.h"
#include "Calyx.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "FanearMotion.h"
#include "FanearVisualComponent.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"
#include "ReachTraversal.h"
#include "SowerMotion.h"
#include "SowerVisualComponent.h"

namespace ReachHit
{
// POSE BEGIN  (no engine types up to POSE END, so it can be compiled and measured on its own)
using SowerRig::V3; using SowerRig::Frame; using SowerRig::Mix; using SowerRig::Smooth; using SowerRig::Clamp; using SowerRig::Deg;

enum class EForm : uint8_t { Box, Capsule, Ball };
/** Half: a box's half sizes; a capsule's radius in X and half its length, caps included, in Z; a ball's radius in X. */
struct FSpec { EForm Form; int Part; V3 Half; };

/** A fan is a row of flat boxes along its radii. They slide over each other as it shuts, as its pleats do, and never change size. */
constexpr int Petals = 5;
constexpr double PetalIn = 25, PetalOut = 107, PetalHalf = 24, PetalAngle = 13.5;
constexpr int FirstPetal = 4;
constexpr FSpec FanPetal(int Part) { return { EForm::Box, Part, { (PetalOut - PetalIn) / 2, PetalHalf, 11 } }; }
constexpr FSpec FanearSpecs[] = {
	// Fanear::Volumes has one box for the whole trunk. It is measured here in three, because that one hides much of the fans and the eye.
	{ EForm::Box, -1, { 39, 43, 22 } }, { EForm::Box, -1, { 24, 17, 20 } }, { EForm::Box, -1, { 16, 18, 13 } }, // trunk, tail, head
	{ EForm::Ball, 2, { 14, 0, 0 } },
	FanPetal(0), FanPetal(0), FanPetal(0), FanPetal(0), FanPetal(0), FanPetal(1), FanPetal(1), FanPetal(1), FanPetal(1), FanPetal(1),
};
constexpr FSpec SowerSpecs[] = {
	{ EForm::Box, -1, { 37, 22, 22 } },                                      // chest
	{ EForm::Box, -1, { 24, 32, 36.5 } }, { EForm::Box, -1, { 39, 32, 23 } },  // drum and its cage: two boxes make it eight-sided
	{ EForm::Capsule, -1, { 9, 0, 40 } }, { EForm::Capsule, -1, { 9, 0, 25 } }, // neck, head
	{ EForm::Box, 0, { 36, 8, 27 } }, { EForm::Box, 0, { 36, 8, 27 } },      // the plow's two boards
	{ EForm::Capsule, 1, { 16, 0, 27 } },                                    // fuel
};
constexpr int FanearCount = sizeof(FanearSpecs) / sizeof(FSpec), SowerCount = sizeof(SowerSpecs) / sizeof(FSpec), MostShapes = 14, MostParts = 3;
static_assert(FanearCount == FirstPetal + 2 * Petals && FanearCount <= MostShapes && SowerCount <= MostShapes);

/** Where the shapes are, in the actor's space. The little it remembers is the same easing that the visual gives the body. */
struct FPoser
{
	Frame At[MostShapes];
	V3 Core, Centre[MostParts];
	Fanear::Frame Hubs[Fanear::NumFans];
	Fanear::FFan Fans[Fanear::NumFans];
	bool bFresh = true; // the next pose is taken at once, without easing

	/** Ground(X, Y): height of the ground at a point in the actor's space, above the actor. */
	template <class TGround> void PoseFanear(const Fanear::FInput& In, double Dt, TGround&& Ground)
	{
		double Foot[Fanear::NumLegs];
		for (int I = 0; I < Fanear::NumLegs; ++I) Foot[I] = Ground(Fanear::Stand[I].X, Fanear::Stand[I].Y);
		Ease(Rise, (Foot[0] + Foot[1] + Foot[2]) / 3, 7, Dt);
		Ease(Tip, std::atan2((Foot[0] + Foot[1]) / 2 - Foot[2], 150) / Deg, 7, Dt);
		Ease(Bank, std::atan2(Foot[0] - Foot[1], 176) / Deg, 7, Dt);
		Fanear::FShape S = Follow(In, Dt);
		S.Z += Clamp(Rise, -35, 35); S.Pitched += Clamp(Tip, -18, 18) * 0.8; S.Rolled += Clamp(Bank, -18, 18) * 0.8;
		const Fanear::Frame B = Fanear::BodyFrame(S);
		const Fanear::Frame Face = Fanear::HeadFrame(B, S);
		Set(0, B * Fanear::Move({ 7, 0, 62 })); Set(1, B * Fanear::Move({ -56, 0, 69 })); Core = At[0].P;
		Set(2, Face * Fanear::Move(Fanear::V3{ 66, 0, 59 } - Fanear::Neck));
		Set(3, Face * Fanear::Move(Fanear::Sensor - Fanear::Neck)); Centre[2] = At[3].P;
		for (int I = 0; I < Fanear::NumFans; ++I)
		{
			const Fanear::FFan& N = S.Fans[I]; const Fanear::Frame H = Fanear::HubFrame(Fanear::MastFrame(B, N, I), N, I);
			const double Swing = N.Sweep / 2 > PetalAngle ? N.Sweep / 2 - PetalAngle : 0;
			for (int K = 0; K < Petals; ++K)
			{
				Fanear::FFan One = N; One.Sweep = 0; One.Mid = N.Mid + Swing * (2.0 * K / (Petals - 1) - 1);
				const Fanear::V3 Out = Fanear::Fold(One, I, 0, 0); One.Mid += 5; const Fanear::V3 Next = Fanear::Fold(One, I, 0, 0);
				Fanear::Frame F; F.X = Out; F.Y = (Next - Out * Out.Dot(Next)).Unit(); F.Z = F.X.Cross(F.Y); F.P = Out * ((PetalIn + PetalOut) / 2);
				Set(FirstPetal + I * Petals + K, H * F);
			}
			Hubs[I] = H; Fans[I] = N;
			// On a pleat, so that a line which ends here touches the fan.
			const double Deep = Fanear::Pleat(N.Sweep, N.Cup); constexpr int J = Fanear::NumPanels / 2;
			const Fanear::V3 C = H.Point((Fanear::Fold(N, I, J, Deep) + Fanear::Fold(N, I, J + 1, Deep)).Unit() * ((PetalIn + PetalOut) / 2));
			Centre[I] = { C.X, C.Y, C.Z };
		}
		bFresh = false;
	}

	/**
	 * Fanear::TouchesFan for the fan as it is posed here. That one works from the bare shape, which knows nothing of slopes and
	 * is ahead of the drawn fan during a snap, so it would refuse good hits just then.
	 */
	bool TouchesFan(int I, const Fanear::V3& A, const Fanear::V3& B, double Radius) const
	{
		Fanear::Frame Panels[Fanear::NumPanels]; Fanear::Pleats(Fans[I], I, nullptr, Hubs[I], Panels);
		const double Slope = std::tan(Fanear::Panel * Fanear::Rad / 2), Reach = std::fmax(Radius, 0.5);
		for (const Fanear::Frame& P : Panels)
		{
			const Fanear::Frame Back = P.Inverse(); const Fanear::V3 From = Back.Point(A), D = Back.Point(B) - From;
			double T0 = 0, T1 = 1; // the stretch of the line that is within reach of this pleat
			const auto Cut = [&](double Start, double Rate) { if (std::fabs(Rate) < 1e-9) { if (Start < 0) T0 = 2; } else if (Rate > 0) T0 = std::fmax(T0, -Start / Rate); else T1 = std::fmin(T1, -Start / Rate); };
			Cut(Reach + From.Z, D.Z); Cut(Reach - From.Z, -D.Z);
			Cut(From.X - Fanear::Inner + Reach, D.X); Cut(Fanear::Outer + Reach - From.X, -D.X);
			Cut(From.X * Slope + Reach - From.Y, D.X * Slope - D.Y); Cut(From.X * Slope + Reach + From.Y, D.X * Slope + D.Y);
			if (T0 <= T1) return true;
		}
		return false;
	}

	/** The steady part of SowerRig::Rig::Update. Its steps, sniffs and shivers differ from one machine to the next. */
	template <class TGround> void PoseSower(double Dt, double Speed, double Alert, double Paw, double Charge, bool bPlow, double Turn, TGround&& Ground)
	{
		using namespace SowerRig;
		const double Brace = !bPlow ? 0 : Charge > 0 ? 1 : Smooth(0, 0.34, Paw);
		Ease(Low, Brace, Brace > Low ? 11 : 4.5, Dt); Ease(Wary, Clamp(Alert, 0, 1), Alert > Wary ? 9 : 2.5, Dt); Ease(Pace, Speed + std::fabs(Turn) * Deg * 40, 11, Dt);
		const double Going = Smooth(8, 60, Pace), Bound = Smooth(360, 500, Pace), Flee = Bound * (1 - Low), Still = Wary * (1 - Going);
		const double Load = Charge > 0 ? 0 : Low * Smooth(0.72, 1, Paw), Brake = Low * Smooth(0.8, 0.97, Charge);
		const double L0 = Ground(FootF, -Shoulder.Y), R0 = Ground(FootF, Shoulder.Y), L1 = Ground(FootR, -Hip.Y), R1 = Ground(FootR, Hip.Y);
		const double Fore = (L0 + R0) / 2, Hind = (L1 + R1) / 2, Span = FootF - FootR;
		Ease(Rise, Hind + (Fore - Hind) * (-FootR / Span), 14, Dt);
		Ease(Tip, std::atan2(Fore - Hind, Span) * 0.92, 12, Dt);
		Ease(Bank, -std::atan2((R0 + R1 - L0 - L1) / 2, 56) * 0.55, 10, Dt);
		Ease(Crouch, Low * 19 + Load * 3 - Still * 2.5, 12, Dt);
		Ease(Nose, (Low * -8.5 + Load * 2.5 + Brake * 9 + Still * 1.5 - Flee) * Deg, 11, Dt);
		Ease(Shift, Low * -3 - Load * 9 - Brake * 10 - Still * 2, 10, Dt);
		Ease(Share, (Low * -19 + Brake * 6) * Deg, 10, Dt);

		Ease(Tilt, Clamp(Turn * Deg * Pace * 0.00034, -0.19, 0.19), 6, Dt);

		const V3 Home = Pivot[Body];
		Frame B = Turned(0, Tip + Nose, Bank + Tilt); B.P = { Shift, 0, Home.Z + Rise - Crouch + Going * (1 - 0.45 * Low) * 3 * Bound };
		const auto On = [&](const V3& P) { Frame F; F.P = P - Home; return Joined(B, F.P, Frame{}); };
		At[0] = On({ 21, 0, 122 }); At[1] = On({ -42, 0, 120.5 }); At[2] = On({ -42, 0, 117 });
		Core = B.At(V3{ 5, 0, 120 } - Home);

		const double A = (-5 + Wary * 15 + Low * 31 - Flee * 15 * (1 - 0.4 * Wary)) * Deg, C = (-3 + Wary * 8 - Low * 66 - Flee * 3) * Deg;
		const Frame N1 = Joined(B, Pivot[Neck1] - Home, Turned(0, A, 0)), N2 = Joined(N1, Pivot[Neck2] - Pivot[Neck1], Turned(0, C, 0));
		const Frame H = Joined(N2, Pivot[Head] - Pivot[Neck2], Turned(0, (-3 + Wary * 5 - Low * 8 + Flee * 5) * Deg - Nose - Tip * 0.5 - A - C, 0));
		At[3] = Rod(N1.P, H.P, B.Y); At[4] = Rod(H.At({ -8, 0, 5 }), H.At({ 38, 0, -8 }), B.Y);

		const Frame P = Joined(B, Pivot[Plow] - Home, Turned(0, Share, 0));
		for (int S = 0; S < 2; ++S)
		{
			// A board runs back, out and up from the prow.
			const double Side = S ? 1 : -1; const V3 X = Unit({ -40, 50 * Side, 22 }), Y = Unit(Cross({ 0, 0, 1 }, X));
			At[5 + S] = Joined(P, { 28, 25 * Side, -9 }, { X, Y, Cross(X, Y), {} });
		}
		Centre[0] = P.At({ 44, 0, -16 });
		At[7] = Rod(B.At(V3{ -40, 0, 69 } - Home), B.At(V3{ -79, 0, 69 } - Home), B.Y); Centre[1] = At[7].P;
		bFresh = false;
	}

private:
	double Low = 0, Wary = 0, Pace = 0, Rise = 0, Tip = 0, Bank = 0, Crouch = 0, Nose = 0, Shift = 0, Share = 0, Tilt = 0;
	Fanear::FShape Held, HeldRate;
	void Ease(double& V, double To, double Rate, double Dt) const { V = bFresh ? To : To + (V - To) * std::exp(-Rate * Dt); }
	/**
	 * Fanear::Shape with the weight that Fanear::FMotion::Ease gives it, without the jolts. A fan snaps forward so fast that
	 * the drawn one is half a metre behind the bare shape for a moment.
	 */
	const Fanear::FShape& Follow(const Fanear::FInput& In, double Dt)
	{
		const Fanear::FShape Want = Fanear::Shape(In);
		if (bFresh) { Held = Want; HeldRate = {}; return Held; }
		const double* Goal = reinterpret_cast<const double*>(&Want); double* Value = reinterpret_cast<double*>(&Held); double* Speed = reinterpret_cast<double*>(&HeldRate);
		const bool bSnap = (In.Focus > 0.68 && In.Focus < 0.9) || (In.Lunge > 0 && In.Lunge < 0.3);
		const int Steps = int(std::ceil(Dt * 90)), FirstFan = Fanear::NumChannels - Fanear::NumFans * int(sizeof(Fanear::FFan) / sizeof(double));
		const double H = Steps ? Dt / Steps : 0;
		for (int N = 0; N < Steps; ++N) for (int I = 0; I < Fanear::NumChannels; ++I)
		{
			const bool bFan = I >= FirstFan; const double W = bFan ? (bSnap ? 42 : 22) : (bSnap ? 30 : 13), Damping = bFan ? (bSnap ? 0.8 : 0.66) : 0.7;
			Speed[I] = (Speed[I] + W * W * (Goal[I] - Value[I]) * H) / (1 + 2 * Damping * W * H);
			Value[I] += Speed[I] * H;
		}
		return Held;
	}
	void Set(int I, const Fanear::Frame& F) { At[I] = { { F.X.X, F.X.Y, F.X.Z }, { F.Y.X, F.Y.Y, F.Y.Z }, { F.Z.X, F.Z.Y, F.Z.Z }, { F.P.X, F.P.Y, F.P.Z } }; }
	/** A capsule's frame: Z from one end to the other. */
	static Frame Rod(const V3& From, const V3& To, const V3& Side)
	{
		const V3 Z = SowerRig::Unit(To - From), Y = SowerRig::Unit(Side - Z * SowerRig::Dot(Side, Z));
		return { SowerRig::Cross(Y, Z), Y, Z, (From + To) * 0.5 };
	}
};
// POSE END

static FVector ToVector(const V3& V) { return FVector(V.X, V.Y, V.Z); }
}

UReachMachineRig::UReachMachineRig() { PrimaryComponentTick.bCanEverTick = false; } // the owner calls Present

bool UReachMachineRig::Build(ECalMachine Kind)
{
	using namespace ReachHit;
	if (Poser.IsValid())
	{
		if (Kind == Machine) return true;
		if (!bWarned) UE_LOG(LogCalyx, Warning, TEXT("%s: a machine cannot change its kind."), *GetPathName());
		bWarned = true;
		return false;
	}
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->GetRootComponent() || !GetWorld() || !IsRegistered()) return false;
	if (Kind != ECalMachine::Fanear && Kind != ECalMachine::Sower)
	{
		if (!bWarned) UE_LOG(LogCalyx, Warning, TEXT("%s: only a Fanear or a Sower has shapes here."), *GetPathName());
		bWarned = true;
		return false;
	}
	Machine = Kind;
	Poser = MakeShared<FPoser>();

	const bool bFanear = Kind == ECalMachine::Fanear;
	const TConstArrayView<FSpec> Specs = bFanear ? TConstArrayView<FSpec>(FanearSpecs) : TConstArrayView<FSpec>(SowerSpecs);
	Shapes.Reserve(Specs.Num());
	for (int32 I = 0; I < Specs.Num(); ++I)
	{
		const FSpec& Spec = Specs[I];
		const FName Name(bFanear ? TEXT("FanearHit") : TEXT("SowerHit"), I + 1); // the same on every machine
		UShapeComponent* C;
		if (Spec.Form == EForm::Box) { UBoxComponent* Box = NewObject<UBoxComponent>(Owner, Name, RF_Transient); Box->InitBoxExtent(ToVector(Spec.Half)); C = Box; }
		else if (Spec.Form == EForm::Capsule) { UCapsuleComponent* Rod = NewObject<UCapsuleComponent>(Owner, Name, RF_Transient); Rod->InitCapsuleSize(Spec.Half.X, Spec.Half.Z); C = Rod; }
		else { USphereComponent* Ball = NewObject<USphereComponent>(Owner, Name, RF_Transient); Ball->InitSphereRadius(Spec.Half.X); C = Ball; }
		C->SetNetAddressable();
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionObjectType(ECC_WorldDynamic);
		C->SetCollisionResponseToAllChannels(ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision); // until it is in place
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->CanCharacterStepUpOn = ECB_No;
		C->SetupAttachment(Owner->GetRootComponent());
		C->RegisterComponent();
		Shapes.Add(C);
	}

	if (IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender()) return true;
	if (bFanear) { FanearVisual = NewObject<UFanearVisualComponent>(Owner, TEXT("FanearVisual"), RF_Transient); FanearVisual->RegisterComponent(); }
	else { SowerVisual = NewObject<USowerVisualComponent>(Owner, TEXT("SowerVisual"), RF_Transient); SowerVisual->RegisterComponent(); }
	return true;
}

bool UReachMachineRig::IsSolid(int32 Part) const
{
	if (!bAlive) return false;
	if (Part == INDEX_NONE || (Machine == ECalMachine::Fanear && Part == 2)) return true;
	if (Broken & (1 << Part)) return false;
	return Machine == ECalMachine::Fanear || Part == 0 || (Broken & 1); // a plow's weight keeps the guard shut over the fuel
}

void UReachMachineRig::Present(ECalMachine Kind, float Dt, float Speed, float Alert, float Windup01, float Attack01, float Hurt01, float Down01, uint8 BrokenMask, float Turn, float ServerTime)
{
	using namespace ReachHit;
	if (!Build(Kind)) return;
	const bool bFanear = Machine == ECalMachine::Fanear, bUp = Down01 <= 0.01f;
	if (bUp && !bAlive) Poser->bFresh = true; // it gets up where it stands now, not where it fell
	if (bUp || Poser->bFresh)
	{
		const FTransform& Where = GetOwner()->GetActorTransform();
		const double Size = Where.GetScale3D().X; // a tier's size. The pose itself stays at 1.
		const FVector Root = Where.GetLocation(), Ahead = Where.GetUnitAxis(EAxis::X) * Size, Right = Where.GetUnitAxis(EAxis::Y) * Size;
		// The visuals' own rule: where the actor is well off the shared terrain, as on a bridge, the ground is level with it.
		const double OnLand = 1 - Smooth(20, 45, FMath::Abs(ReachTraversal::SurfaceZ(FVector2D(Root)) - Root.Z));
		const auto Ground = [&](double X, double Y)
		{
			return OnLand <= 0 ? 0.0 : OnLand * FMath::Clamp(ReachTraversal::SurfaceZ(FVector2D(Root + Ahead * X + Right * Y)) - Root.Z, -80.0, 80.0) / Size;
		};
		const double Step = FMath::Clamp((double)Dt, 0.0, 0.2);
		if (bFanear)
		{
			Fanear::FInput In;
			In.Alert = Alert; In.Focus = Windup01; In.Lunge = Attack01; In.Hurt = Hurt01; In.Down = 0; In.Turn = Turn; In.Time = ServerTime; In.Broken = BrokenMask & 3;
			Poser->PoseFanear(In, Step, Ground);
		}
		else Poser->PoseSower(Step, Speed, Alert, Windup01, Attack01, !(BrokenMask & 1), FMath::Clamp(Turn, -400.f, 400.f), Ground);
		for (int32 I = 0; I < Shapes.Num(); ++I)
		{
			const Frame& F = Poser->At[I];
			Shapes[I]->SetRelativeLocationAndRotation(ToVector(F.P), FMatrix(ToVector(F.X), ToVector(F.Y), ToVector(F.Z), FVector::ZeroVector).ToQuat());
		}
	}
	if (bUp != bAlive || BrokenMask != Broken)
	{
		bAlive = bUp;
		Broken = BrokenMask;
		for (int32 I = 0; I < Shapes.Num(); ++I)
		{
			const ECollisionEnabled::Type Want = IsSolid((bFanear ? FanearSpecs : SowerSpecs)[I].Part) ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision;
			if (Shapes[I]->GetCollisionEnabled() != Want) Shapes[I]->SetCollisionEnabled(Want);
		}
	}
	if (FanearVisual) FanearVisual->Present(Dt, Speed, Alert, Windup01, Attack01, Hurt01, Down01, BrokenMask, Turn, ServerTime);
	if (SowerVisual) SowerVisual->Present(Dt, Speed, Alert, Windup01, Attack01, Hurt01, Down01, BrokenMask, Turn, ServerTime);
}

int32 UReachMachineRig::HitPart(const FHitResult& Hit) const
{
	const UPrimitiveComponent* Struck = Hit.GetComponent();
	if (!Struck) return INDEX_NONE;
	for (int32 I = 0; I < Shapes.Num(); ++I)
	{
		if (Shapes[I] != Struck) continue;
		const int32 Part = (Machine == ECalMachine::Fanear ? ReachHit::FanearSpecs : ReachHit::SowerSpecs)[I].Part;
		return IsSolid(Part) ? Part : INDEX_NONE;
	}
	return INDEX_NONE;
}

bool UReachMachineRig::SkipEmpty(const FHitResult& Hit, FCollisionQueryParams& Params, float Radius) const
{
	using namespace ReachHit;
	const int32 Fan = HitPart(Hit);
	if (Machine != ECalMachine::Fanear || (Fan != 0 && Fan != 1)) return false;
	const FTransform& Where = GetOwner()->GetActorTransform();
	const FVector A = Where.InverseTransformPosition(FVector(Hit.TraceStart)), B = Where.InverseTransformPosition(FVector(Hit.TraceEnd));
	if (Poser->TouchesFan(Fan, { A.X, A.Y, A.Z }, { B.X, B.Y, B.Z }, Radius / Where.GetScale3D().X)) return false;
	for (int32 K = 0; K < Petals; ++K) Params.AddIgnoredComponent(Shapes[FirstPetal + Fan * Petals + K].Get());
	return true;
}

FVector UReachMachineRig::ToWorld(const FVector& Local) const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorTransform().TransformPosition(Local) : Local;
}

FVector UReachMachineRig::TargetCenter() const { return ToWorld(Poser.IsValid() ? ReachHit::ToVector(Poser->Core) : FVector(0, 0, 90)); }

FVector UReachMachineRig::PartCenter(int32 PartIndex) const
{
	const int32 Count = Machine == ECalMachine::Fanear ? 3 : 2;
	return Poser.IsValid() && PartIndex >= 0 && PartIndex < Count ? ToWorld(ReachHit::ToVector(Poser->Centre[PartIndex])) : TargetCenter();
}

void UReachMachineRig::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (UShapeComponent* C : Shapes) if (IsValid(C)) C->DestroyComponent();
	if (IsValid(FanearVisual)) FanearVisual->DestroyComponent();
	if (IsValid(SowerVisual)) SowerVisual->DestroyComponent();
	Shapes.Reset();
	FanearVisual = nullptr;
	SowerVisual = nullptr;
	Poser.Reset();
	bAlive = false;
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
