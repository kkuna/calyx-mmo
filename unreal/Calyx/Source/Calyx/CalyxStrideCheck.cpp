#include "CalyxStrideCheck.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Calyx.h"
#include "CalyxAnim.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxWorld.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicRHI.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "Misc/FileHelper.h"
#include "RenderTimer.h"
#include "UnrealClient.h"

namespace CalyxStride
{
enum class EPad : uint8 { Steady, Weave, Circle, Corners, About, Brief }; // Brief: the key is let go after Each seconds
enum class EAct : uint8 { None, Jump, Dodge, Swap };
enum class EView : uint8 { Play, Front, Side, Quarter, Cape };

struct FPart
{
	const TCHAR* Name;
	float Seconds;
	int8 F = 0, R = 0;           // W and S, D and A
	bool bWalk = false, bSprint = false, bGuard = false;
	bool bTurn = false;          // swing the view to the far end of the lane
	float Aside = 0;             // or this many degrees past it
	EPad Keys = EPad::Steady;
	float Each = 0;              // seconds each way
	EAct Act = EAct::None;
	float ActAt = 0;
	const TCHAR* Photo = nullptr;
	float PhotoAt = 0;
	EView View = EView::Play;
	int32 Shots = 1;             // a strip of pictures instead of one
	float Gap = 0;
};

// Flat ground with nothing solid on it, out of reach of the hound and the training automaton.
const FVector2D Lane[2] = { { -850, 250 }, { -750, -1000 } };
const FVector2D Hound(300, 0), Automaton(-1110, 930);

const FPart Parts[] = {
	{ .Name = TEXT("idle"), .Seconds = 1.6f, .bTurn = true },
	{ .Name = TEXT("walk"), .Seconds = 2.2f, .F = 1, .bWalk = true },
	{ .Name = TEXT("jog"), .Seconds = 1.3f, .F = 1 },
	{ .Name = TEXT("jog_stop"), .Seconds = 0.8f, .bTurn = true },
	{ .Name = TEXT("sprint"), .Seconds = 1.5f, .F = 1, .bSprint = true },
	{ .Name = TEXT("sprint_stop"), .Seconds = 0.8f, .bTurn = true },
	{ .Name = TEXT("reverse_slow"), .Seconds = 2.7f, .Keys = EPad::Weave, .Each = 0.45f },
	{ .Name = TEXT("reverse_fast"), .Seconds = 1.6f, .Keys = EPad::Weave, .Each = 0.2f },
	{ .Name = TEXT("reverse_stop"), .Seconds = 0.5f },
	{ .Name = TEXT("guard_strafe"), .Seconds = 2.0f, .bGuard = true, .Keys = EPad::Weave, .Each = 0.5f },
	{ .Name = TEXT("guard_back"), .Seconds = 0.6f, .F = -1, .bGuard = true },
	{ .Name = TEXT("guard_stop"), .Seconds = 0.5f },
	{ .Name = TEXT("circle"), .Seconds = 2.2f, .F = 1, .Keys = EPad::Circle },
	{ .Name = TEXT("corners"), .Seconds = 1.6f, .Keys = EPad::Corners, .Each = 0.4f },
	{ .Name = TEXT("corner_stop"), .Seconds = 0.5f, .bTurn = true },
	{ .Name = TEXT("jump"), .Seconds = 1.3f, .Act = EAct::Jump, .ActAt = 0.1f },
	{ .Name = TEXT("run_jump"), .Seconds = 1.5f, .F = 1, .Act = EAct::Jump, .ActAt = 0.35f },
	{ .Name = TEXT("land_stop"), .Seconds = 0.5f, .bTurn = true },
	{ .Name = TEXT("dodge_run"), .Seconds = 1.1f, .F = 1, .Act = EAct::Dodge, .ActAt = 0.4f },
	{ .Name = TEXT("dodge_stop"), .Seconds = 0.5f },
	{ .Name = TEXT("sidestep"), .Seconds = 0.5f, .R = 1, .Act = EAct::Dodge },
	{ .Name = TEXT("rest"), .Seconds = 1.0f, .bTurn = true },
	// Backward: S with the body free to turn round, then behind a raised weapon, where she truly runs backwards.
	{ .Name = TEXT("back_ready"), .Seconds = 1.0f, .bTurn = true, .Aside = 180 },
	{ .Name = TEXT("back"), .Seconds = 1.4f, .F = -1 },
	{ .Name = TEXT("back_stop"), .Seconds = 1.0f, .bTurn = true, .Aside = 135 },
	{ .Name = TEXT("back_left"), .Seconds = 1.4f, .F = -1, .R = -1 },
	{ .Name = TEXT("back_left_stop"), .Seconds = 1.0f, .bTurn = true },
	{ .Name = TEXT("about"), .Seconds = 2.1f, .F = 1, .Keys = EPad::About, .Each = 0.7f },
	{ .Name = TEXT("aim_ready"), .Seconds = 1.1f, .bGuard = true, .bTurn = true, .Aside = 180 },
	{ .Name = TEXT("aim_back"), .Seconds = 1.4f, .F = -1, .bGuard = true },
	{ .Name = TEXT("aim_back_stop"), .Seconds = 1.0f, .bGuard = true, .bTurn = true, .Aside = 135 },
	{ .Name = TEXT("aim_back_left"), .Seconds = 1.4f, .F = -1, .R = -1, .bGuard = true },
	{ .Name = TEXT("aim_left_stop"), .Seconds = 1.2f, .bGuard = true, .bTurn = true, .Aside = -135 },
	{ .Name = TEXT("aim_back_right"), .Seconds = 1.4f, .F = -1, .R = 1, .bGuard = true },
	{ .Name = TEXT("aim_right_stop"), .Seconds = 1.2f, .bTurn = true },
	// A jump on the spot, and one from a run with the key let go in the air. Both end in more than a second with nothing held.
	{ .Name = TEXT("jump_still"), .Seconds = 2.8f, .Act = EAct::Jump, .ActAt = 0.1f },
	{ .Name = TEXT("jump_release"), .Seconds = 2.8f, .F = 1, .Keys = EPad::Brief, .Each = 0.6f, .Act = EAct::Jump, .ActAt = 0.35f },
	// The same sprint with the bow in hand. The first has the spear in the right hand and nothing in the left.
	{ .Name = TEXT("swap"), .Seconds = 1.4f, .bTurn = true, .Act = EAct::Swap },
	{ .Name = TEXT("sprint_bow"), .Seconds = 1.5f, .F = 1, .bSprint = true },
	{ .Name = TEXT("sprint_bow_stop"), .Seconds = 1.0f, .bTurn = true },
	{ .Name = TEXT("swap_back"), .Seconds = 1.4f, .bTurn = true, .Act = EAct::Swap },
	// Pictures only from here on.
	{ .Name = TEXT("p_play"), .Seconds = 1.2f, .F = 1, .Photo = TEXT("jog_play"), .PhotoAt = 1.0f },
	{ .Name = TEXT("p_idle"), .Seconds = 1.8f, .bTurn = true, .Photo = TEXT("idle_front"), .PhotoAt = 1.6f, .View = EView::Front },
	{ .Name = TEXT("p_walk"), .Seconds = 1.5f, .F = 1, .bWalk = true, .Photo = TEXT("walk_side"), .PhotoAt = 1.3f, .View = EView::Side },
	{ .Name = TEXT("p_jog"), .Seconds = 1.0f, .F = 1, .Photo = TEXT("jog_quarter"), .PhotoAt = 0.85f, .View = EView::Quarter },
	{ .Name = TEXT("p_turn"), .Seconds = 0.8f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("p_sprint"), .Seconds = 1.3f, .F = 1, .bSprint = true, .Photo = TEXT("sprint_side"), .PhotoAt = 1.1f, .View = EView::Side },
	{ .Name = TEXT("p_turn2"), .Seconds = 0.8f, .bTurn = true, .View = EView::Front },
	{ .Name = TEXT("p_reverse"), .Seconds = 1.35f, .Keys = EPad::Weave, .Each = 0.45f, .Photo = TEXT("reverse_front"), .PhotoAt = 1.0f, .View = EView::Front },
	{ .Name = TEXT("p_dodge"), .Seconds = 1.2f, .F = 1, .Act = EAct::Dodge, .ActAt = 0.4f, .Photo = TEXT("dodge_quarter"), .PhotoAt = 0.55f, .View = EView::Quarter },
};
constexpr int32 Measured = 41; // the parts before the pictures
static_assert(UE_ARRAY_COUNT(Parts) == Measured + 9);

// -CalyxStrideFilm plays this instead, with strips of pictures from a fixed side. scripts/check_stride.py --film lays them side by side.
const FPart Film[] = {
	{ .Name = TEXT("idle"), .Seconds = 1.4f, .bTurn = true },
	{ .Name = TEXT("walk"), .Seconds = 2.6f, .F = 1, .bWalk = true, .Photo = TEXT("walk"), .PhotoAt = 1.3f, .View = EView::Side, .Shots = 8, .Gap = 0.14f },
	{ .Name = TEXT("rest1"), .Seconds = 1.0f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("start"), .Seconds = 1.0f, .F = 1, .Photo = TEXT("start"), .PhotoAt = 0.03f, .View = EView::Side, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("stop"), .Seconds = 1.2f, .Photo = TEXT("stop"), .PhotoAt = 0.03f, .View = EView::Side, .Shots = 8, .Gap = 0.08f },
	{ .Name = TEXT("rest2"), .Seconds = 1.0f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("jog"), .Seconds = 1.75f, .F = 1, .Photo = TEXT("jog"), .PhotoAt = 0.75f, .View = EView::Side, .Shots = 8, .Gap = 0.08f },
	{ .Name = TEXT("rest3"), .Seconds = 1.1f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("sprint"), .Seconds = 1.55f, .F = 1, .bSprint = true, .Photo = TEXT("sprint"), .PhotoAt = 0.6f, .View = EView::Side, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest4"), .Seconds = 1.1f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("pivot"), .Seconds = 1.5f, .F = 1, .Keys = EPad::About, .Each = 0.75f, .Photo = TEXT("pivot"), .PhotoAt = 0.75f, .View = EView::Side, .Shots = 7, .Gap = 0.07f },
	{ .Name = TEXT("rest5"), .Seconds = 1.2f, .bTurn = true, .Aside = -90, .View = EView::Side },
	{ .Name = TEXT("strafe"), .Seconds = 1.75f, .R = 1, .bGuard = true, .Photo = TEXT("strafe"), .PhotoAt = 0.7f, .View = EView::Front, .Shots = 8, .Gap = 0.09f },
	{ .Name = TEXT("strafe_back"), .Seconds = 1.75f, .R = -1, .bGuard = true, .Photo = TEXT("strafe_left"), .PhotoAt = 0.7f, .View = EView::Front, .Shots = 8, .Gap = 0.09f },
	{ .Name = TEXT("rest6"), .Seconds = 1.0f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("jump"), .Seconds = 1.7f, .F = 1, .Act = EAct::Jump, .ActAt = 0.4f, .Photo = TEXT("jump"), .PhotoAt = 0.42f, .View = EView::Side, .Shots = 9, .Gap = 0.13f },
	{ .Name = TEXT("rest7"), .Seconds = 1.0f, .bTurn = true, .Aside = 180, .View = EView::Side },
	{ .Name = TEXT("back"), .Seconds = 1.5f, .F = -1, .Photo = TEXT("back"), .PhotoAt = 0.03f, .View = EView::Side, .Shots = 9, .Gap = 0.08f },
	{ .Name = TEXT("rest8"), .Seconds = 1.3f, .bGuard = true, .bTurn = true, .Aside = 180, .View = EView::Side },
	{ .Name = TEXT("aim_back"), .Seconds = 1.5f, .F = -1, .bGuard = true, .Photo = TEXT("aim_back"), .PhotoAt = 0.6f, .View = EView::Side, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest9"), .Seconds = 1.3f, .bGuard = true, .bTurn = true, .Aside = 135, .View = EView::Side },
	{ .Name = TEXT("aim_back_left"), .Seconds = 1.5f, .F = -1, .R = -1, .bGuard = true, .Photo = TEXT("aim_back_left"), .PhotoAt = 0.6f, .View = EView::Quarter, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest10"), .Seconds = 1.3f, .bGuard = true, .bTurn = true, .Aside = -135, .View = EView::Side },
	{ .Name = TEXT("aim_back_right"), .Seconds = 1.5f, .F = -1, .R = 1, .bGuard = true, .Photo = TEXT("aim_back_right"), .PhotoAt = 0.6f, .View = EView::Quarter, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest11"), .Seconds = 1.3f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("jump_up"), .Seconds = 1.1f, .Act = EAct::Jump, .ActAt = 0.1f, .Photo = TEXT("jump_up"), .PhotoAt = 0.06f, .View = EView::Side, .Shots = 9, .Gap = 0.12f },
	{ .Name = TEXT("jump_land"), .Seconds = 1.6f, .Photo = TEXT("jump_land"), .PhotoAt = 0.f, .View = EView::Side, .Shots = 9, .Gap = 0.15f },
	{ .Name = TEXT("sprint_hands"), .Seconds = 1.55f, .F = 1, .bSprint = true, .Photo = TEXT("sprint_hands"), .PhotoAt = 0.6f, .View = EView::Quarter, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest12"), .Seconds = 1.6f, .bTurn = true, .Act = EAct::Swap, .View = EView::Side },
	{ .Name = TEXT("sprint_bow"), .Seconds = 1.55f, .F = 1, .bSprint = true, .Photo = TEXT("sprint_bow"), .PhotoAt = 0.6f, .View = EView::Quarter, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest13"), .Seconds = 1.3f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("jog_cape"), .Seconds = 1.6f, .F = 1, .Photo = TEXT("jog_cape"), .PhotoAt = 0.6f, .View = EView::Cape, .Shots = 8, .Gap = 0.08f },
	{ .Name = TEXT("rest14"), .Seconds = 1.3f, .bTurn = true, .View = EView::Side },
	{ .Name = TEXT("sprint_cape"), .Seconds = 1.55f, .F = 1, .bSprint = true, .Photo = TEXT("sprint_cape"), .PhotoAt = 0.6f, .View = EView::Cape, .Shots = 8, .Gap = 0.07f },
	{ .Name = TEXT("rest15"), .Seconds = 1.0f, .View = EView::Side },
};
bool Filming() { static const bool bFilm = FParse::Param(FCommandLine::Get(), TEXT("CalyxStrideFilm")); return bFilm; }
TConstArrayView<FPart> List() { return Filming() ? MakeArrayView(Film) : MakeArrayView(Parts); }
int32 Counted() { return Filming() ? List().Num() : Measured; } // how many parts are written down

const TCHAR* Header = TEXT("part,t,part_t,dt,x,y,z,vx,vy,yaw,view,falling,dodging,sprinting,guard,phase,move,")
	TEXT("lx,ly,lz,llock,rx,ry,rz,rlock,laz,raz,px,py,pz,hx,hy,hz,hips_yaw,chest_yaw,chest_fwd,chest_side,head_yaw,lknee,rknee,stale,game_ms,render_ms,gpu_ms,clip,clip_t,clip_pace,warp,lhx,lhy,lhz,rhx,rhy,rhz\n");

/** Angle from an actor-relative direction, positive to the right. */
float Bearing(const FVector& Direction, float ActorYaw) { return FRotator::NormalizeAxis(Direction.Rotation().Yaw - ActorYaw); }
}

void FCalyxStrideCheck::Save()
{
	if (bSaved) return;
	bSaved = true;
	FString Text = CalyxStride::Header;
	for (int32 Row = 0; Columns > 0 && Row + Columns <= Data.Num(); Row += Columns)
	{
		Text += CalyxStride::List()[FMath::RoundToInt(Data[Row])].Name;
		for (int32 C = 1; C < Columns; ++C) Text += FString::Printf(TEXT(",%.4f"), Data[Row + C]);
		Text += TEXT("\n");
	}
	if (!FFileHelper::SaveStringToFile(Text, *(Directory / TEXT("stride.csv")))) UE_LOG(LogCalyx, Error, TEXT("STRIDE could not write stride.csv"));
}

void FCalyxStrideCheck::Finish(bool bPassed, const FString& Detail)
{
	if (bEnded) return;
	bEnded = true;
	Save();
	UE_LOG(LogCalyx, Display, TEXT("STRIDE %s part=%s rows=%d %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"),
		Stage < CalyxStride::List().Num() ? CalyxStride::List()[Stage].Name : TEXT("end"), Columns ? Data.Num() / Columns : 0, *Detail);
	const FVector Cost = CalyxPoseCost();
	UE_LOG(LogCalyx, Display, TEXT("STRIDE COST one Seeker's pose takes %.0f us in the middle and %.0f us at the 95th percentile, over %.0f poses"), Cost.X, Cost.Y, Cost.Z);
	FPlatformMisc::RequestExit(false);
}

/** Runs before this frame's movement, so the capsule and the bones both still describe the frame that was just shown. */
void FCalyxStrideCheck::Sample(const ACalyxController& PC, const ACalyxCharacter& Player)
{
	const USkeletalMeshComponent* M = Body.Get();
	auto At = [M](const TCHAR* Bone) { return M->GetSocketLocation(Bone); };
	const FVector P = Player.GetActorLocation(), V = Player.GetVelocity(), L = At(TEXT("ball_l")), R = At(TEXT("ball_r")), LA = At(TEXT("foot_l")), RA = At(TEXT("foot_r"));
	const FVector LH = At(TEXT("thigh_l")), RH = At(TEXT("thigh_r")), LK = At(TEXT("calf_l")), RK = At(TEXT("calf_r")), Hips = At(TEXT("pelvis")), Head = At(TEXT("head")), LW = At(TEXT("hand_l")), RW = At(TEXT("hand_r"));
	const FTransform Chest = M->GetSocketTransform(TEXT("spine_05"));
	const float Yaw = Player.GetActorRotation().Yaw, Floor = M->GetComponentLocation().Z;
	const FVector Ahead = FRotator(0, Yaw, 0).Vector(), Side(-Ahead.Y, Ahead.X, 0), Spine = Chest.GetUnitAxis(EAxis::X); // X runs up the spine and Y out of the breastbone
	auto Bend = [](const FVector& A, const FVector& B, const FVector& C) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((B - A).GetSafeNormal() | (C - B).GetSafeNormal(), -1., 1.))); };
	const FCalyxPoseReport& Q = Player.PoseReport;
	const double Row[] = {
		double(LastStage), Clock, LastTime, LastDt, P.X, P.Y, Floor, V.X, V.Y, Yaw, FRotator::NormalizeAxis(PC.GetControlRotation().Yaw),
		Player.GetCharacterMovement()->IsFalling() ? 1. : 0., Player.PoseInput.DodgeTime >= 0 ? 1. : 0., Player.bSprinting ? 1. : 0., Player.PoseInput.Guard, Q.Phase, Q.MoveWeight,
		L.X, L.Y, L.Z - Floor, Q.bLeftPlanted ? 1. : 0., R.X, R.Y, R.Z - Floor, Q.bRightPlanted ? 1. : 0., LA.Z - Floor, RA.Z - Floor,
		Hips.X, Hips.Y, Hips.Z - Floor, Head.X, Head.Y, Head.Z - Floor,
		FRotator::NormalizeAxis(CalyxStride::Bearing(RH - LH, Yaw) - 90.f), CalyxStride::Bearing(Chest.GetUnitAxis(EAxis::Y), Yaw),
		FMath::RadiansToDegrees(FMath::Atan2(Spine | Ahead, Spine.Z)), FMath::RadiansToDegrees(FMath::Atan2(Spine | Side, Spine.Z)),
		CalyxStride::Bearing(M->GetSocketTransform(TEXT("head")).GetUnitAxis(EAxis::Y), Yaw), Bend(LH, LK, LA), Bend(RH, RK, RA),
		FVector::Dist(Player.PoseInput.MeshToWorld.GetLocation(), Player.GetMesh()->GetComponentLocation()),
		FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),
		double(Q.Clip), Q.ClipTime, Q.ClipPace, Q.Warp,
		LW.X, LW.Y, LW.Z - Floor, RW.X, RW.Y, RW.Z - Floor };
	Columns = UE_ARRAY_COUNT(Row);
	for (const double X : Row) Data.Add(float(X));
}

void FCalyxStrideCheck::Drive(ACalyxController& PC, ACalyxCharacter& Player, float Dt)
{
	using namespace CalyxStride;
	const FPart& Part = List()[Stage];
	if (!bEntered)
	{
		bEntered = true;
		bActed = false;
		Shot = 0;
		if (Part.bTurn)
		{
			const FVector2D Here(Player.GetActorLocation());
			const FVector2D To = Lane[FVector2D::DistSquared(Here, Lane[0]) > FVector2D::DistSquared(Here, Lane[1]) ? 0 : 1] - Here;
			WantYaw = FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)) + Part.Aside;
		}
	}
	if (Part.Keys == EPad::Circle) { ViewYaw += 360.f * FMath::Min(Dt, Part.Seconds - Time) / Part.Seconds; WantYaw = ViewYaw; }
	else ViewYaw = FMath::FixedTurn(ViewYaw, WantYaw, 300.f * Dt);
	PC.SetControlRotation(FRotator(-6, ViewYaw, 0));

