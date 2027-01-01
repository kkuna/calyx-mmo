#include "CalyxLoopPlayCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxDesktop.h"
#include "CalyxPreferences.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxScreen.h"
#include "CalyxSocial.h"
#include "CalyxTrainingDummy.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ScrapHound.h"
#include "SeekerAppearanceComponent.h"

#include "AssetCompilingManager.h"
#include "Camera/PlayerCameraManager.h"
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "Widgets/SWidget.h"

namespace CalyxLoopPlayCheck
{
namespace
{
	constexpr double StageTimeoutSec = 22.0;
	constexpr double MaxTargetSeconds = 3600.0;
	constexpr float InitialLitSettleSec = 1.25f;
	constexpr float WalkHoldSec = 0.50f;
	constexpr float CreateTurnHoldSec = 0.25f;
	constexpr float WarmHudSampleSec = 1.20f;
	constexpr int32 WarmHudMinFrames = 24;
	constexpr float SuspendedBlockHoldSec = 0.25f;
	constexpr float PostResumeMoveHoldSec = 0.22f;
	constexpr float HoundDangerDistCm = 620.0f;
	constexpr int32 TargetSlot = 2;
	constexpr const TCHAR* TargetSeekerName = TEXT("Vesper Reed");

	// Pre-reserved monotonic frame-time bucket capacities (zero per-frame heap allocations).
	constexpr int32 MaxWindowSamples = 16384;
	constexpr int32 MaxAllWarmSamples = 120000;

	bool IsValidAlnumId(const FString& Id)
	{
		if (Id.Len() < 4 || Id.Len() > 40)
		{
			return false;
		}
		for (const TCHAR Ch : Id)
		{
			const bool bAlnum = (Ch >= TEXT('a') && Ch <= TEXT('z'))
				|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
				|| (Ch >= TEXT('0') && Ch <= TEXT('9'));
			if (!bAlnum)
			{
				return false;
			}
		}
		return true;
	}

	struct FConfig
	{
		FString ProfileTestId;
		FString DesktopTestId;
		FString ShotsDir;
		double TargetSeconds = 0.0;
	};

	bool ParseConfig(FConfig& Out)
	{
		Out = FConfig();
		const TCHAR* CmdLine = FCommandLine::Get();
		if (!FParse::Param(CmdLine, TEXT("RenderOffscreen"))
			|| !FParse::Param(CmdLine, TEXT("CalyxProfiles"))
			|| !FParse::Param(CmdLine, TEXT("CalyxLoopPlay"))
			|| FParse::Param(CmdLine, TEXT("nullrhi"))
			|| FParse::Param(CmdLine, TEXT("CalyxLocalGuests"))
			|| FParse::Param(CmdLine, TEXT("HuntTest"))
			|| FParse::Param(CmdLine, TEXT("CalyxPilot")))
		{
			return false;
		}
		if (!FParse::Value(CmdLine, TEXT("CalyxProfileTest="), Out.ProfileTestId)
			|| !FParse::Value(CmdLine, TEXT("CalyxDesktopTest="), Out.DesktopTestId))
		{
			return false;
		}
		Out.ProfileTestId.TrimStartAndEndInline();
		Out.DesktopTestId.TrimStartAndEndInline();
		if (!IsValidAlnumId(Out.ProfileTestId) || !IsValidAlnumId(Out.DesktopTestId))
		{
			return false;
		}
		if (FParse::Value(CmdLine, TEXT("CalyxLoopPlayShots="), Out.ShotsDir))
		{
			Out.ShotsDir.TrimStartAndEndInline();
		}
		double Seconds = 0.0;
		if (FParse::Value(CmdLine, TEXT("CalyxLoopPlaySeconds="), Seconds) && FMath::IsFinite(Seconds))
		{
			Out.TargetSeconds = FMath::Clamp(Seconds, 0.0, MaxTargetSeconds);
		}
		return true;
	}

