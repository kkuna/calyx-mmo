#include "CalyxTraversalCheck.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxValley.h"
#include "CalyxWorld.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "ReachMachine.h"
#include "ScrapHound.h"
#include "UnrealClient.h"

namespace CalyxTraversalCheck
{
namespace
{
const FVector2D Lane[2] = { { -850, 250 }, { -750, -1000 } }; // flat and empty, as in CalyxStrideCheck.cpp

FString Role()
{
	FString Out;
	FParse::Value(FCommandLine::Get(), TEXT("CalyxTraversalPeer="), Out);
	return Out;
}

void Finish(const bool bPass, const FString& Why)
{
	UE_LOG(LogCalyx, Display, TEXT("TRAVERSAL %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Why);
	FPlatformMisc::RequestExit(false);
}

void ClearMachines(UWorld& World)
{
	for (TActorIterator<AReachMachine> It(&World); It; ++It) It->Destroy();
	for (TActorIterator<AScrapHound> It(&World); It; ++It) It->Destroy();
	for (TActorIterator<ABellowBull> It(&World); It; ++It) It->Destroy();
}

bool Put(ACalyxCharacter& Who, const FVector2D& At, const float Yaw, const float Above = 200)
{
	const double Ground = Valley::Ground(At);
	FHitResult Hit;
	if (!Who.GetWorld()->LineTraceSingleByObjectType(Hit, FVector(At, Ground + Above), FVector(At, Ground - 300), FCollisionObjectQueryParams(ECC_WorldStatic))) return false;
	return Who.TeleportTo(Hit.ImpactPoint + FVector(0, 0, Who.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 3), FRotator(0, Yaw, 0), false, true);
}

float Yaw(const FVector2D& From, const FVector2D& To) { return FMath::RadiansToDegrees(FMath::Atan2(To.Y - From.Y, To.X - From.X)); }

/** What she would stand on. The map the valley was made from is up to 20 cm off on slopes. */
bool Floor(const UWorld& World, const FVector2D& At, double& Z)
{
	FHitResult Hit;
	const double Map = Valley::Ground(At);
	if (!World.LineTraceSingleByObjectType(Hit, FVector(At, Map + 180), FVector(At, Map - 100), FCollisionObjectQueryParams(ECC_WorldStatic))) return false;
	Z = Hit.ImpactPoint.Z;
	return true;
}

/** Open ground that climbs between Lo and Hi degrees on every metre of a straight line. Downhill is below 0. */
bool FindHill(const UWorld& World, const float Lo, const float Hi, const int32 Metres, FVector2D& At, float& Heading)
{
	for (double X = -20000; X < 30000; X += 500) for (double Y = -20000; Y < 20000; Y += 500) for (int32 Turn = 0; Turn < 8; ++Turn)
	{
		const FVector2D P(X, Y), Way(FMath::Cos(Turn * PI / 4), FMath::Sin(Turn * PI / 4));
		bool bGood = true;
		for (int32 I = 0; bGood && I < Metres; ++I)
		{
			const FVector2D A = P + Way * 100 * I, B = A + Way * 100;
			const float Climb = FMath::RadiansToDegrees(FMath::Atan2(Valley::Ground(B) - Valley::Ground(A), 100.f));
			bGood = Valley::Contains(B, 1500) && Climb > Lo && Climb < Hi;
			double ZA = 0, ZB = 0;
			if (!bGood || !Floor(World, A, ZA) || !Floor(World, B, ZB)) { bGood = false; break; }
			for (int32 Q = 0; bGood && Q < 4; ++Q) // and evenly so, or she finds the flat spot
			{
				const FVector2D On = Way * 25 * Q;
				bGood = Floor(World, A + On, ZA) && Floor(World, B + On, ZB);
				const float Real = FMath::RadiansToDegrees(FMath::Atan2(ZB - ZA, 100.));
				bGood &= Real > Lo && Real < Hi;
			}
			if (!bGood) break;
			if (!Floor(World, A, ZA) || !Floor(World, B, ZB)) { bGood = false; break; }
			const FVector Up(0, 0, 105); // over what she steps on, with room for her shoulders
			bGood = !World.SweepTestByObjectType(FVector(A, ZA) + Up, FVector(B, ZB) + Up, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(55));
		}
		if (bGood) { At = P; Heading = Turn * 45.f; return true; }
	}
	return false;
}

// ---------------------------------------------------------------- alone: every rule

struct FSeen
{
	bool bSlid = false, bFell = false, bLowOnly = true, bStillLow = false;
	float SpeedAt = 0, Top = 0, EndSpeed = 0, After1 = 0, Distance = 0, Seconds = 0, Half = 0, HalfAfter = 0, StaminaAt = 0, StaminaEnd = 0, LowFor = 0;
	float SpeedNow = 0, Beyond = 0;
};

struct FCase
{
	const TCHAR* Name;
	TFunction<bool(ACalyxCharacter&, float&)> Place; // puts her there and says which way to run
	bool bSprint = true;
	float RunUp = 0.45f;
	float ActAt = -1; // seconds into the slide
	TFunction<void(ACalyxCharacter&)> Act;
	TFunction<FString(const FSeen&, ACalyxCharacter&)> Judge; // empty when it is right
	float Watch = 3;
};

struct FState
{
	TWeakObjectPtr<UWorld> Level;
	TArray<FCase> Cases;
	TArray<TWeakObjectPtr<AActor>> Props;
	FSeen Seen, Flat;
	FVector From = FVector::ZeroVector;
	float Settled = 0, Clock = 0, Since = -1, Ended = -1, Heading = 0;
	int32 Item = -1, Phase = 0, Good = 0, Bad = 0;
	bool bEnded = false, bActed = false;
	FString Film;  // the folder for pictures
	TWeakObjectPtr<ACameraActor> Camera;
	int32 Shot = 0;
	float ShotAt = 0;
};
FState& State() { static FState S; return S; }

void AddBox(FState& S, const FVector& Middle, const FVector& Half, const float Turn)
{
	AActor* A = S.Level->SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(A);
	Box->InitBoxExtent(Half);
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	A->SetRootComponent(Box);
	Box->RegisterComponent();
	A->SetActorLocationAndRotation(Middle, FRotator(0, Turn, 0));
	S.Props.Add(A);
}

/** In the flat lane, with something built a distance ahead of where she starts. */
TFunction<bool(ACalyxCharacter&, float&)> InLane(const float Ahead = 0, const FVector& Half = FVector::ZeroVector, const float Bottom = 0)
{
	return [=](ACalyxCharacter& Me, float& Heading)
	{
		Heading = Yaw(Lane[0], Lane[1]);
		if (!Put(Me, Lane[0], Heading)) return false;
		if (Half.X > 0)
		{
			const FVector2D At = Lane[0] + FVector2D(FRotator(0, Heading, 0).Vector()) * Ahead;
			AddBox(State(), FVector(At, Valley::Ground(At) + Bottom + Half.Z), Half, Heading);
		}
		return true;
	};
}

FString Want(const bool bTrue, const TCHAR* What) { return bTrue ? FString() : FString(What) + TEXT(". "); }

void Plan(FState& S)
{
	TArray<FCase>& C = S.Cases;
	C.Add({ TEXT("flat"), InLane(), true, 0.45f, -1, nullptr, [&S](const FSeen& A, ACalyxCharacter&)
	{
		S.Flat = A;
		return Want(A.bSlid, TEXT("no slide")) + Want(A.Distance > 540 && A.Distance < 740, TEXT("distance")) + Want(A.Seconds > 1.05f && A.Seconds < 1.45f, TEXT("time"))
			+ Want(A.Top <= A.SpeedAt + 1, TEXT("it added speed")) + Want(FMath::IsNearlyEqual(A.Half, CalyxSlide::HalfHeight, 0.5f), TEXT("not low")) + Want(A.HalfAfter > 91, TEXT("still low after"))
			+ Want(A.StaminaEnd >= A.StaminaAt - 0.005f, TEXT("it cost stamina"));
	} });
	C.Add({ TEXT("downhill"), [&S](ACalyxCharacter& Me, float& Heading)
	{
		FVector2D At;
		return FindHill(*S.Level, -21, -11, 16, At, Heading) && Put(Me, At, Heading);
	}, true, 0.45f, 1.9f, [](ACalyxCharacter& Me) { Me.Move()->PressSlide(); }, [&S](const FSeen& A, ACalyxCharacter&)
	{
		return Want(A.bSlid, TEXT("no slide")) + Want(A.After1 > S.Flat.After1 + 60, TEXT("no faster than on the flat")) + Want(A.Distance > S.Flat.Distance + 250, TEXT("no longer than on the flat"));
	} });
	C.Add({ TEXT("down a steep hill"), [&S](ACalyxCharacter& Me, float& Heading)
	{
		FVector2D At;
		return FindHill(*S.Level, -40, -24, 9, At, Heading) && Put(Me, At, Heading);
	}, true, 0.3f, 0.6f, [](ACalyxCharacter& Me) { Me.Move()->PressSlide(); }, [](const FSeen& A, ACalyxCharacter&)
	{
		return Want(A.bSlid, TEXT("no slide")) + Want(A.EndSpeed > A.SpeedAt + 20, TEXT("it did not speed up")) + Want(A.Top <= CalyxSlide::TopSpeed + 1, TEXT("over the top speed"));
	} });
	C.Add({ TEXT("up a steep hill, refused"), [&S](ACalyxCharacter& Me, float& Heading)
	{
		FVector2D At;
		return FindHill(*S.Level, 14, 30, 7, At, Heading) && Put(Me, At, Heading);
	}, true, 0.35f, -1, nullptr, [](const FSeen& A, ACalyxCharacter&) { return Want(!A.bSlid, TEXT("it slid")); }, 0.5f });
	C.Add({ TEXT("without a sprint, refused"), InLane(), false, 0.45f, -1, nullptr, [](const FSeen& A, ACalyxCharacter&) { return Want(!A.bSlid, TEXT("it slid")); }, 0.5f });
	C.Add({ TEXT("jump out"), InLane(), true, 0.45f, 0.3f, [](ACalyxCharacter& Me) { Me.Jump(); }, [](const FSeen& A, ACalyxCharacter& Me)
	{
		return Want(A.bSlid && A.bFell, TEXT("no jump")) + Want(A.Beyond > A.EndSpeed - 15 && A.Beyond < A.SpeedAt + 1, TEXT("not at her speed")) + Want(A.HalfAfter > 91, TEXT("still low"));
	}, 0.5f });
	C.Add({ TEXT("the key again"), InLane(), true, 0.45f, 0.3f, [](ACalyxCharacter& Me) { Me.Move()->PressSlide(); }, [](const FSeen& A, ACalyxCharacter&)
	{
		return Want(A.bSlid && A.Seconds < 0.36f, TEXT("it went on")) + Want(A.EndSpeed > 600, TEXT("she stopped"));
	} });
	C.Add({ TEXT("dodge"), InLane(), true, 0.45f, 0.3f, [](ACalyxCharacter& Me) { Me.Dodge(Me.GetActorRightVector()); }, [](const FSeen& A, ACalyxCharacter& Me)
	{
		return Want(A.bSlid && A.Seconds < 0.36f, TEXT("it went on")) + Want(Me.DodgeSerial > 0, TEXT("no dodge"));
	} });
	C.Add({ TEXT("attack"), InLane(), true, 0.45f, 0.3f, [](ACalyxCharacter& Me) { Me.Attack(); Me.Combat->PrimaryReleased(); }, [](const FSeen& A, ACalyxCharacter& Me)
	{
		return Want(A.bSlid && A.Seconds < 0.36f, TEXT("it went on")) + Want(Me.LastAttack.Serial > 0, TEXT("no attack"));
	} });
	C.Add({ TEXT("into a wall"), InLane(700, FVector(20, 200, 150)), true, 0.45f, -1, nullptr, [](const FSeen& A, ACalyxCharacter&)
	{
		return Want(A.bSlid, TEXT("no slide")) + Want(A.Seconds < 0.75f && A.Distance < 400, TEXT("it went on"));
	} });
	C.Add({ TEXT("under a beam 1.1 m up, ending below it"), InLane(950, FVector(350, 200, 20), 110), true, 0.45f, -1, nullptr, [](const FSeen& A, ACalyxCharacter&)
	{
		return Want(A.bSlid && A.Distance > 540, TEXT("it was stopped")) + Want(A.bStillLow, TEXT("she stood up under it")) + Want(A.HalfAfter > 91, TEXT("she never stood up"));
	}, 5 });
	C.Add({ TEXT("off an edge"), [&S](ACalyxCharacter& Me, float& Heading)
	{
		Heading = Yaw(Lane[0], Lane[1]);
		const FVector2D At = Lane[0] + FVector2D(FRotator(0, Heading, 0).Vector()) * 250;
		AddBox(S, FVector(At, Valley::Ground(At) + 100), FVector(400, 100, 100), Heading);
		return Put(Me, Lane[0], Heading, 400);
	}, true, 0.45f, -1, nullptr, [](const FSeen& A, ACalyxCharacter&)
	{
		return Want(A.bSlid && A.bFell, TEXT("she did not fall")) + Want(A.EndSpeed > 480 && FMath::Abs(A.Beyond - A.EndSpeed) < 25, TEXT("it lost the speed"));
	}, 0.4f });
}

/** Ten pictures a second from the side, then again from in front. The script lays them in strips. */
void Picture(FState& S, ACalyxController& PC, const ACalyxCharacter& Me, const float Dt)
{
	if (!S.Camera.IsValid())
	{
		S.Camera = S.Level->SpawnActor<ACameraActor>();
		S.Camera->GetCameraComponent()->SetFieldOfView(38.f);
		S.Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		PC.SetViewTarget(S.Camera.Get());
		if (AHUD* Hud = PC.GetHUD()) Hud->bShowHUD = false;
	}
	const FVector Feet = Me.GetActorLocation() - FVector(0, 0, Me.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Middle = Feet + Me.GetVelocity() * Dt + FVector(0, 0, 80);
	const FVector From = Middle + FRotator(0, S.Heading + (S.Item % 2 ? 40.f : -90.f), 0).Vector() * 520.f + FVector(0, 0, 40);
	S.Camera->SetActorLocationAndRotation(From, (Middle - From).Rotation());
	if (S.Phase != 3 || S.Clock < S.ShotAt || S.Shot >= 14 || FScreenshotRequest::IsScreenshotRequested()) return;
	S.ShotAt = S.Clock + 0.1f;
	FScreenshotRequest::RequestScreenshot(S.Film / FString::Printf(TEXT("%02d_%02d.png"), S.Item, S.Shot++), false, false);
}

void Alone(FState& S, ACalyxController& PC, ACalyxCharacter& Me, const float Dt)
{
	if (S.Phase == 0)
	{
		for (TWeakObjectPtr<AActor>& A : S.Props) if (A.IsValid()) A->Destroy();
		S.Props.Reset();
		if (++S.Item >= S.Cases.Num())
		{
			S.bEnded = true;
			return Finish(S.Bad == 0, FString::Printf(TEXT("%d right, %d wrong"), S.Good, S.Bad));
		}
		S.Seen = FSeen();
		S.Clock = 0; S.Since = S.Ended = -1; S.bActed = false;
		S.Shot = 0; S.ShotAt = 0;
		S.Phase = 1;
		Me.SetSprinting(false); Me.StopJumping();
		Me.GetCharacterMovement()->StopMovementImmediately();
		if (!S.Cases[S.Item].Place(Me, S.Heading))
		{
			++S.Bad; S.Phase = 0;
			UE_LOG(LogCalyx, Error, TEXT("TRAVERSAL no place for: %s"), S.Cases[S.Item].Name);
		}
		PC.SetControlRotation(FRotator(-10, S.Heading, 0));
		return;
	}
	const FCase& C = S.Cases[S.Item];
	const UCalyxMovement& Move = *Me.Move();
	S.Clock += Dt;
	if (S.Phase == 1) { if (S.Clock > 0.9f) { S.Phase = 2; S.Clock = 0; } return; } // landed, and rested from the last one
	const FVector Ahead = FRotator(0, S.Heading, 0).Vector();
	Me.AddMovementInput(Ahead, 1);
	Me.SetSprinting(C.bSprint);
	const float Speed = float(Me.GetVelocity().Size2D()), Half = Me.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (S.Phase == 2)
	{
		if (S.Clock < C.RunUp) return;
		S.Seen.SpeedAt = S.Seen.Top = Speed;
		S.Seen.StaminaAt = Me.Combat->Stamina01();
		S.From = Me.GetActorLocation();
		const auto Under = [](const FVector& At) { return Valley::Ground(FVector2D(At)); };
		UE_LOG(LogCalyx, Display, TEXT("TRAVERSAL at %s, feet %.0f above the map, which climbs %.0f cm over the next metre. She sees %.0f degrees ahead and %.0f under her"), *S.From.ToCompactString(),
			S.From.Z - Half - Under(S.From), Under(S.From + Ahead * 100) - Under(S.From), Move.ClimbAlong(Ahead, 0, 100), Move.ClimbAlong(Ahead, 45, 45));
		Me.Move()->PressSlide();
		S.Phase = 3; S.Clock = 0;
		return;
	}
	FSeen& A = S.Seen;
	A.bFell |= Me.GetCharacterMovement()->IsFalling();
	if (Move.IsSliding())
	{
		if (!A.bSlid) { A.bSlid = true; A.Half = Half; }
		S.Since = S.Clock;
		A.Seconds = S.Clock; A.Distance = float(FVector::Dist2D(Me.GetActorLocation(), S.From));
		A.EndSpeed = Speed; A.Top = FMath::Max(A.Top, Speed);
		if (A.After1 == 0 && S.Clock >= 0.9f) A.After1 = Speed;
		A.StaminaEnd = Me.Combat->Stamina01();
		if (C.ActAt >= 0 && S.Clock >= C.ActAt && !S.bActed) { S.bActed = true; C.Act(Me); }
		return;
	}
	if (S.Ended < 0) { S.Ended = S.Clock; A.Beyond = Speed; }
	if (Half < 91) { A.bStillLow |= S.Clock - S.Ended > 0.1f; if (S.Clock < C.Watch + 3) return; }
	if (S.Clock - S.Ended < (C.Watch < 1 ? C.Watch : 0.35f)) return;
	A.HalfAfter = Half;
	const FString Wrong = C.Judge(A, Me);
	++(Wrong.IsEmpty() ? S.Good : S.Bad);
	UE_LOG(LogCalyx, Display, TEXT("TRAVERSAL case=\"%s\" %s slid=%d %.0f cm in %.2f s, %.0f cm/s at first, %.0f at 0.9 s, %.0f at most, %.0f at the end, %.0f just after, half height %.0f then %.0f%s%s"), C.Name,
		Wrong.IsEmpty() ? TEXT("good") : TEXT("BAD"), A.bSlid, A.Distance, A.Seconds, A.SpeedAt, A.After1, A.Top, A.EndSpeed, A.Beyond, A.Half, A.HalfAfter, Wrong.IsEmpty() ? TEXT("") : TEXT(": "), *Wrong);
	S.Phase = 0;
}

// ---------------------------------------------------------------- with a friend looking on

struct FPeer
{
	int32 Turn = 0, Phase = 0;
	float Clock = 0, Waited = 0, Still = 0;
	ECalyxMove Last = ECalyxMove::None;
	FVector From = FVector::ZeroVector;
	float Low = 1000;
	float Shift = 0;
	bool bActed = false, bEnded = false, bPlaced = false, bFell = false;
};
constexpr int32 Turns = 5; // plain, plain, out with a jump, out with a dodge, plain

/** Everybody writes the same lines about the same Seeker, and the script lays them side by side. */
void Note(FPeer& P, const TCHAR* Who, const ACalyxCharacter& Her, const float Dt)
{
	const ECalyxMove Now = Her.Move()->Special();
	const FVector At = Her.GetActorLocation();
	P.Low = FMath::Min(P.Low, Her.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (Now != P.Last)
	{
		if (Now != ECalyxMove::None) { ++P.Turn; P.From = At; P.Low = 1000; P.bFell = false; }
		UE_LOG(LogCalyx, Display, TEXT("TRAVERSAL %s turn=%d move=%d at=%.1f,%.1f,%.1f low=%.0f"), Who, P.Turn, int32(Now), At.X, At.Y, At.Z, P.Low > 900 ? 0.f : P.Low);
		P.Last = Now; P.Still = 0;
	}
	if (P.Turn == 0 || P.Still < 0) return;
	P.bFell |= Her.GetCharacterMovement()->IsFalling();
	P.Still = Her.GetVelocity().IsNearlyZero(1) ? P.Still + Dt : 0;
	if (P.Still < 0.5f) return;
	UE_LOG(LogCalyx, Display, TEXT("TRAVERSAL %s turn=%d rest=%.1f,%.1f,%.1f jumped=%d"), Who, P.Turn, At.X, At.Y, At.Z, P.bFell);
	P.Still = -1;
}

ACalyxCharacter* Other(const ACalyxCharacter& Me)
{
	for (TActorIterator<ACalyxCharacter> It(Me.GetWorld()); It; ++It) if (*It != &Me) return *It;
	return nullptr;
}

void Owner(FPeer& P, FPeer& Seen, ACalyxController& PC, ACalyxCharacter& Me, const float Dt)
{
	if (!Me.Move()->IsCatchingUp()) Note(Seen, TEXT("owner"), Me, Dt);
	P.Clock += Dt;
	if (P.Phase == 0)
	{
		// The server puts both in place once both are there.
		const bool bReady = Other(Me) && FVector::Dist2D(Me.GetActorLocation(), FVector(Lane[0], 0)) < 60;
		P.Waited = bReady ? P.Waited + Dt : 0;
		if (P.Waited > 1.5f) { P.Phase = 1; P.Clock = 0; }
		return;
	}
	const FVector2D To = Lane[P.Turn % 2 ? 0 : 1], At(Me.GetActorLocation());
	const float Heading = Yaw(Lane[P.Turn % 2], To);
	PC.SetControlRotation(FRotator(-10, Heading, 0));
	UCalyxMovement& Move = *Me.Move();
	if (P.Phase == 1)
	{
		Me.AddMovementInput(FRotator(0, Yaw(At, To), 0).Vector(), 1);
		Me.SetSprinting(true);
		if (P.Clock < 0.45f) return;
		Move.Corrections = 0; Move.LargestCorrection = Move.LargestShift = 0;
		static const bool bPlain = FParse::Param(FCommandLine::Get(), TEXT("CalyxPlainDodge")); // to compare with a dodge that no slide came before
		if (!bPlain) Move.PressSlide();
		P.Phase = 2; P.Clock = 0; P.bActed = false;
		return;
	}
	if (P.Phase == 2)
	{
		if (P.Clock > 0.3f && !P.bActed)
		{
			P.bActed = true;
			P.Shift = Move.LargestShift;
			if (P.Turn == 2) Me.Jump();
			if (P.Turn == 3) Me.Dodge(FRotator(0, Heading, 0).Vector());
		}
		if (Move.IsSliding() || P.Clock < 0.2f) return;
		Me.SetSprinting(false);
		if (P.Clock < 2.3f) return;
		UE_LOG(LogCalyx, Display, TEXT("TRAVERSAL owner turn=%d corrections=%d shift=%.1f dodge=%.1f"), P.Turn + 1, Move.Corrections, P.Turn == 3 ? P.Shift : Move.LargestShift, P.Turn == 3 ? Move.LargestShift : 0.f);
		P.Phase = 3; P.Clock = 0;
		return;
	}
	// to the end of the lane, and round
	if (FVector2D::Distance(At, To) > 45 && P.Clock < 6) { Me.AddMovementInput(FRotator(0, Yaw(At, To), 0).Vector(), 1); P.Waited = P.Clock; return; }
	if (P.Clock < P.Waited + 0.6f) return;
	P.Phase = 1; P.Clock = 0;
	if (++P.Turn >= Turns) { P.bEnded = true; Finish(true, TEXT("every turn")); }
}

/** Runs on the server: no machines, both in the lane, and a word about where the owner really is. */
bool Serve(const float Dt)
{
	static FPeer P;
	UWorld* World = nullptr;
	for (const FWorldContext& C : GEngine->GetWorldContexts()) if (C.WorldType == EWorldType::Game) World = C.World();
	if (!World || !World->HasBegunPlay()) return true;
	ClearMachines(*World);
	ACalyxCharacter* Runner = nullptr;
	ACalyxCharacter* Friend = nullptr;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It) if (It->GetController()) (It->Seat == 0 ? Runner : Friend) = *It;
	if (!Runner || !Friend) { P.Waited = 0; return true; }
	if (!P.bPlaced)
	{
		P.Waited += Dt;
		if (P.Waited < 1.5f) return true;
		P.bPlaced = Put(*Friend, { -450, -400 }, 180) && Put(*Runner, Lane[0], Yaw(Lane[0], Lane[1]));
		return true;
	}
	Note(P, TEXT("server"), *Runner, Dt);
	return true;
}

const struct FServeStart
{
	FServeStart()
	{
		FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
		{
			if (Role() == TEXT("server")) FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Serve));
		});
	}
} ServeStart;
}

bool IsEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("CalyxTraversalCheck")) || !Role().IsEmpty();
	return bEnabled;
}

