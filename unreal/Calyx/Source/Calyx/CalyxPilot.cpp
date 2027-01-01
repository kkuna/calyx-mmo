#include "CalyxPilot.h"
#include "CalyxCharacter.h"
#include "Calyx.h"
#include "CalyxWorld.h"
#include "AssetCompilingManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "HAL/PlatformMisc.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderCore.h"
#include "UnrealClient.h"

UCalyxPilot::UCalyxPilot() { PrimaryComponentTick.bCanEverTick = true; PrimaryComponentTick.TickGroup = TG_PostUpdateWork; }

void UCalyxPilot::BeginPlay() { Super::BeginPlay(); bCapture = FParse::Value(FCommandLine::Get(), TEXT("CalyxShots="), ShotDir); }

static FInputKeyEventArgs Args(const FKey& Key, EInputEvent E, float Amount) { return FInputKeyEventArgs(GEngine->GameViewport->Viewport, UInputDeviceLibrary::GetDefaultInputDevice(), Key, E, Amount, false, FPlatformTime::Cycles64()); }

// Keys go in at the viewport, the same door real hardware events come through. The OS keyboard and mouse are never touched.
void UCalyxPilot::Hold(const FKey& Key, bool bDown)
{
	bool& Was = Keys.FindOrAdd(Key);
	if (Was == bDown || !GEngine->GameViewport) return;
	Was = bDown;
	GEngine->GameViewport->InputKey(Args(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
}
void UCalyxPilot::Tap(const FKey& Key) { Hold(Key, true); Release.Add(Key); }
void UCalyxPilot::Mouse(float X, float Y)
{
	for (const auto& [Key, D] : { TPair<FKey, float>(EKeys::MouseX, X), TPair<FKey, float>(EKeys::MouseY, Y) })
	{
		FInputKeyEventArgs A = Args(Key, IE_Axis, D);
		A.DeltaTime = GetWorld()->GetDeltaSeconds();
		A.NumSamples = 1;
		GEngine->GameViewport->InputAxis(A);
	}
}

void UCalyxPilot::TurnTo(const FVector& Point, float Dt)
{
	APlayerController* PC = GetOwner<APlayerController>();
	FVector Eye; FRotator View;
	PC->GetPlayerViewPoint(Eye, View);
	const FRotator Want = (Point - Eye).Rotation();
	const float K = FMath::Min(Dt * 9.f, 0.5f) / 0.07f; // project axis scale for raw mouse counts
	Mouse(FRotator::NormalizeAxis(Want.Yaw - View.Yaw) * K / 2.5f, FRotator::NormalizeAxis(Want.Pitch - View.Pitch) * K / 2.5f);
}

void UCalyxPilot::TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Fn)
{
	Super::TickComponent(Dt, Type, Fn);
	const ACalyxGameState* G = GetWorld()->GetGameState<ACalyxGameState>();
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(GetOwner<APlayerController>()->GetPawn());
	if (!G || !Me) return;
	if (G->GoTime == 0)
	{
#if WITH_EDITOR
		const bool bBusy = FAssetCompilingManager::Get().GetNumRemainingAssets() > 0;
#else
		const bool bBusy = false;
#endif
		Settled = bBusy || Dt > 0.05f ? 0.f : Settled + Dt;
		if (Settled > 3.f && Once(1000)) GetOwner<ACalyxController>()->ServerReady();
		return;
	}
	bB = Me->Seat == 1;
	const float T = G->GetServerWorldTimeSeconds() - G->GoTime;
	for (const FKey& K : Release) Hold(K, false);
	Release.Reset();
	if (T < 0) return;
	Script(T, Dt);
	Sample(T);
	if (bCapture) Shots(T);
	if (T > 26.f && Once(999)) { FCalyxTelemetry::Close(); FPlatformMisc::RequestExit(false); }
}

void UCalyxPilot::Script(float T, float Dt)
{
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(GetOwner<APlayerController>()->GetPawn());
	ACalyxCharacter* Other = nullptr;
	for (TActorIterator<ACalyxCharacter> It(GetWorld()); It; ++It) if (*It != Me) Other = *It;
	const FVector Target(0, 0, 128);
	auto In = [T](float A, float B) { return T >= A && T < B; };
	// Alternating D and A with no gap between them: the exact reversal the trial is about.
	auto Weave = [&](float A, float B, float Each) { const bool bOn = In(A, B); const bool bD = (int32)((T - A) / Each) % 2 == 0; return bOn ? (bD ? 1 : -1) : 0; };
	int32 Strafe = 0;
	bool bW = false, bS = false, bAim = false;
	if (!bB)
	{
		Strafe = Weave(1.f, 3.7f, 0.45f) + Weave(3.7f, 5.3f, 0.2f) + Weave(7.6f, 9.6f, 0.5f);
		bW = In(5.8f, 6.6f);
		bS = In(6.6f, 7.4f);
		bAim = In(7.5f, 9.7f) || In(13.5f, 16.1f);
		if (T > 10.f && Once(1)) Tap(EKeys::LeftMouseButton);               // spear, far out of reach: must do nothing
		if ((T > 11.f && Once(2)) || (T > 12.f && Once(3)) || (T > 13.f && Once(4))) Tap(EKeys::Q); // ends on the bow
		if (In(12.5f, 21.5f)) TurnTo(Target, Dt);
		if ((T > 14.6f && Once(5)) || (T > 15.6f && Once(6))) Tap(EKeys::LeftMouseButton);
		if (T > 16.4f && Once(7)) Tap(EKeys::Q);
		if (In(17.f, 20.f)) bW = FVector::Dist2D(Me->GetActorLocation(), Target) > 185.f;
		if ((T > 20.f && Once(8)) || (T > 20.8f && Once(9))) Tap(EKeys::LeftMouseButton);
		if (T > 21.7f && Once(10)) for (int32 I = 0; I < 5; ++I) Me->ServerAttack(); // ignores the client cooldown, as a modified client would
		if (In(22.5f, 23.1f)) Strafe = -1;
		if (T > 23.6f && Once(11)) { FCalyxTelemetry::Event(GetWorld(), TEXT("cheat_teleport"), TEXT("\"by\":900")); Me->SetActorLocation(Me->GetActorLocation() + FVector(-900, 0, 0)); }
	}
	else
	{
		if (T < 13.9f && Other) TurnTo(Other->GetActorLocation() + FVector(-60, 120, 20), Dt); // a little aside, so B's own back does not hide A
		if (T > 11.5f && Once(1)) Tap(EKeys::Q);
		bAim = In(13.95f, 16.5f);
		if (In(13.9f, 16.5f)) TurnTo(Target, Dt);
		if ((T > 15.0f && Once(2)) || (T > 16.0f && Once(3))) Tap(EKeys::LeftMouseButton);
		Strafe = Weave(17.2f, 19.f, 0.45f);
		if (In(16.5f, 26.f)) TurnTo(FVector(-60, 0, 110), Dt);
	}
	Hold(EKeys::D, Strafe > 0);
	Hold(EKeys::A, Strafe < 0);
	Hold(EKeys::W, bW);
	Hold(EKeys::S, bS);
	Hold(EKeys::RightMouseButton, bAim);
}

void UCalyxPilot::Sample(float T)
{
	if (!FCalyxTelemetry::On()) return;
	ACalyxCharacter* Me = Cast<ACalyxCharacter>(GetOwner<APlayerController>()->GetPawn());
	int32 Hp = -1;
	for (TActorIterator<ACalyxPost> It(GetWorld()); It; ++It) Hp = It->Hp;
	FString Out = FString::Printf(TEXT("\"me\":\"%s\",\"hp\":%d,\"corr\":%d,\"corrMax\":%.1f,\"ms\":%.2f,\"cpu\":%.2f,\"gpu\":%.2f"), *Me->SeatName(), Hp, Me->Move()->Corrections, Me->Move()->LargestCorrection,
		GetWorld()->GetDeltaSeconds() * 1000, FPlatformTime::ToMilliseconds(FMath::Max(GGameThreadTime, GRenderThreadTime)), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
	for (TActorIterator<ACalyxCharacter> It(GetWorld()); It; ++It)
	{
		const USkeletalMeshComponent* M = It->GetMesh();
		const FVector P = It->GetActorLocation(), V = It->GetVelocity(), L = M->GetSocketLocation(TEXT("ball_l")), R = M->GetSocketLocation(TEXT("ball_r")), H = M->GetSocketLocation(TEXT("hand_r"));
		const FVector C = M->GetSocketTransform(TEXT("spine_05")).GetUnitAxis(EAxis::Y);
		const FCalyxPoseReport& Q = It->PoseReport;
		Out += FString::Printf(TEXT(",\"%s\":{\"p\":[%.1f,%.1f],\"v\":[%.0f,%.0f],\"yaw\":%.1f,\"chest\":%.1f,\"ph\":%.3f,\"mw\":%.2f,\"tw\":%.1f,\"ln\":%.1f,\"wp\":%d,\"L\":[%.1f,%.1f,%.1f,%d],\"R\":[%.1f,%.1f,%.1f,%d],\"H\":[%.1f,%.1f,%.1f]}"), *It->SeatName(), P.X, P.Y, V.X, V.Y, It->GetActorRotation().Yaw,
			C.Rotation().Yaw, Q.Phase, Q.MoveWeight, Q.Twist, Q.Lean, (int32)It->Weapon, L.X, L.Y, L.Z, Q.bLeftPlanted ? 1 : 0, R.X, R.Y, R.Z, Q.bRightPlanted ? 1 : 0, H.X, H.Y, H.Z);
	}
	FCalyxTelemetry::Event(GetWorld(), TEXT("f"), Out);
}

void UCalyxPilot::Shots(float T)
{
	const TCHAR* Who = bB ? TEXT("B") : TEXT("A");
	auto Shoot = [&] { FScreenshotRequest::RequestScreenshot(ShotDir / FString::Printf(TEXT("%s_%05d.png"), Who, FMath::RoundToInt(T * 1000)), true, false); };
	auto In = [T](float A, float B) { return T >= A && T < B; };
	// For a closer look at the other player, B briefly watches through a second camera. It shows the same replicated character.
	if (bB)
	{
		const bool bClose = In(3.75f, 5.2f) || In(8.95f, 9.55f) || In(10.95f, 11.45f) || In(13.45f, 13.9f);
		APlayerController* PC = GetOwner<APlayerController>();
		if (!Portrait) { Portrait = GetWorld()->SpawnActor<ACameraActor>(); Portrait->GetCameraComponent()->SetFieldOfView(52.f); Portrait->GetCameraComponent()->bConstrainAspectRatio = false; }
		for (TActorIterator<ACalyxCharacter> It(GetWorld()); It; ++It)
			if (!It->IsLocallyControlled())
			{
				const FVector Side = In(13.45f, 13.9f) ? FVector(190, -230, 20) : FVector(330, -150, 25);
				const FVector At = It->GetActorLocation() + Side;
				Portrait->SetActorLocationAndRotation(At, (It->GetActorLocation() + FVector(0, 0, 5) - At).Rotation());
			}
		if (bClose != (PC->GetViewTarget() == Portrait)) PC->SetViewTarget(bClose ? (AActor*)Portrait : PC->GetPawn());
		if (bClose && T >= NextBurst) { NextBurst = T + 0.048f; Shoot(); return; }
	}
	// A short film strip of each thing worth judging, plus the matching view from the other player's screen.
	const bool bStrip = In(1.35f, 3.0f) || In(7.9f, 8.9f) || In(14.5f, 15.0f) || In(16.4f, 16.9f) || In(20.0f, 20.5f) || (!bB && In(17.6f, 18.2f));
	if (bStrip && T >= NextBurst) { NextBurst = T + 0.048f; Shoot(); return; }
	static const float Singles[] = { 0.7f, 6.3f, 10.9f, 12.0f, 14.0f, 19.5f, 22.2f };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Singles); ++I) if (T > Singles[I] && T < Singles[I] + 0.5f && Once(500 + I)) { Shoot(); return; }
}