	int32 F = Part.F, R = Part.R;
	if (Part.Keys == EPad::Weave) R = int32(Time / Part.Each) % 2 ? 1 : -1; // A first
	if (Part.Keys == EPad::About && int32(Time / Part.Each) % 2) F = -F;
	if (Part.Keys == EPad::Brief && Time >= Part.Each) F = R = 0;
	if (Part.Keys == EPad::Corners)
	{
		static const int32 Square[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
		const int32* Key = Square[FMath::Min(int32(Time / Part.Each), 3)];
		F = Key[0]; R = Key[1];
	}
	// The same calls, in the same order, as ACalyxController::PostProcessInput makes for the keys.
	const FVector Move = FRotator(0, ViewYaw, 0).RotateVector(FVector(F, R, 0)).GetSafeNormal();
	if (!Move.IsNearlyZero()) Player.AddMovementInput(Move, Part.bWalk ? 185.f / 550.f : 1.f);
	if (Part.bGuard != Player.bAiming) Player.Combat->Guard(Part.bGuard);
	Player.SetAiming(Part.bGuard);
	Player.SetSprinting(Part.bSprint);
	if (Part.Act != EAct::None && !bActed && Time >= Part.ActAt)
	{
		bActed = true;
		if (Part.Act == EAct::Dodge) Player.Dodge(Move);
		else if (Part.Act == EAct::Swap) Player.SwapWeapon();
		else Player.Jump();
	}
	else if (bActed && Part.Act == EAct::Jump) Player.StopJumping();

	// A hidden obstacle would spoil every number after it.
	const bool bHeld = Part.Keys == EPad::Steady && !Move.IsNearlyZero() && Time > 0.4f && Player.GetVelocity().Size2D() < (Part.bWalk ? 110.f : 250.f);
	Blocked = bHeld ? Blocked + Dt : 0.f;
}

void FCalyxStrideCheck::Picture(ACalyxController& PC, const ACalyxCharacter& Player, float Dt)
{
	using namespace CalyxStride;
	const FPart& Part = List()[Stage];
	if (Part.View != EView::Play)
	{
		if (!Camera.IsValid())
		{
			ACameraActor* New = PC.GetWorld()->SpawnActor<ACameraActor>();
			if (!New) return Finish(false, TEXT("no camera for the portraits"));
			New->GetCameraComponent()->SetFieldOfView(38.f);
			New->GetCameraComponent()->bConstrainAspectRatio = false;
			Camera = New;
			PC.SetViewTarget(New);
			if (AHUD* Hud = PC.GetHUD()) Hud->bShowHUD = false;
		}
		// Standing still she keeps her own heading. On the move, and in reversals, the view is the steady reference.
		const float Front = Part.F == 0 && Part.Keys == EPad::Steady ? Player.GetActorRotation().Yaw : ViewYaw;
		const float Round = Part.View == EView::Front ? 8.f : Part.View == EView::Side ? 90.f : Part.View == EView::Cape ? -138.f : 42.f;
		const FVector Centre = Player.GetActorLocation() + Player.GetVelocity() * Dt; // where this frame's movement will take her
		const FVector From = Centre + FRotator(0, Front + Round, 0).Vector() * (Part.View == EView::Cape ? 330.f : 560.f) + FVector(0, 0, Part.View == EView::Cape ? 60 : 18);
		Camera->SetActorLocationAndRotation(From, (Centre - From).Rotation());
	}
	if (Part.Photo && Shot < Part.Shots && Time >= Part.PhotoAt + Shot * Part.Gap && !FScreenshotRequest::IsScreenshotRequested())
	{
		const FString Name = Part.Shots > 1 ? FString::Printf(TEXT("%s_%d.png"), Part.Photo, Shot) : FString(Part.Photo) + TEXT(".png");
		++Shot;
		FScreenshotRequest::RequestScreenshot(Directory / Name, false, false);
	}
}

void FCalyxStrideCheck::Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt)
{
	using namespace CalyxStride;
	if (bEnded) return;
	if (!bReady)
	{
		Waited += Dt;
		const bool bBusy = FAssetCompilingManager::Get().GetNumRemainingAssets() > 0;
		Settled = bBusy || Dt > 0.05f ? 0.f : Settled + Dt;
		if (Settled < 3.f)
		{
			if (Waited > 90.f) Finish(false, TEXT("the frame rate never settled"));
			return;
		}
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(&Player);
		for (USkeletalMeshComponent* M : Meshes) if (M->GetFName() == TEXT("SeekerBody")) Body = M;
		if (!Body.IsValid()) return Finish(false, TEXT("the Seeker's body is missing"));
		for (const TCHAR* Bone : { TEXT("ball_l"), TEXT("ball_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("pelvis"), TEXT("spine_05"), TEXT("head"), TEXT("hand_l"), TEXT("hand_r") })
			if (Body->GetBoneIndex(Bone) == INDEX_NONE) return Finish(false, FString::Printf(TEXT("the Seeker has no bone %s"), Bone));
		ViewYaw = WantYaw = PC.GetControlRotation().Yaw;
		Data.Reserve(50 * 240 * 55);
		bReady = true;
	}
	else if (LastStage >= 0 && LastStage < Counted() && !bSaved)
	{
		if (!Body.IsValid()) return Finish(false, TEXT("the Seeker's body went away"));
		Sample(PC, Player);
	}
	if (Stage < List().Num() && Time >= List()[Stage].Seconds)
	{
		Time = 0;
		bEntered = false;
		if (++Stage == Counted()) Save();
	}
	if (Stage >= List().Num())
	{
		if (!FScreenshotRequest::IsScreenshotRequested()) Finish(true, TEXT("movement and pictures"));
		return;
	}
	const FVector At = Player.GetActorLocation();
	const FVector2D Flat(At);
	if (At.Z < 40 || At.Z > 330 || Flat.Size() > 1480 || FVector2D::Distance(Flat, Hound) < 680 || FVector2D::Distance(Flat, Automaton) < 420)
		return Finish(false, FString::Printf(TEXT("left the flat lane at %s"), *At.ToCompactString()));
	if (!Player.CanAct()) return Finish(false, TEXT("the player was defeated"));
	if (Blocked > 0.35f) return Finish(false, FString::Printf(TEXT("blocked at %s"), *At.ToCompactString()));

	Drive(PC, Player, Dt);
	if (Filming() || Stage >= Measured) Picture(PC, Player, Dt);
	LastStage = Stage;
	LastTime = Time;
	LastDt = Dt;
	Clock += Dt;
	Time += Dt;
}
#endif