void Step(ACalyxController& PC, ACalyxCharacter& Player, const float Dt)
{
	static const FString Part = Role();
	static FPeer Mine, Seen;
	if (!Part.IsEmpty())
	{
		if (Mine.bEnded) return;
		if (Part == TEXT("owner")) Owner(Mine, Seen, PC, Player, Dt);
		else if (const ACalyxCharacter* Her = Other(Player)) Note(Seen, TEXT("friend"), *Her, Dt);
		return;
	}
	FState& S = State();
	if (S.bEnded) return;
	if (S.Level.Get() != Player.GetWorld()) { S = FState(); S.Level = Player.GetWorld(); Plan(S);
		if (FParse::Value(FCommandLine::Get(), TEXT("CalyxTraversalFilm="), S.Film))
		{
			TArray<FCase> Twice;
			for (const FCase& C : S.Cases)
			{
				const FString Name = C.Name;
				if (Name == TEXT("flat") || Name == TEXT("down a steep hill") || Name == TEXT("jump out") || Name.StartsWith(TEXT("vault, "))) { Twice.Add(C); Twice.Add(C); }
			}
			S.Cases = MoveTemp(Twice);
		}
	}
	if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0) return;
	S.Settled += Dt;
	ClearMachines(*Player.GetWorld());
	if (S.Settled < (S.Film.IsEmpty() ? 1.5f : 6.f)) return;
	Alone(S, PC, Player, Dt);
	if (!S.Film.IsEmpty() && !S.bEnded) Picture(S, PC, Player, Dt);
}
}
#endif