	int32 ResolveSlateUserIndex(const ACalyxController& PC)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return 0;
		}
		if (const ULocalPlayer* LP = PC.GetLocalPlayer())
		{
			const int32 Idx = FSlateApplication::Get().GetUserIndexForController(LP->GetControllerId());
			return Idx >= 0 ? Idx : 0;
		}
		return 0;
	}

	bool IsEditableTextFocused(const ACalyxController& PC)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		const uint32 UserIdx = static_cast<uint32>(ResolveSlateUserIndex(PC));
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetUserFocusedWidget(UserIdx);
		if (!Focused.IsValid())
		{
			return false;
		}
		const FName Type = Focused->GetType();
		return Type == FName(TEXT("SEditableText")) || Type == FName(TEXT("SEditableTextBox"));
	}

	FViewport* GetViewportPtr(const ACalyxController& PC)
	{
		const UWorld* World = PC.GetWorld();
		const UGameViewportClient* GVC = World ? World->GetGameViewport() : (GEngine ? GEngine->GameViewport.Get() : nullptr);
		return GVC ? GVC->Viewport : nullptr;
	}

	ACalyxTrainingDummy* FindDummy(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Exact match for CalyxStrikes.cpp over-shoulder sight ray: Origin + (0,0,55) + Right*48 + Up*22. */
	FRotator SolveOverShoulderAim(const FVector& Origin, const FVector& TargetPoint)
	{
		FRotator Aim = (TargetPoint - (Origin + FVector(0.f, 0.f, 77.f))).Rotation();
		Aim.Roll = 0.f;
		for (int32 Iter = 0; Iter < 5; ++Iter)
		{
			const FRotationMatrix Basis(Aim);
			const FVector Sight = Origin + FVector(0.f, 0.f, 55.f)
				+ Basis.GetUnitAxis(EAxis::Y) * 48.f
				+ Basis.GetUnitAxis(EAxis::Z) * 22.f;
			FRotator Next = (TargetPoint - Sight).Rotation();
			Next.Roll = 0.f;
			Next.Pitch = FMath::Clamp(Next.Pitch, -55.f, 40.f);
			Aim = Next;
		}
		return Aim;
	}

	void FacePoint(ACalyxController& PC, const ACalyxCharacter& Player, const FVector& Target)
	{
		const FVector Delta(Target.X - Player.GetActorLocation().X, Target.Y - Player.GetActorLocation().Y, 0.f);
		if (!Delta.IsNearlyZero())
		{
			FRotator Rot = Delta.Rotation();
			Rot.Pitch = -8.f;
			Rot.Roll = 0.f;
			PC.SetControlRotation(Rot);
		}
	}

	struct FFpsBucket
	{
		TArray<float> FrameMs;
		int32 MaxSamples = MaxWindowSamples;
		int64 TotalSeen = 0;
		double SumMs = 0.0;
		float MaxMs = 0.0f;

		void Init(int32 InCapacity)
		{
			MaxSamples = FMath::Max(64, InCapacity);
			FrameMs.Reset();
			FrameMs.Reserve(MaxSamples);
			TotalSeen = 0;
			SumMs = 0.0;
			MaxMs = 0.0f;
		}

		void ResetSamples()
		{
			FrameMs.Reset();
			TotalSeen = 0;
			SumMs = 0.0;
			MaxMs = 0.0f;
		}

		void Record(double WallDtMs)
		{
			if (!FMath::IsFinite(WallDtMs) || WallDtMs <= 0.05)
			{
				return;
			}
			const float Ms = static_cast<float>(WallDtMs);
			++TotalSeen;
			SumMs += WallDtMs;
			if (Ms > MaxMs)
			{
				MaxMs = Ms;
			}
			if (FrameMs.Num() < MaxSamples)
			{
				FrameMs.Add(Ms);
			}
			else
			{
				// Deterministic ring overwrite after capacity so memory stays strictly O(1).
				FrameMs[static_cast<int32>((TotalSeen - 1) % MaxSamples)] = Ms;
			}
		}

		FString FormatSummary(const TCHAR* Name) const
		{
			if (TotalSeen <= 0 || FrameMs.IsEmpty())
			{
				return FString::Printf(TEXT("bucket=%s samples=0"), Name);
			}
			TArray<float> Sorted = FrameMs;
			Sorted.Sort();
			const int32 N = Sorted.Num();
			auto Percentile = [&Sorted, N](double P) -> float
			{
				const int32 Idx = FMath::Clamp(FMath::FloorToInt(P * static_cast<double>(N - 1)), 0, N - 1);
				return Sorted[Idx];
			};

			const double AvgMs = SumMs / static_cast<double>(TotalSeen);
			const double AvgFps = AvgMs > 0.0 ? (1000.0 / AvgMs) : 0.0;
			const float P50Ms = Percentile(0.50);
			const float P95Ms = Percentile(0.95);
			const float P99Ms = Percentile(0.99);

			const int32 SlowCount = FMath::Max(1, FMath::CeilToInt(static_cast<double>(N) * 0.01));
			double SlowSum = 0.0;
			for (int32 i = N - SlowCount; i < N; ++i)
			{
				SlowSum += static_cast<double>(Sorted[i]);
			}
			const double OnePctLowMs = SlowSum / static_cast<double>(SlowCount);
			const double OnePctLowFps = OnePctLowMs > 0.0 ? (1000.0 / OnePctLowMs) : 0.0;

			return FString::Printf(
				TEXT("bucket=%s samples=%lld avgMs=%.2f avgFps=%.1f p50Ms=%.2f p95Ms=%.2f p99Ms=%.2f onePctLowFps=%.1f maxMs=%.2f"),
				Name,
				static_cast<long long>(TotalSeen),
				AvgMs,
				AvgFps,
				P50Ms,
				P95Ms,
				P99Ms,
				OnePctLowFps,
				MaxMs);
		}
	};

	enum class EStage : uint8
	{
		// Initial startup & Loop 1 profile creation
		WaitChooseReady = 0,
		ChooseSelectSlot2,
		CaptureChoose,
		ChooseOpenSlot2,
		WaitCreateFocused,
		BlurCreateName,
		WaitCreateBlurred,
		CreateStepLook,
		CreateTurnHold,
		CreateFocusName,
		WaitCreateNameRefocused,
		CreateTypeName,
		CaptureCreate,
		CreateSubmitEnter,
		WaitPlayingCommitted,

		// Per-loop gameplay cycle
		LoopBegin,
		WalkHold,
		SprintHold,
		WaitStopBeforeCombat,

		// Two Q swaps + real combat hit on Training Automaton
		Swap1Tap,
		WaitSwap1,
		CombatWaitDummyAlive,
		CombatAimAndDraw,
		CombatWaitDummyHit,
		Swap2Tap,
		WaitSwap2,

		// C and I panels + Open / Closed HUD warm FPS
		OpenCPanel,
		WaitCPanelOpen,
		CaptureCharacterSheet,
		CloseCPanel,
		WaitCPanelClosed,
		OpenIPanel,
		WaitIPanelOpen,
		IPanelPreviewRight,
		IPanelWaitPreview,
		IPanelRevertR,
		IPanelWaitReverted,
		CloseIPanel,
		WaitIPanelClosed,
		WarmFpsOpenHud,
		CaptureGameplayHud,
		WarmFpsClosedHud,

		// Standalone F11 & Alt+Enter simulated display toggle + confirmation modal (rollback + keep)
		F11TapToOpenConfirm,
		F11WaitConfirmOpen,
		CaptureDisplayConfirm,
		F11RollbackEscape,
		F11WaitRollbackDone,
		AltEnterHoldAlt,
		AltEnterTapEnter,
		AltEnterReleaseAlt,
		AltEnterWaitConfirmOpen,
		AltEnterKeepEnter,
		AltEnterWaitKept,
		F11ReturnWindowed,
		F11WaitReturnConfirm,
		F11ReturnKeepEnter,
		F11WaitReturnKept,

		// Escape menu & interactive settings via key injection + all 4 simulated quality levels
		OpenEscapeMenu,
		WaitEscapeMenuOpen,
		MenuGameplayStep,
		MenuAudioStep,
		MenuDisplayOpenTab,
		CaptureEscapeDisplay,
		MenuDisplayStep,
		MenuSwitchBackToGameTab,
		CloseEscapeMenu,
		WaitEscapeMenuClosed,

		// Chat via key injection + Slate text entry
		OpenChat,
		WaitChatFocused,
		TypeChatAndProbeKeys,
		VerifyChatBlockedAndSubmit,
		WaitChatClosed,

		// Synthetic focus loss while sprinting + Click-to-Resume + post-resume movement
		FocusLossHoldSprint,
		FocusLossDeactivate,
		FocusLossWaitInactiveStop,
		FocusLossVerifyBlocked,
		CaptureClickToResume,
		FocusLossClickResume,
		FocusLossWaitResumed,
		FocusLossVerifyPostResumeMove,
		FocusLossWaitPostResumeStop,

		// Sign out & Rejoin through real Choose -> Ready -> Playing
		WaitReadyForSignOut,
		OpenSignOutPrompt,
		ConfirmSignOut,
		WaitSignedOutToChoose,
		RejoinOpenSlot,
		RejoinWaitReady,
		RejoinTapEnterPlay,
		RejoinWaitPlaying,

		// Clean final shutdown sign-out so zero active SQLite session remains on exit
		FinalWaitReadyForSignOut,
		FinalWaitSignedOut,
		Done,
	};

	struct FRunner
	{
		bool bInitialized = false;
		bool bEnded = false;
		FConfig Cfg;
		EStage Stage = EStage::WaitChooseReady;

		double RunStartedAt = 0.0;
		double LoopStartedAt = 0.0;
		double StageEnteredAt = 0.0;
		double GlobalTimeoutSec = 180.0;
		double StartupSec = 0.0;
		double PrevTickSec = 0.0;

		int32 LoopIndex = 1;
		int32 LoopsCompleted = 0;

		float InitialLitSettled = 0.0f;
		float HoldElapsed = 0.0f;
		int32 QuietFrames = 0;
		bool bSentInStage = false;
		bool bSubFlag = false;
		int32 SubStep = 0;

		// Key state
		TArray<FKey> PendingRelease;
		TSet<FKey> HeldKeys;

		// Movement & combat tracking
		FVector WalkSpot = FVector::ZeroVector;
		FVector BowSpot = FVector::ZeroVector;
		FVector ActiveMoveGoal = FVector::ZeroVector;
		FVector RefLoc = FVector::ZeroVector;
		float PeakSpeed = 0.0f;
		bool bObservedSprint = false;
		int32 SprintLeg = 0;

		ECalyxWeapon PreSwap1Weapon = ECalyxWeapon::Spear;
		ECalyxWeapon PreSwap2Weapon = ECalyxWeapon::Bow;
		ECalyxWeapon RefWeapon = ECalyxWeapon::Spear;
		uint32 PreDummyHitId = 0;
		uint32 PreImpactSerial = 0;
		int32 CombatAttempts = 0;
		int32 TotalDummyHits = 0;

		// Display / settings tracking
		int32 ExpectedFullscreenMode = 1;
		int32 QualityStepIdx = 0;
		uint8 QualityMask = 0;
		int32 TotalQualityApplied = 0;
		FString ActiveChatMsg;

		// Screenshots (captured once on Loop 1)
		bool bShotRequested = false;
		FString ActiveShotPath;
		int32 ShotsCaptured = 0;

		// Monotonic warm FPS buckets (zero per-frame allocations)
		FFpsBucket HudOpenTotal;
		FFpsBucket HudHiddenTotal;
		FFpsBucket PanelsOpenTotal;
		FFpsBucket AllWarmTotal;
		FFpsBucket HudOpenLoop;
		FFpsBucket HudHiddenLoop;
		int32 WarmFramesInWindow = 0;
		double WarmWindowStartSec = 0.0;
		bool bHudWasHiddenByTest = false;

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StageEnteredAt = Now;
			QuietFrames = 0;
			HoldElapsed = 0.0f;
			bSentInStage = false;
			bSubFlag = false;
			SubStep = 0;
			bShotRequested = false;
			ActiveShotPath.Reset();
			WarmFramesInWindow = 0;
			WarmWindowStartSec = 0.0;
		}

		void InjectKey(ACalyxController& PC, const FKey& Key, bool bDown)
		{
			const FInputKeyEventArgs Args(
				GetViewportPtr(PC),
				UInputDeviceLibrary::GetDefaultInputDevice(),
				Key,
				bDown ? IE_Pressed : IE_Released,
				bDown ? 1.0f : 0.0f,
				false,
				FPlatformTime::Cycles64());
			PC.InputKey(Args);
		}

		void SetKeyHeld(ACalyxController& PC, const FKey& Key, bool bDown)
		{
			const bool bAlready = HeldKeys.Contains(Key);
			if (bAlready == bDown)
			{
				return;
			}
			if (bDown)
			{
				HeldKeys.Add(Key);
			}
			else
			{
				HeldKeys.Remove(Key);
			}
			InjectKey(PC, Key, bDown);
		}

		void ForcePressKey(ACalyxController& PC, const FKey& Key)
		{
			HeldKeys.Add(Key);
			InjectKey(PC, Key, true);
		}

		void TapKey(ACalyxController& PC, const FKey& Key)
		{
			SetKeyHeld(PC, Key, true);
			PendingRelease.AddUnique(Key);
		}

		bool FlushPendingReleases(ACalyxController& PC)
		{
			if (PendingRelease.IsEmpty())
			{
				return false;
			}
			TArray<FKey> ToRelease = MoveTemp(PendingRelease);
			PendingRelease.Reset();
			for (const FKey& Key : ToRelease)
			{
				SetKeyHeld(PC, Key, false);
			}
			return true;
		}

		void ReleaseAllKeys(ACalyxController& PC)
		{
			PendingRelease.Reset();
			TArray<FKey> Active = HeldKeys.Array();
			for (const FKey& Key : Active)
			{
				SetKeyHeld(PC, Key, false);
			}
		}

		void SendSlateKeyTap(const ACalyxController& PC, const FKey& Key)
		{
			if (!FSlateApplication::IsInitialized())
			{
				return;
			}
			const uint32 UserIdx = static_cast<uint32>(ResolveSlateUserIndex(PC));
			const FKeyEvent Event(Key, FModifierKeysState(), UserIdx, false, 0, 0);
			FSlateApplication::Get().ProcessKeyDownEvent(Event);
			FSlateApplication::Get().ProcessKeyUpEvent(Event);
		}

		void SendSlateText(const ACalyxController& PC, const TCHAR* Text)
		{
			if (!FSlateApplication::IsInitialized() || !Text)
			{
				return;
			}
			const uint32 UserIdx = static_cast<uint32>(ResolveSlateUserIndex(PC));
			const FModifierKeysState Mods;
			for (const TCHAR* Cursor = Text; *Cursor != TEXT('\0'); ++Cursor)
			{
				const FCharacterEvent CharEvent(*Cursor, Mods, UserIdx, false);
				FSlateApplication::Get().ProcessKeyCharEvent(CharEvent);
			}
		}

		void RestoreHudIfHidden(ACalyxController* PC)
		{
			if (bHudWasHiddenByTest && PC)
			{
				if (AHUD* Hud = PC->GetHUD())
				{
					Hud->bShowHUD = true;
				}
				bHudWasHiddenByTest = false;
			}
		}

		void Finish(ACalyxController* PC, bool bPassed, const FString& Detail)
		{
			if (bEnded)
			{
				return;
			}
			const EStage FailedStage = Stage;
			bEnded = true;
			Stage = EStage::Done;
			RestoreHudIfHidden(PC);
			if (PC)
			{
				ReleaseAllKeys(*PC);
			}
			if (bPassed)
			{
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY STATS startupSec=%.2f %s"), StartupSec, *HudOpenTotal.FormatSummary(TEXT("hud_open")));
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY STATS startupSec=%.2f %s"), StartupSec, *HudHiddenTotal.FormatSummary(TEXT("hud_hidden")));
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY STATS startupSec=%.2f %s"), StartupSec, *PanelsOpenTotal.FormatSummary(TEXT("panels_open")));
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY STATS startupSec=%.2f %s"), StartupSec, *AllWarmTotal.FormatSummary(TEXT("all_warm")));
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY PASS %s"), *Detail);
			}
			else
			{
				UE_LOG(LogCalyx, Error, TEXT("LOOPPLAY FAIL loop=%d stage=%d %s"), LoopIndex, static_cast<int32>(FailedStage), *Detail);
			}
			FPlatformMisc::RequestExit(false);
		}

		bool StepCapture(ACalyxController& PC, const TCHAR* FileName, const TCHAR* MilestoneTag, EStage NextStage, double Now)
		{
			// Only capture the fixed panel shot set on Loop 1 and only when -CalyxLoopPlayShots=<dir> is provided.
			if (LoopIndex != 1 || Cfg.ShotsDir.IsEmpty())
			{
				EnterStage(NextStage, Now);
				return true;
			}
			if (!bShotRequested)
			{
				if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0 || FScreenshotRequest::IsScreenshotRequested())
				{
					return false;
				}
				if (++QuietFrames < 3)
				{
					return false;
				}
				ActiveShotPath = Cfg.ShotsDir / FileName;
				FScreenshotRequest::RequestScreenshot(
					ActiveShotPath,
					/*bInShowUI=*/true,
					/*bAddFilenameSuffix=*/false,
					/*bHdrScreenshot=*/false,
					FIntRect(),
					/*bInRestrictToGameViewport=*/true);
				bShotRequested = true;
				return false;
			}

			if (FScreenshotRequest::IsScreenshotRequested())
			{
				return false;
			}

			const int64 Bytes = IFileManager::Get().FileSize(*ActiveShotPath);
			if (Bytes <= 0)
			{
				Finish(&PC, false, FString::Printf(TEXT("screenshot '%s' missing or empty (size=%lld)"), *ActiveShotPath, Bytes));
				return false;
			}

			++ShotsCaptured;
			UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE %s file=%s bytes=%lld"), MilestoneTag, FileName, Bytes);
			EnterStage(NextStage, Now);
			return true;
		}

		bool VerifyIsolatedPrefsPath(FString& OutPath, FString& OutError) const
		{
			OutPath = FCalPreferences::FilePath();
			if (OutPath.IsEmpty())
			{
				OutError = TEXT("FCalPreferences::FilePath() returned empty under -CalyxDesktopTest");
				return false;
			}
			if (!OutPath.Contains(TEXT("DesktopTests")) || !OutPath.Contains(Cfg.DesktopTestId) || !OutPath.EndsWith(TEXT("Preferences.ini")))
			{
				OutError = FString::Printf(TEXT("preferences path not isolated to Saved/DesktopTests/%s: %s"), *Cfg.DesktopTestId, *OutPath);
				return false;
			}
			return true;
		}

		void UpdateCourtSpots(const ACalyxTrainingDummy& Dummy)
		{
			const FVector DummyLoc = Dummy.GetActorLocation();
			const FVector DummyFwd = Dummy.GetActorForwardVector().GetSafeNormal2D();
			const FVector DummyRight(-DummyFwd.Y, DummyFwd.X, 0.f);
			// Open clearing corridor in front of the Training Automaton (outside 370 cm pulse, >1400 cm from Scrap-Hound).
			BowSpot = DummyLoc + DummyFwd * 410.f - DummyRight * 65.f;
			WalkSpot = DummyLoc + DummyFwd * 780.f - DummyRight * 90.f;
		}

		void RecordWarmFrame(const ACalyxController& PC, double WallDtMs)
		{
			if (LoopStartedAt <= 0.0 || bShotRequested || FScreenshotRequest::IsScreenshotRequested())
			{
				return;
			}
			if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
			{
				return;
			}
			// A functional pass alone can hide menu stalls. Record the stage and the latest
			// available thread timings only on slow frames. These counters can lag by a frame.
			if (WallDtMs >= 50.0)
			{
				const TCHAR* Panel = PC.IsProfileOpen() ? TEXT("profile") : PC.IsDesktopOpen() ? TEXT("menu")
					: PC.IsSocialOpen() ? TEXT("social") : TEXT("game");
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY SLOW loop=%d stage=%d panel=%s wallMs=%.2f gameMs=%.2f gameWaitMs=%.2f renderMs=%.2f renderWaitMs=%.2f gpuMs=%.2f"),
					LoopIndex, static_cast<int32>(Stage), Panel, WallDtMs,
					FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GGameThreadWaitTime),
					FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadWaitTime),
					GDynamicRHI ? FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()) : 0.f);
			}
			AllWarmTotal.Record(WallDtMs);
			if (PC.IsDesktopOpen() || PC.IsProfileOpen() || PC.IsSocialOpen())
			{
				PanelsOpenTotal.Record(WallDtMs);
			}
		}

		void Tick(ACalyxController& PC, float Dt)
		{
			if (bEnded)
			{
				return;
			}

			const double Now = FPlatformTime::Seconds();
			const double WallDtMs = (PrevTickSec > 0.0) ? ((Now - PrevTickSec) * 1000.0) : 0.0;
			PrevTickSec = Now;

			if (!bInitialized)
			{
				if (!ParseConfig(Cfg))
				{
					return;
				}
				bInitialized = true;
				RunStartedAt = Now;
				StageEnteredAt = Now;
				GlobalTimeoutSec = FMath::Max(180.0, Cfg.TargetSeconds + 240.0);
				HudOpenTotal.Init(MaxWindowSamples);
				HudHiddenTotal.Init(MaxWindowSamples);
				PanelsOpenTotal.Init(MaxWindowSamples);
				AllWarmTotal.Init(MaxAllWarmSamples);
				HudOpenLoop.Init(1024);
				HudHiddenLoop.Init(1024);
				UE_LOG(LogCalyx, Display,
					TEXT("LOOPPLAY START synthetic_offscreen=1 profileId=%s desktopId=%s targetSec=%.1f shots=%s"),
					*Cfg.ProfileTestId, *Cfg.DesktopTestId, Cfg.TargetSeconds,
					Cfg.ShotsDir.IsEmpty() ? TEXT("<none>") : *Cfg.ShotsDir);
			}

			UWorld* World = PC.GetWorld();
			if (!World || World->GetNetMode() != NM_Standalone)
			{
				Finish(&PC, false, FString::Printf(TEXT("requires NM_Standalone, got NetMode=%d"), World ? int32(World->GetNetMode()) : -1));
				return;
			}

			if (Now - RunStartedAt > GlobalTimeoutSec)
			{
				Finish(&PC, false, FString::Printf(TEXT("global timeout (%.1fs) at loop=%d stage=%d"), GlobalTimeoutSec, LoopIndex, static_cast<int32>(Stage)));
				return;
			}
			if (Now - StageEnteredAt > StageTimeoutSec)
			{
				Finish(&PC, false, FString::Printf(TEXT("stage timeout (%.1fs) at loop=%d stage=%d"), StageTimeoutSec, LoopIndex, static_cast<int32>(Stage)));
				return;
			}

			RecordWarmFrame(PC, WallDtMs);

			if (FlushPendingReleases(PC))
			{
				return;
			}

			ACalyxCharacter* Player = Cast<ACalyxCharacter>(PC.GetPawn());
			UCalyxProfileComponent* Profile = Player ? Player->Profile.Get() : nullptr;
			if (!Player || !Profile || !Player->Combat || !Player->Hunt || !PC.Desktop.IsValid())
			{
				return;
			}

			// Safety guard: never wander into the Scrap-Hound during repeated loops.
			if (Profile->Playing())
			{
				for (TActorIterator<AScrapHound> It(World); It; ++It)
				{
					if (IsValid(*It) && !It->IsActorBeingDestroyed())
					{
						const float DistToHound = FVector::Dist2D(Player->GetActorLocation(), It->GetActorLocation());
						if (DistToHound < HoundDangerDistCm)
						{
							Finish(&PC, false, FString::Printf(TEXT("player drifted too close to Scrap-Hound (%.0f cm)"), DistToHound));
							return;
						}
					}
				}
			}

			switch (Stage)
			{
			// =================================================================
			// Startup & Loop 1 Profile Chooser + Creation + Enter
			// =================================================================
			case EStage::WaitChooseReady:
			{
				if (!Profile->Enabled() || Profile->Step() != ECalProfileStep::Choose || !PC.IsProfileOpen())
				{
					return;
				}
				if (FAssetCompilingManager::Get().GetNumRemainingAssets() > 0)
				{
					return;
				}
				const UGameViewportClient* GVC = World->GetGameViewport();
				FVector2D ViewSize = FVector2D::ZeroVector;
				if (GVC)
				{
					GVC->GetViewportSize(ViewSize);
				}
				if (ViewSize.X < 640.0 || ViewSize.Y < 360.0)
				{
					return;
				}
				InitialLitSettled += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (InitialLitSettled < InitialLitSettleSec)
				{
					return;
				}
				if (!FCalScreen::Simulated())
				{
					Finish(&PC, false, TEXT("FCalScreen::Simulated() must be true in offscreen loop-play test"));
					return;
				}
				FString PrefsPath, PathErr;
				if (!VerifyIsolatedPrefsPath(PrefsPath, PathErr))
				{
					Finish(&PC, false, PathErr);
					return;
				}
				StartupSec = Now - RunStartedAt;
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE startup_ready startupSec=%.2f viewport=%.0fx%.0f prefs=%s"),
					StartupSec, ViewSize.X, ViewSize.Y, *PrefsPath);
				EnterStage(EStage::ChooseSelectSlot2, Now);
				return;
			}

			case EStage::ChooseSelectSlot2:
				// Initial SelectedChooseSlot is 1; tap Right to select Slot 2 via real chooser controls.
				TapKey(PC, EKeys::Right);
				EnterStage(EStage::CaptureChoose, Now);
				return;

			case EStage::CaptureChoose:
				StepCapture(PC, TEXT("01_choose.png"), TEXT("choose_captured"), EStage::ChooseOpenSlot2, Now);
				return;

			case EStage::ChooseOpenSlot2:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::WaitCreateFocused, Now);
				return;

			case EStage::WaitCreateFocused:
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("slot %d open failed: %s"), TargetSlot, *Profile->Notice()));
					return;
				}
				if (Profile->Step() != ECalProfileStep::Create || Profile->Busy() || !PC.IsProfileOpen())
				{
					return;
				}
				if (Profile->LocalSlot() != TargetSlot)
				{
					Finish(&PC, false, FString::Printf(TEXT("expected LocalSlot=%d, got %d"), TargetSlot, Profile->LocalSlot()));
					return;
				}
				if (!IsEditableTextFocused(PC))
				{
					return;
				}
				EnterStage(EStage::BlurCreateName, Now);
				return;

			case EStage::BlurCreateName:
				SendSlateKeyTap(PC, EKeys::Tab);
				EnterStage(EStage::WaitCreateBlurred, Now);
				return;

			case EStage::WaitCreateBlurred:
				if (IsEditableTextFocused(PC))
				{
					return;
				}
				EnterStage(EStage::CreateStepLook, Now);
				return;

			case EStage::CreateStepLook:
			{
				static const FKey Sequence[] = { EKeys::Right, EKeys::Right, EKeys::Up, EKeys::Up, EKeys::Right };
				if (SubStep < UE_ARRAY_COUNT(Sequence))
				{
					TapKey(PC, Sequence[SubStep++]);
					return;
				}
				EnterStage(EStage::CreateTurnHold, Now);
				return;
			}

			case EStage::CreateTurnHold:
				if (HoldElapsed == 0.0f)
				{
					SetKeyHeld(PC, EKeys::A, true);
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= CreateTurnHoldSec)
				{
					SetKeyHeld(PC, EKeys::A, false);
					EnterStage(EStage::CreateFocusName, Now);
				}
				return;

			case EStage::CreateFocusName:
				TapKey(PC, EKeys::N);
				EnterStage(EStage::WaitCreateNameRefocused, Now);
				return;

			case EStage::WaitCreateNameRefocused:
				if (!IsEditableTextFocused(PC))
				{
					return;
				}
				EnterStage(EStage::CreateTypeName, Now);
				return;

			case EStage::CreateTypeName:
				SendSlateText(PC, TargetSeekerName);
				EnterStage(EStage::CaptureCreate, Now);
				return;

			case EStage::CaptureCreate:
				StepCapture(PC, TEXT("02_create.png"), TEXT("create_captured"), EStage::CreateSubmitEnter, Now);
				return;

			case EStage::CreateSubmitEnter:
				if (!IsEditableTextFocused(PC))
				{
					Finish(&PC, false, TEXT("Create name box lost focus before Enter submit"));
					return;
				}
				SendSlateKeyTap(PC, EKeys::Enter);
				EnterStage(EStage::WaitPlayingCommitted, Now);
				return;

			case EStage::WaitPlayingCommitted:
				if (Profile->Busy())
				{
					return;
				}
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("Create failed: %s"), *Profile->Notice()));
					return;
				}
				if (Profile->Step() == ECalProfileStep::Ready)
				{
					if (!bSentInStage)
					{
						bSentInStage = true;
						TapKey(PC, EKeys::Enter);
					}
					return;
				}
				if (Profile->Step() != ECalProfileStep::Playing || PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				if (Profile->Progress().Name != TargetSeekerName || !Profile->Worn().bActive)
				{
					Finish(&PC, false, FString::Printf(TEXT("committed profile mismatch name='%s' active=%d"),
						*Profile->Progress().Name, Profile->Worn().bActive ? 1 : 0));
					return;
				}
				LoopStartedAt = Now;
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE profile_created_entered slot=%d name='%s'"),
					Profile->LocalSlot(), *Profile->Progress().Name);
				EnterStage(EStage::LoopBegin, Now);
				return;

			// =================================================================
			// Per-Loop Gameplay: Walk, Sprint, 2x Q Swaps, Dummy Damage
			// =================================================================
			case EStage::LoopBegin:
			{
				ACalyxTrainingDummy* Dummy = FindDummy(World);
				if (!Dummy)
				{
					Finish(&PC, false, TEXT("Training Automaton not found in Clearing"));
					return;
				}
				if (!FCalScreen::Simulated())
				{
					Finish(&PC, false, TEXT("FCalScreen::Simulated() became false during loop"));
					return;
				}
				if (!Profile->Playing() || PC.IsProfileOpen() || PC.IsDesktopOpen() || PC.IsSocialOpen()
					|| PC.IsCursorFree() || PC.Desktop->IsSuspended())
				{
					return;
				}
				RestoreHudIfHidden(&PC);
				HudOpenLoop.ResetSamples();
				HudHiddenLoop.ResetSamples();
				UpdateCourtSpots(*Dummy);

				const float DistToWalk = FVector::Dist2D(Player->GetActorLocation(), WalkSpot);
				const float DistToBow = FVector::Dist2D(Player->GetActorLocation(), BowSpot);
				ActiveMoveGoal = (DistToWalk >= DistToBow) ? WalkSpot : BowSpot;
				RefLoc = Player->GetActorLocation();
				PeakSpeed = 0.0f;
				bObservedSprint = false;
				SprintLeg = 0;

				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY LOOP_START loop=%d elapsed=%.1f targetSec=%.1f"),
					LoopIndex, Now - LoopStartedAt, Cfg.TargetSeconds);
				EnterStage(EStage::WalkHold, Now);
				return;
			}

			case EStage::WalkHold:
			{
				FacePoint(PC, *Player, ActiveMoveGoal);
				if (!bSentInStage)
				{
					bSentInStage = true;
					SetKeyHeld(PC, EKeys::W, true);
					SetKeyHeld(PC, EKeys::X, true);
					return;
				}
				if (Player->bSprinting)
				{
					Finish(&PC, false, TEXT("bSprinting became true while holding Walk (X) + Forward (W)"));
					return;
				}
				const float Speed = static_cast<float>(Player->GetVelocity().Size2D());
				PeakSpeed = FMath::Max(PeakSpeed, Speed);
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);

				const double Moved = FVector::Dist2D(Player->GetActorLocation(), RefLoc);
				const float DistToGoal = FVector::Dist2D(Player->GetActorLocation(), ActiveMoveGoal);
				if (HoldElapsed >= WalkHoldSec || DistToGoal <= 45.0f)
				{
					SetKeyHeld(PC, EKeys::W, false);
					SetKeyHeld(PC, EKeys::X, false);
					if (Moved < 35.0 || PeakSpeed < 65.0f || PeakSpeed > 340.0f)
					{
						Finish(&PC, false, FString::Printf(TEXT("walk check failed moved=%.1fcm peakSpeed=%.1fcm/s"), Moved, PeakSpeed));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE walk_ok moved=%.1fcm peakSpeed=%.1f"), Moved, PeakSpeed);
					}
					// If close to BowSpot already, sprint to WalkSpot first then back to BowSpot so sprint always gets clean distance.
					const float DistBow = FVector::Dist2D(Player->GetActorLocation(), BowSpot);
					SprintLeg = (DistBow < 240.0f) ? 0 : 1;
					ActiveMoveGoal = (SprintLeg == 0) ? WalkSpot : BowSpot;
					PeakSpeed = 0.0f;
					bObservedSprint = false;
					EnterStage(EStage::SprintHold, Now);
				}
				return;
			}

			case EStage::SprintHold:
			{
				FacePoint(PC, *Player, ActiveMoveGoal);
				if (!bSentInStage)
				{
					bSentInStage = true;
					SetKeyHeld(PC, EKeys::W, true);
					SetKeyHeld(PC, EKeys::LeftShift, true);
					return;
				}
				const float Speed = static_cast<float>(Player->GetVelocity().Size2D());
				PeakSpeed = FMath::Max(PeakSpeed, Speed);
				if (Player->bSprinting && Speed > 260.0f)
				{
					bObservedSprint = true;
				}

				const float DistGoal = FVector::Dist2D(Player->GetActorLocation(), ActiveMoveGoal);
				if (SprintLeg == 0 && DistGoal <= 75.0f)
				{
					SprintLeg = 1;
					ActiveMoveGoal = BowSpot;
					return;
				}
				if (SprintLeg == 1 && DistGoal <= 60.0f)
				{
					SetKeyHeld(PC, EKeys::W, false);
					SetKeyHeld(PC, EKeys::LeftShift, false);
					if (!bObservedSprint || PeakSpeed < 340.0f)
					{
						Finish(&PC, false, FString::Printf(TEXT("sprint check failed observed=%d peakSpeed=%.1fcm/s"),
							bObservedSprint ? 1 : 0, PeakSpeed));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE sprint_ok peakSpeed=%.1f"), PeakSpeed);
					}
					EnterStage(EStage::WaitStopBeforeCombat, Now);
				}
				return;
			}

			case EStage::WaitStopBeforeCombat:
				if (Player->GetVelocity().Size2D() >= 30.0)
				{
					return;
				}
				EnterStage(EStage::Swap1Tap, Now);
				return;

			case EStage::Swap1Tap:
				if (Player->Combat->IsSwapping())
				{
					return;
				}
				PreSwap1Weapon = Player->Weapon;
				TapKey(PC, EKeys::Q);
				EnterStage(EStage::WaitSwap1, Now);
				return;

			case EStage::WaitSwap1:
				if (Player->Combat->IsSwapping() || Player->Weapon == PreSwap1Weapon)
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE weapon_swap1_ok from=%d to=%d"),
						int32(PreSwap1Weapon), int32(Player->Weapon));
				}
				CombatAttempts = 0;
				EnterStage(EStage::CombatWaitDummyAlive, Now);
				return;

			case EStage::CombatWaitDummyAlive:
			{
				ACalyxTrainingDummy* Dummy = FindDummy(World);
				if (!Dummy)
				{
					Finish(&PC, false, TEXT("Training Automaton missing before combat"));
					return;
				}
				if (Dummy->IsDown())
				{
					return;
				}
				PC.SetControlRotation(SolveOverShoulderAim(Player->GetActorLocation(), Dummy->GetBodyWorldLocation()));
				if (++QuietFrames < 3)
				{
					return;
				}
				PreDummyHitId = Dummy->GetLastHitId();
				PreImpactSerial = Player->RecentImpacts().IsEmpty() ? 0 : Player->RecentImpacts().Last().Serial;
				EnterStage(EStage::CombatAimAndDraw, Now);
				return;
			}

			case EStage::CombatAimAndDraw:
			{
				ACalyxTrainingDummy* Dummy = FindDummy(World);
				if (!Dummy)
				{
					Finish(&PC, false, TEXT("Training Automaton missing during aim"));
					return;
				}
				PC.SetControlRotation(SolveOverShoulderAim(Player->GetActorLocation(), Dummy->GetBodyWorldLocation()));
				if (Player->Weapon == ECalyxWeapon::Bow)
				{
					if (!bSentInStage)
					{
						bSentInStage = true;
						SetKeyHeld(PC, EKeys::LeftMouseButton, true);
						return;
					}
					HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
					if ((Player->Combat->IsDrawing() && Player->Combat->Draw01() >= 0.45f) || HoldElapsed >= 0.42f)
					{
						SetKeyHeld(PC, EKeys::LeftMouseButton, false);
						EnterStage(EStage::CombatWaitDummyHit, Now);
					}
				}
				else
				{
					// Defensive path if starting weapon was already Bow and Swap1 gave Spear.
					TapKey(PC, EKeys::LeftMouseButton);
					EnterStage(EStage::CombatWaitDummyHit, Now);
				}
				return;
			}

			case EStage::CombatWaitDummyHit:
			{
				ACalyxTrainingDummy* Dummy = FindDummy(World);
				if (!Dummy)
				{
					Finish(&PC, false, TEXT("Training Automaton missing while awaiting hit"));
					return;
				}
				int32 ConfirmedDamage = 0;
				for (const FCalyxImpact& Imp : Player->RecentImpacts())
				{
					if (Imp.Serial > PreImpactSerial && Imp.Target.Get() == Dummy && Imp.Amount > 0)
					{
						ConfirmedDamage = Imp.Amount;
						break;
					}
				}
				if (Dummy->GetLastHitId() > PreDummyHitId && ConfirmedDamage > 0)
				{
					++TotalDummyHits;
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE dummy_damaged_ok dmg=%d dummyHp=%d/%d"),
							ConfirmedDamage, Dummy->GetHp(), Dummy->GetMaxHp());
					}
					EnterStage(EStage::Swap2Tap, Now);
					return;
				}
				if (Now - StageEnteredAt > 1.8)
				{
					if (++CombatAttempts <= 2)
					{
						EnterStage(EStage::CombatWaitDummyAlive, Now);
						return;
					}
					Finish(&PC, false, FString::Printf(TEXT("failed to land real Bow hit on Training Automaton (hitId=%u)"),
						Dummy->GetLastHitId()));
				}
				return;
			}

			case EStage::Swap2Tap:
				if (Player->Combat->IsDrawing() || Player->Combat->IsSwapping() || Player->Combat->Action() != ECalAction::None)
				{
					return;
				}
				PreSwap2Weapon = Player->Weapon;
				TapKey(PC, EKeys::Q);
				EnterStage(EStage::WaitSwap2, Now);
				return;

			case EStage::WaitSwap2:
				if (Player->Combat->IsSwapping() || Player->Weapon == PreSwap2Weapon)
				{
					return;
				}
				if (Player->Weapon != PreSwap1Weapon)
				{
					Finish(&PC, false, TEXT("second Q swap did not restore original weapon"));
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE weapon_swap2_ok restored=%d"), int32(Player->Weapon));
				}
				EnterStage(EStage::OpenCPanel, Now);
				return;

			// =================================================================
			// C and I Panels + Open HUD & Closed HUD Warm Frame Rate Windows
			// =================================================================
			case EStage::OpenCPanel:
				TapKey(PC, EKeys::C);
				EnterStage(EStage::WaitCPanelOpen, Now);
				return;

			case EStage::WaitCPanelOpen:
				if (!PC.IsProfileOpen() || !PC.IsCursorFree())
				{
					return;
				}
				EnterStage(EStage::CaptureCharacterSheet, Now);
				return;

			case EStage::CaptureCharacterSheet:
				StepCapture(PC, TEXT("03_character_sheet.png"), TEXT("character_sheet_captured"), EStage::CloseCPanel, Now);
				return;

			case EStage::CloseCPanel:
				TapKey(PC, EKeys::C);
				EnterStage(EStage::WaitCPanelClosed, Now);
				return;

			case EStage::WaitCPanelClosed:
				if (PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				EnterStage(EStage::OpenIPanel, Now);
				return;

			case EStage::OpenIPanel:
				TapKey(PC, EKeys::I);
				EnterStage(EStage::WaitIPanelOpen, Now);
				return;

			case EStage::WaitIPanelOpen:
				if (!PC.IsProfileOpen() || !PC.IsCursorFree())
				{
					return;
				}
				EnterStage(EStage::IPanelPreviewRight, Now);
				return;

			case EStage::IPanelPreviewRight:
				// Highlight & live-preview Bag[1] (Copper Guards), then cancel cleanly with R so gear stays repeatable.
				TapKey(PC, EKeys::Right);
				EnterStage(EStage::IPanelWaitPreview, Now);
				return;

			case EStage::IPanelWaitPreview:
				if (!Player->Outfit || !Player->Outfit->WearsGuards())
				{
					return;
				}
				EnterStage(EStage::IPanelRevertR, Now);
				return;

			case EStage::IPanelRevertR:
				TapKey(PC, EKeys::R);
				EnterStage(EStage::IPanelWaitReverted, Now);
				return;

			case EStage::IPanelWaitReverted:
				if (!Player->Outfit || Player->Outfit->WearsGuards())
				{
					return;
				}
				EnterStage(EStage::CloseIPanel, Now);
				return;

			case EStage::CloseIPanel:
				TapKey(PC, EKeys::Escape);
				EnterStage(EStage::WaitIPanelClosed, Now);
				return;

			case EStage::WaitIPanelClosed:
				if (PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE ci_panels_ok"));
				}
				EnterStage(EStage::WarmFpsOpenHud, Now);
				return;

			case EStage::WarmFpsOpenHud:
			{
				if (PC.IsProfileOpen() || PC.IsDesktopOpen() || PC.IsSocialOpen() || PC.IsCursorFree())
				{
					return;
				}
				if (AHUD* Hud = PC.GetHUD())
				{
					Hud->bShowHUD = true;
				}
				if (++QuietFrames <= 4)
				{
					return;
				}
				if (WarmWindowStartSec <= 0.0)
				{
					WarmWindowStartSec = Now;
				}
				HudOpenTotal.Record(WallDtMs);
				HudOpenLoop.Record(WallDtMs);
				++WarmFramesInWindow;
				if ((Now - WarmWindowStartSec) >= WarmHudSampleSec && WarmFramesInWindow >= WarmHudMinFrames)
				{
					EnterStage(EStage::CaptureGameplayHud, Now);
				}
				return;
			}

			case EStage::CaptureGameplayHud:
				StepCapture(PC, TEXT("04_gameplay_hud.png"), TEXT("gameplay_hud_captured"), EStage::WarmFpsClosedHud, Now);
				return;

			case EStage::WarmFpsClosedHud:
			{
				AHUD* Hud = PC.GetHUD();
				if (!Hud)
				{
					Finish(&PC, false, TEXT("APlayerController::GetHUD() returned null"));
					return;
				}
				if (!bSentInStage)
				{
					bSentInStage = true;
					Hud->bShowHUD = false;
					bHudWasHiddenByTest = true;
					return;
				}
				if (++QuietFrames <= 4)
				{
					return;
				}
				if (WarmWindowStartSec <= 0.0)
				{
					WarmWindowStartSec = Now;
				}
				HudHiddenTotal.Record(WallDtMs);
				HudHiddenLoop.Record(WallDtMs);
				++WarmFramesInWindow;
				if ((Now - WarmWindowStartSec) >= WarmHudSampleSec && WarmFramesInWindow >= WarmHudMinFrames)
				{
					RestoreHudIfHidden(&PC);
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE hud_open_closed_ok openSamples=%lld hiddenSamples=%lld"),
							static_cast<long long>(HudOpenLoop.TotalSeen), static_cast<long long>(HudHiddenLoop.TotalSeen));
					}
					EnterStage(EStage::F11TapToOpenConfirm, Now);
				}
				return;
			}

			// =================================================================
			// Real F11 & Alt+Enter Simulated Display Mode + Confirm (Rollback & Keep)
			// =================================================================
			case EStage::F11TapToOpenConfirm:
				if (!FCalScreen::Simulated())
				{
					Finish(&PC, false, TEXT("FCalScreen::Simulated() was false before F11 test"));
					return;
				}
				if (FCalScreen::Current().Mode != 0)
				{
					Finish(&PC, false, FString::Printf(TEXT("expected Windowed (0) before F11, got Mode=%d"), FCalScreen::Current().Mode));
					return;
				}
				TapKey(PC, EKeys::F11);
				EnterStage(EStage::F11WaitConfirmOpen, Now);
				return;

			case EStage::F11WaitConfirmOpen:
			{
				const int32 Mode = FCalScreen::Current().Mode;
				if (!PC.IsDesktopOpen() || !PC.IsCursorFree() || Mode == 0)
				{
					return;
				}
				ExpectedFullscreenMode = Mode;
				EnterStage(EStage::CaptureDisplayConfirm, Now);
				return;
			}

			case EStage::CaptureDisplayConfirm:
				StepCapture(PC, TEXT("05_display_confirm.png"), TEXT("display_confirm_captured"), EStage::F11RollbackEscape, Now);
				return;

			case EStage::F11RollbackEscape:
				TapKey(PC, EKeys::Escape);
				EnterStage(EStage::F11WaitRollbackDone, Now);
				return;

			case EStage::F11WaitRollbackDone:
				if (PC.IsDesktopOpen() || PC.IsCursorFree() || FCalScreen::Current().Mode != 0)
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE f11_rollback_ok revertedTo=0"));
				}
				EnterStage(EStage::AltEnterHoldAlt, Now);
				return;

			case EStage::AltEnterHoldAlt:
				SetKeyHeld(PC, EKeys::LeftAlt, true);
				EnterStage(EStage::AltEnterTapEnter, Now);
				return;

			case EStage::AltEnterTapEnter:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::AltEnterReleaseAlt, Now);
				return;

			case EStage::AltEnterReleaseAlt:
				SetKeyHeld(PC, EKeys::LeftAlt, false);
				EnterStage(EStage::AltEnterWaitConfirmOpen, Now);
				return;

			case EStage::AltEnterWaitConfirmOpen:
				if (!PC.IsDesktopOpen() || !PC.IsCursorFree() || FCalScreen::Current().Mode != ExpectedFullscreenMode)
				{
					return;
				}
				if (++QuietFrames < 2)
				{
					return;
				}
				EnterStage(EStage::AltEnterKeepEnter, Now);
				return;

			case EStage::AltEnterKeepEnter:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::AltEnterWaitKept, Now);
				return;

			case EStage::AltEnterWaitKept:
				if (PC.IsDesktopOpen() || PC.IsCursorFree() || FCalScreen::Current().Mode != ExpectedFullscreenMode)
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE alt_enter_keep_ok mode=%d"), ExpectedFullscreenMode);
				}
				EnterStage(EStage::F11ReturnWindowed, Now);
				return;

			case EStage::F11ReturnWindowed:
				if (++QuietFrames < 2)
				{
					return;
				}
				TapKey(PC, EKeys::F11);
				EnterStage(EStage::F11WaitReturnConfirm, Now);
				return;

			case EStage::F11WaitReturnConfirm:
				if (!PC.IsDesktopOpen() || !PC.IsCursorFree() || FCalScreen::Current().Mode != 0)
				{
					return;
				}
				if (++QuietFrames < 2)
				{
					return;
				}
				EnterStage(EStage::F11ReturnKeepEnter, Now);
				return;

			case EStage::F11ReturnKeepEnter:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::F11WaitReturnKept, Now);
				return;

			case EStage::F11WaitReturnKept:
				if (PC.IsDesktopOpen() || PC.IsCursorFree() || FCalScreen::Current().Mode != 0)
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE display_fullscreen_roundtrip_ok"));
				}
				EnterStage(EStage::OpenEscapeMenu, Now);
				return;

			// =================================================================
			// Escape Menu & Interactive Settings via Key Injection + 4 Quality Levels
			// =================================================================
			case EStage::OpenEscapeMenu:
				if (++QuietFrames < 2)
				{
					return;
				}
				TapKey(PC, EKeys::Escape);
				EnterStage(EStage::WaitEscapeMenuOpen, Now);
				return;

			case EStage::WaitEscapeMenuOpen:
				if (IsEngineExitRequested())
				{
					Finish(&PC, false, TEXT("Escape requested engine exit instead of opening Desktop menu"));
					return;
				}
				if (!PC.IsDesktopOpen() || !PC.IsCursorFree())
				{
					return;
				}
				EnterStage(EStage::MenuGameplayStep, Now);
				return;

			case EStage::MenuGameplayStep:
			{
				// Tab 2 (Gameplay, starts at Row 0):
				// 0: Two (tab) -> 1: Right (+Sens) -> 2: verify+Left (-Sens) -> 3: verify+Down -> 4: Down (Row 2 ReduceShake)
				// 5: Enter (true) -> 6: verify+Enter (false) -> 7..10: Down x4 (Row 6 CombatLog)
				// 11: Enter (toggle Log) -> 12: optional second Enter on Loop 2+ so Log stays true
				// 13..14: Down x2 (wrap Row 6 -> Row 0) -> 15: verify disk round-trip
				const FCalPreferences& Prefs = PC.Desktop->Prefs;
				switch (SubStep)
				{
				case 0: TapKey(PC, EKeys::Two); ++SubStep; return;
				case 1: TapKey(PC, EKeys::Right); ++SubStep; return;
				case 2:
					if (Prefs.Sensitivity < 1.02f)
					{
						Finish(&PC, false, FString::Printf(TEXT("Gameplay Sensitivity Right did not increase (%.3f)"), Prefs.Sensitivity));
						return;
					}
					TapKey(PC, EKeys::Left); ++SubStep; return;
				case 3:
					if (!FMath::IsNearlyEqual(Prefs.Sensitivity, 1.0f, 1e-3f))
					{
						Finish(&PC, false, FString::Printf(TEXT("Gameplay Sensitivity Left did not restore 1.0 (%.3f)"), Prefs.Sensitivity));
						return;
					}
					TapKey(PC, EKeys::Down); ++SubStep; return;
				case 4: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 5: TapKey(PC, EKeys::Enter); ++SubStep; return;
				case 6:
					if (!Prefs.bReduceShake)
					{
						Finish(&PC, false, TEXT("Gameplay ReduceShake toggle did not turn ON"));
						return;
					}
					TapKey(PC, EKeys::Enter); ++SubStep; return;
				case 7:
					if (Prefs.bReduceShake)
					{
						Finish(&PC, false, TEXT("Gameplay ReduceShake toggle did not turn OFF"));
						return;
					}
					TapKey(PC, EKeys::Down); ++SubStep; return;
				case 8: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 9: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 10: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 11: TapKey(PC, EKeys::Enter); ++SubStep; return;
				case 12:
					if (LoopIndex == 1)
					{
						if (!Prefs.bLog)
						{
							Finish(&PC, false, TEXT("Gameplay CombatLog toggle did not turn ON on Loop 1"));
							return;
						}
						TapKey(PC, EKeys::Down);
						SubStep = 14;
						return;
					}
					if (Prefs.bLog)
					{
						Finish(&PC, false, TEXT("Gameplay CombatLog toggle did not flip OFF on repeat loop"));
						return;
					}
					TapKey(PC, EKeys::Enter);
					++SubStep;
					return;
				case 13:
					if (!Prefs.bLog)
					{
						Finish(&PC, false, TEXT("Gameplay CombatLog did not restore ON"));
						return;
					}
					TapKey(PC, EKeys::Down); ++SubStep; return;
				case 14: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 15:
				{
					FString PrefsPath, PathErr;
					if (!VerifyIsolatedPrefsPath(PrefsPath, PathErr))
					{
						Finish(&PC, false, PathErr);
						return;
					}
					FCalPreferences Reloaded;
					Reloaded.Load();
					if (!Reloaded.bLog || !FMath::IsNearlyEqual(Reloaded.Sensitivity, 1.0f, 1e-3f))
					{
						Finish(&PC, false, TEXT("isolated Preferences.ini Load() did not reflect interactive menu edits"));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE settings_gameplay_ok file=%s"), *PrefsPath);
					}
					EnterStage(EStage::MenuAudioStep, Now);
					return;
				}
				default:
					return;
				}
			}

			case EStage::MenuAudioStep:
			{
				const FCalPreferences& Prefs = PC.Desktop->Prefs;
				switch (SubStep)
				{
				case 0: TapKey(PC, EKeys::Four); ++SubStep; return;
				case 1: TapKey(PC, EKeys::Left); ++SubStep; return;
				case 2:
					if (!FMath::IsNearlyEqual(Prefs.Master, 0.95f, 1e-3f))
					{
						Finish(&PC, false, FString::Printf(TEXT("Audio Master Left expected 0.95, got %.3f"), Prefs.Master));
						return;
					}
					TapKey(PC, EKeys::Right); ++SubStep; return;
				case 3:
					if (!FMath::IsNearlyEqual(Prefs.Master, 1.0f, 1e-3f))
					{
						Finish(&PC, false, FString::Printf(TEXT("Audio Master Right expected 1.00, got %.3f"), Prefs.Master));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE settings_audio_ok"));
					}
					EnterStage(EStage::MenuDisplayOpenTab, Now);
					return;
				default:
					return;
				}
			}

			case EStage::MenuDisplayOpenTab:
				TapKey(PC, EKeys::Three);
				EnterStage(EStage::CaptureEscapeDisplay, Now);
				return;

			case EStage::CaptureEscapeDisplay:
				QualityStepIdx = 0;
				QualityMask = 0;
				StepCapture(PC, TEXT("06_escape_menu_display.png"), TEXT("escape_display_captured"), EStage::MenuDisplayStep, Now);
				return;

			case EStage::MenuDisplayStep:
			{
				// Display tab starts at Row 0, Current.Mode == 0, Current.Quality == 2 (High).
				// SubSteps:
				//   0..1: Down x2 -> Row 2 (Quality)
				// Rows: 0 Mode, 1 Resolution, 2 Quality, 3 Frame Limit, 4 Apply. Steps numbered 1xx are the second tap across the Frame Limit row.
				//   2..5: Rollback check: Right (Epic=3) -> Down x2 (Row 4 Apply) -> Enter (Apply) -> verify Q==3 & Escape (Rollback)
				//   6: verify Q==2 after rollback -> enter Quality loop (SubStep 10..15 x4 for Q = 3, 0, 1, 2)
				//   20..29: Exclusive Mode (2) rollback check from Row 3: Up x3 (Row 0) -> Right x2 (Exclusive) -> Down x3 (Row 3) -> Enter -> verify Mode==2 & Escape -> verify Mode==0 -> Up x3 (Row 0)
				if (!FCalScreen::Simulated())
				{
					Finish(&PC, false, TEXT("FCalScreen::Simulated() became false inside Display menu"));
					return;
				}
				switch (SubStep)
				{
				case 0: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 1: TapKey(PC, EKeys::Down); ++SubStep; return;
				case 2: TapKey(PC, EKeys::Right); ++SubStep; return; // Draft Quality 2 -> 3
				case 3: TapKey(PC, EKeys::Down); SubStep = 103; return; // Row 3 Frame Limit
				case 103: TapKey(PC, EKeys::Down); SubStep = 4; return; // Row 4 Apply
				case 4: TapKey(PC, EKeys::Enter); ++SubStep; return; // Apply temporary -> Confirm modal
				case 5:
					if (FCalScreen::Current().Quality != 3)
					{
						Finish(&PC, false, FString::Printf(TEXT("Display Apply expected simulated Quality=3, got %d"), FCalScreen::Current().Quality));
						return;
					}
					TapKey(PC, EKeys::Escape); // Rollback!
					++SubStep;
					return;
				case 6:
					if (FCalScreen::Current().Quality != 2 || !PC.IsDesktopOpen())
					{
						Finish(&PC, false, FString::Printf(TEXT("Display Quality rollback expected Q=2 & menu open, got Q=%d open=%d"),
							FCalScreen::Current().Quality, PC.IsDesktopOpen() ? 1 : 0));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE quality_rollback_ok revertedTo=2"));
					}
					QualityStepIdx = 0;
					QualityMask = 0;
					SubStep = 10;
					return;

				// Loop over all 4 quality tiers: 3 (Epic), 0 (Low), 1 (Medium), 2 (High)
				case 10: TapKey(PC, EKeys::Up); SubStep = 110; return; // Row 4 -> Row 3 (Frame Limit)
				case 110: TapKey(PC, EKeys::Up); SubStep = 11; return; // Row 3 -> Row 2 (Quality)
				case 11: TapKey(PC, EKeys::Right); ++SubStep; return; // Next Quality mod 4
				case 12: TapKey(PC, EKeys::Down); SubStep = 112; return; // Row 2 -> Row 3 (Frame Limit)
				case 112: TapKey(PC, EKeys::Down); SubStep = 13; return; // Row 3 -> Row 4 (Apply)
				case 13: TapKey(PC, EKeys::Enter); ++SubStep; return; // Apply -> Confirm modal
				case 14:
				{
					static const int32 Targets[4] = { 3, 0, 1, 2 };
					const int32 ExpectedQ = Targets[QualityStepIdx];
					if (FCalScreen::Current().Quality != ExpectedQ)
					{
						Finish(&PC, false, FString::Printf(TEXT("simulated Quality step %d expected %d, got %d"),
							QualityStepIdx, ExpectedQ, FCalScreen::Current().Quality));
						return;
					}
					TapKey(PC, EKeys::Enter); // Keep!
					++SubStep;
					return;
				}
				case 15:
				{
					static const int32 Targets[4] = { 3, 0, 1, 2 };
					const int32 ExpectedQ = Targets[QualityStepIdx];
					if (FCalScreen::Current().Quality != ExpectedQ)
					{
						Finish(&PC, false, FString::Printf(TEXT("simulated Quality Keep expected %d, got %d"),
							ExpectedQ, FCalScreen::Current().Quality));
						return;
					}
					QualityMask |= static_cast<uint8>(1u << ExpectedQ);
					++TotalQualityApplied;
					++QualityStepIdx;
					if (QualityStepIdx < 4)
					{
						SubStep = 10;
						return;
					}
					if (QualityMask != 0x0F)
					{
						Finish(&PC, false, FString::Printf(TEXT("did not exercise all 4 quality levels (mask=0x%x)"), QualityMask));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE quality_all4_ok mask=0x%x"), QualityMask);
					}
					SubStep = 20;
					return;
				}

				// Simulated Exclusive Fullscreen (Mode 2) Apply + Rollback, then return Display focus to Row 0
				case 20: TapKey(PC, EKeys::Up); SubStep = 120; return; // Row 4 -> 3
				case 120: TapKey(PC, EKeys::Up); SubStep = 21; return; // Row 3 -> 2
				case 21: TapKey(PC, EKeys::Up); ++SubStep; return;    // Row 2 -> 1
				case 22: TapKey(PC, EKeys::Up); ++SubStep; return;    // Row 1 -> 0 (Mode)
				case 23: TapKey(PC, EKeys::Right); ++SubStep; return; // Mode 0 -> 1
				case 24: TapKey(PC, EKeys::Right); ++SubStep; return; // Mode 1 -> 2 (Exclusive)
				case 25: TapKey(PC, EKeys::Down); ++SubStep; return;  // Row 0 -> 1
				case 26: TapKey(PC, EKeys::Down); ++SubStep; return;  // Row 1 -> 2
				case 27: TapKey(PC, EKeys::Down); SubStep = 127; return; // Row 2 -> 3 (Frame Limit)
				case 127: TapKey(PC, EKeys::Down); SubStep = 28; return; // Row 3 -> 4 (Apply)
				case 28: TapKey(PC, EKeys::Enter); ++SubStep; return; // Apply Exclusive
				case 29:
					if (FCalScreen::Current().Mode != 2)
					{
						Finish(&PC, false, FString::Printf(TEXT("Display Exclusive Apply expected Mode=2, got %d"), FCalScreen::Current().Mode));
						return;
					}
					TapKey(PC, EKeys::Escape); // Rollback Exclusive -> Windowed (0)
					++SubStep;
					return;
				case 30:
					if (FCalScreen::Current().Mode != 0)
					{
						Finish(&PC, false, FString::Printf(TEXT("Display Exclusive Rollback expected Mode=0, got %d"), FCalScreen::Current().Mode));
						return;
					}
					TapKey(PC, EKeys::Up); SubStep = 130; return; // Row 4 -> 3
				case 130: TapKey(PC, EKeys::Up); SubStep = 31; return; // Row 3 -> 2
				case 31: TapKey(PC, EKeys::Up); ++SubStep; return; // Row 2 -> 1
				case 32: TapKey(PC, EKeys::Up); ++SubStep; return; // Row 1 -> 0
				case 33:
					EnterStage(EStage::MenuSwitchBackToGameTab, Now);
					return;
				default:
					return;
				}
			}

			case EStage::MenuSwitchBackToGameTab:
				TapKey(PC, EKeys::One);
				EnterStage(EStage::CloseEscapeMenu, Now);
				return;

			case EStage::CloseEscapeMenu:
				TapKey(PC, EKeys::Escape);
				EnterStage(EStage::WaitEscapeMenuClosed, Now);
				return;

			case EStage::WaitEscapeMenuClosed:
				if (IsEngineExitRequested())
				{
					Finish(&PC, false, TEXT("Escape requested engine exit while closing Desktop menu"));
					return;
				}
				if (PC.IsDesktopOpen() || PC.IsCursorFree() || CalyxPrefs::Suspended(World))
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE menu_settings_ok"));
				}
				RefLoc = Player->GetActorLocation();
				RefWeapon = Player->Weapon;
				EnterStage(EStage::OpenChat, Now);
				return;

			// =================================================================
			// Chat (Open, Type + Block Gameplay Keys, Submit, Verify Delivery)
			// =================================================================
			case EStage::OpenChat:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::WaitChatFocused, Now);
				return;

			case EStage::WaitChatFocused:
				if (!PC.IsSocialOpen() || !PC.IsCursorFree() || !IsEditableTextFocused(PC))
				{
					return;
				}
				EnterStage(EStage::TypeChatAndProbeKeys, Now);
				return;

			case EStage::TypeChatAndProbeKeys:
				ActiveChatMsg = FString::Printf(TEXT("wasd eq loop %d ok"), LoopIndex);
				SendSlateText(PC, *ActiveChatMsg);
				TapKey(PC, EKeys::W);
				TapKey(PC, EKeys::LeftShift);
				TapKey(PC, EKeys::Q);
				TapKey(PC, EKeys::RightMouseButton);
				EnterStage(EStage::VerifyChatBlockedAndSubmit, Now);
				return;

			case EStage::VerifyChatBlockedAndSubmit:
				if (++QuietFrames < 2)
				{
					return;
				}
				if (!PC.IsSocialOpen() || !IsEditableTextFocused(PC))
				{
					Finish(&PC, false, TEXT("chat lost open/focused state before submit"));
					return;
				}
				if (FVector::Dist2D(Player->GetActorLocation(), RefLoc) > 1.5
					|| Player->bSprinting
					|| Player->bAiming
					|| Player->Weapon != RefWeapon
					|| Player->GetCharacterMovement()->IsFalling())
				{
					Finish(&PC, false, TEXT("player moved or acted while typing in chat"));
					return;
				}
				SendSlateKeyTap(PC, EKeys::Enter);
				EnterStage(EStage::WaitChatClosed, Now);
				return;

			case EStage::WaitChatClosed:
			{
				if (PC.IsSocialOpen() || PC.IsCursorFree())
				{
					return;
				}
				if (FVector::Dist2D(Player->GetActorLocation(), RefLoc) > 1.5 || Player->Weapon != RefWeapon)
				{
					Finish(&PC, false, TEXT("player moved or swapped weapon when submitting chat"));
					return;
				}
				const ACalyxPlayerState* PS = PC.GetPlayerState<ACalyxPlayerState>();
				const bool bDelivered = PS && PS->GetVisibleChatHistory().ContainsByPredicate([this](const FCalyxChatMessage& Msg)
				{
					return Msg.Text == ActiveChatMsg;
				});
				if (!bDelivered)
				{
					Finish(&PC, false, FString::Printf(TEXT("submitted chat message '%s' missing from history"), *ActiveChatMsg));
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE chat_ok msg='%s'"), *ActiveChatMsg);
				}
				// Steer toward open WalkSpot for safe sprint focus-loss check.
				ActiveMoveGoal = WalkSpot;
				EnterStage(EStage::FocusLossHoldSprint, Now);
				return;
			}

			// =================================================================
			// Synthetic Focus Loss While Input Held -> Click-to-Resume -> Move
			// =================================================================
			case EStage::FocusLossHoldSprint:
				FacePoint(PC, *Player, ActiveMoveGoal);
				if (!bSentInStage)
				{
					bSentInStage = true;
					SetKeyHeld(PC, EKeys::W, true);
					SetKeyHeld(PC, EKeys::LeftShift, true);
					return;
				}
				if (Player->bSprinting && Player->GetVelocity().Size2D() > 150.0)
				{
					EnterStage(EStage::FocusLossDeactivate, Now);
				}
				return;

			case EStage::FocusLossDeactivate:
				PC.Desktop->ActivationChanged(false);
				if (!PC.Desktop->IsSuspended() || !CalyxPrefs::Suspended(World))
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) did not suspend desktop/audio state"));
					return;
				}
				if (Player->bSprinting || Player->bAiming)
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) did not clear held sprint/aim"));
					return;
				}
				if (!PC.IsCursorFree())
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) did not free cursor"));
					return;
				}
				// Re-press W + LeftShift while inactive to prove zero stuck keys / zero motion while unfocused.
				HeldKeys.Reset();
				ForcePressKey(PC, EKeys::W);
				ForcePressKey(PC, EKeys::LeftShift);
				EnterStage(EStage::FocusLossWaitInactiveStop, Now);
				return;

			case EStage::FocusLossWaitInactiveStop:
				if (Player->bSprinting || Player->bAiming || !Player->GetPendingMovementInputVector().IsNearlyZero())
				{
					Finish(&PC, false, TEXT("held movement/sprint bypassed inactive focus-loss block"));
					return;
				}
				if (Player->GetVelocity().Size2D() >= 10.0)
				{
					return;
				}
				ReleaseAllKeys(PC);
				PC.Desktop->ActivationChanged(true);
				if (!PC.Desktop->IsSuspended() || !CalyxPrefs::Suspended(World) || !PC.IsCursorFree())
				{
					Finish(&PC, false, TEXT("ActivationChanged(true) did not enter Click-to-Resume overlay"));
					return;
				}
				RefLoc = Player->GetActorLocation();
				EnterStage(EStage::FocusLossVerifyBlocked, Now);
				return;

			case EStage::FocusLossVerifyBlocked:
				if (!bSentInStage)
				{
					bSentInStage = true;
					ForcePressKey(PC, EKeys::W);
					ForcePressKey(PC, EKeys::LeftShift);
					ForcePressKey(PC, EKeys::RightMouseButton);
					return;
				}
				if (!PC.Desktop->IsSuspended() || Player->bSprinting || Player->bAiming)
				{
					Finish(&PC, false, TEXT("input bypassed Click-to-Resume before left click"));
					return;
				}
				if (FVector::Dist2D(Player->GetActorLocation(), RefLoc) > 2.0)
				{
					Finish(&PC, false, TEXT("player moved while waiting on Click-to-Resume"));
					return;
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= SuspendedBlockHoldSec)
				{
					ReleaseAllKeys(PC);
					EnterStage(EStage::CaptureClickToResume, Now);
				}
				return;

			case EStage::CaptureClickToResume:
				StepCapture(PC, TEXT("07_click_to_resume.png"), TEXT("click_to_resume_captured"), EStage::FocusLossClickResume, Now);
				return;

			case EStage::FocusLossClickResume:
				if (++QuietFrames < 2)
				{
					return;
				}
				TapKey(PC, EKeys::LeftMouseButton);
				EnterStage(EStage::FocusLossWaitResumed, Now);
				return;

			case EStage::FocusLossWaitResumed:
				if (PC.Desktop->IsSuspended() || CalyxPrefs::Suspended(World) || PC.IsCursorFree())
				{
					return;
				}
				RefLoc = Player->GetActorLocation();
				EnterStage(EStage::FocusLossVerifyPostResumeMove, Now);
				return;

			case EStage::FocusLossVerifyPostResumeMove:
				FacePoint(PC, *Player, WalkSpot);
				if (!bSentInStage)
				{
					bSentInStage = true;
					SetKeyHeld(PC, EKeys::W, true);
					return;
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= PostResumeMoveHoldSec)
				{
					SetKeyHeld(PC, EKeys::W, false);
					const double Moved = FVector::Dist2D(Player->GetActorLocation(), RefLoc);
					if (Moved < 20.0)
					{
						Finish(&PC, false, FString::Printf(TEXT("movement did not resume after Click-to-Resume (moved=%.1fcm)"), Moved));
						return;
					}
					if (LoopIndex == 1)
					{
						UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE focus_loss_resume_ok moved=%.1fcm"), Moved);
					}
					EnterStage(EStage::FocusLossWaitPostResumeStop, Now);
				}
				return;

			case EStage::FocusLossWaitPostResumeStop:
				if (Player->GetVelocity().Size2D() >= 15.0)
				{
					return;
				}
				EnterStage(EStage::WaitReadyForSignOut, Now);
				return;

			// =================================================================
			// Sign Out -> Choose -> Rejoin (Choose -> Ready -> Playing)
			// =================================================================
			case EStage::WaitReadyForSignOut:
			{
				if (Profile->Busy()
					|| Player->bAiming
					|| Player->IsDodging()
					|| Player->Combat->Action() != ECalAction::None
					|| Player->Combat->IsSwapping()
					|| Player->Combat->IsDrawing()
					|| Player->Combat->IsGuarding()
					|| Player->Combat->IsAiming())
				{
					return;
				}
				if (Player->Hunt->LastHitTime > -50.0f && (World->GetTimeSeconds() - Player->Hunt->LastHitTime) < 3.2f)
				{
					return;
				}
				TapKey(PC, EKeys::C);
				EnterStage(EStage::OpenSignOutPrompt, Now);
				return;
			}

			case EStage::OpenSignOutPrompt:
				if (!PC.IsProfileOpen() || !PC.IsCursorFree() || Now - StageEnteredAt < 0.20) return;
				TapKey(PC, EKeys::F8);
				EnterStage(EStage::ConfirmSignOut, Now);
				return;

			case EStage::ConfirmSignOut:
				if (Now - StageEnteredAt < 0.25) return;
				if (!Profile->Playing() || !PC.IsProfileOpen() || Profile->Busy())
				{
					Finish(&PC, false, TEXT("Single F8 must keep the active slot open for confirmation"));
					return;
				}
				TapKey(PC, EKeys::F8);
				EnterStage(EStage::WaitSignedOutToChoose, Now);
				return;

			case EStage::WaitSignedOutToChoose:
				if (Profile->Busy())
				{
					return;
				}
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("SignOut failed: %s"), *Profile->Notice()));
					return;
				}
				if (Profile->Step() != ECalProfileStep::Choose || !PC.IsProfileOpen() || !PC.IsCursorFree())
				{
					return;
				}
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE signout_ok"));
				}
				EnterStage(EStage::RejoinOpenSlot, Now);
				return;

			case EStage::RejoinOpenSlot:
				if (++QuietFrames < 2)
				{
					return;
				}
				// Slot 2 remains selected in Choose after sign-out; Enter opens it into Ready.
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::RejoinWaitReady, Now);
				return;

			case EStage::RejoinWaitReady:
				if (Profile->Busy())
				{
					return;
				}
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("Rejoin open failed: %s"), *Profile->Notice()));
					return;
				}
				if (Profile->Step() == ECalProfileStep::Create)
				{
					Finish(&PC, false, TEXT("Rejoin entered Create instead of Ready (saved Slot 2 missing)"));
					return;
				}
				if (Profile->Step() != ECalProfileStep::Ready)
				{
					return;
				}
				if (Profile->LocalSlot() != TargetSlot || Profile->Progress().Name != TargetSeekerName)
				{
					Finish(&PC, false, FString::Printf(TEXT("Rejoin Ready mismatch slot=%d name='%s'"),
						Profile->LocalSlot(), *Profile->Progress().Name));
					return;
				}
				EnterStage(EStage::RejoinTapEnterPlay, Now);
				return;

			case EStage::RejoinTapEnterPlay:
				if (++QuietFrames < 2)
				{
					return;
				}
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::RejoinWaitPlaying, Now);
				return;

			case EStage::RejoinWaitPlaying:
			{
				if (Profile->Busy())
				{
					return;
				}
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("Rejoin enter failed: %s"), *Profile->Notice()));
					return;
				}
				if (Profile->Step() != ECalProfileStep::Playing || PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				if (Profile->Progress().Name != TargetSeekerName || !Profile->Worn().bActive)
				{
					Finish(&PC, false, FString::Printf(TEXT("Rejoin Playing mismatch name='%s' active=%d"),
						*Profile->Progress().Name, Profile->Worn().bActive ? 1 : 0));
					return;
				}

				++LoopsCompleted;
				const double Elapsed = Now - LoopStartedAt;
				if (LoopIndex == 1)
				{
					UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY MILESTONE rejoin_ok slot=%d name='%s'"),
						Profile->LocalSlot(), *Profile->Progress().Name);
				}
				UE_LOG(LogCalyx, Display, TEXT("LOOPPLAY LOOP_DONE loop=%d elapsed=%.1f %s | %s"),
					LoopIndex, Elapsed,
					*HudOpenLoop.FormatSummary(TEXT("hud_open")),
					*HudHiddenLoop.FormatSummary(TEXT("hud_hidden")));

				if (Cfg.TargetSeconds > 0.0 && Elapsed < Cfg.TargetSeconds)
				{
					++LoopIndex;
					EnterStage(EStage::LoopBegin, Now);
				}
				else
				{
					EnterStage(EStage::FinalWaitReadyForSignOut, Now);
				}
				return;
			}

			// =================================================================
			// Clean Final Sign-Out Before Exit
			// =================================================================
			case EStage::FinalWaitReadyForSignOut:
				if (Profile->Busy() || Player->Combat->IsSwapping() || Player->Combat->Action() != ECalAction::None)
				{
					return;
				}
				Profile->ServerSignOut();
				EnterStage(EStage::FinalWaitSignedOut, Now);
				return;

			case EStage::FinalWaitSignedOut:
				if (Profile->Busy())
				{
					return;
				}
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("Final SignOut failed: %s"), *Profile->Notice()));
					return;
				}
				if (Profile->Step() != ECalProfileStep::Choose)
				{
					return;
				}
				Finish(&PC, true, FString::Printf(
					TEXT("synthetic_offscreen=1 loops=%d elapsedSec=%.1f targetSec=%.1f dummyHits=%d qualityChanges=%d shots=%d profileId=%s desktopId=%s"),
					LoopsCompleted,
					Now - LoopStartedAt,
					Cfg.TargetSeconds,
					TotalDummyHits,
					TotalQualityApplied,
					ShotsCaptured,
					*Cfg.ProfileTestId,
					*Cfg.DesktopTestId));
				return;

			case EStage::Done:
			default:
				return;
			}
		}
	};

	FRunner& Runner()
	{
		static FRunner Instance;
		return Instance;
	}
} // namespace

bool IsEnabled()
{
	FConfig Cfg;
	return ParseConfig(Cfg);
}

void Tick(ACalyxController& PC, float Dt)
{
	if (!IsEnabled())
	{
		return;
	}
	Runner().Tick(PC, Dt);
}

} // namespace CalyxLoopPlayCheck

#endif // WITH_EDITOR
