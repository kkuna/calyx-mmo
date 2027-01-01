#include "CalyxDesktopCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxDesktop.h"
#include "CalyxPreferences.h"
#include "CalyxProfileComponent.h"
#include "CalyxScreen.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"

#include "AssetCompilingManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "CoreGlobals.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "Widgets/SWidget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace CalyxScreenInternal
{
	void SimulateVSyncForTest(bool bOn);
}
#endif

namespace CalyxDesktopCheck
{
namespace
{
	constexpr double GlobalTimeoutSec = 130.0;
	constexpr double StageTimeoutSec = 15.0;
	constexpr double DisplayExpiryStageTimeoutSec = 22.0;
	constexpr double DisplayExpiryMinElapsedSec = 13.5;
	constexpr float InitialLitSettleSec = 1.25f;
	constexpr float SuspendedBlockHoldSec = 0.25f;
	constexpr float PostResumeMoveHoldSec = 0.22f;
	constexpr const TCHAR* ChatProbeMessage = TEXT("wasd eq desktop check");

	bool IsValidAlnumTestId(const FString& Id)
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

	bool ParseConfig(FString& OutTestId, FString& OutShotsDir)
	{
		OutTestId.Reset();
		OutShotsDir.Reset();
		const TCHAR* CmdLine = FCommandLine::Get();
		if (!FParse::Param(CmdLine, TEXT("RenderOffscreen"))
			|| FParse::Param(CmdLine, TEXT("nullrhi"))
			|| FParse::Param(CmdLine, TEXT("CalyxProfiles"))
			|| FParse::Param(CmdLine, TEXT("CalyxLocalGuests"))
			|| FParse::Param(CmdLine, TEXT("HuntTest"))
			|| FParse::Param(CmdLine, TEXT("CalyxPilot")))
		{
			return false;
		}
		if (!FParse::Value(CmdLine, TEXT("CalyxDesktopTest="), OutTestId)
			|| !FParse::Value(CmdLine, TEXT("CalyxDesktopShots="), OutShotsDir))
		{
			return false;
		}
		OutTestId.TrimStartAndEndInline();
		OutShotsDir.TrimStartAndEndInline();
		return IsValidAlnumTestId(OutTestId) && !OutShotsDir.IsEmpty();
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

	enum class EStage : uint8
	{
		WaitReady = 0,
		HoldSprintMove,
		DeactivateWhileSprinting,
		WaitInactiveStop,
		ReactivateAndBlockMotion,
		CaptureClickToResume,
		ClickToResume,
		WaitResumedAfterSprint,
		HoldAimForFocusLoss,
		DeactivateWhileAiming,
		ReactivateAfterAim,
		ClickResumeAfterAim,
		WaitResumedAfterAim,
		VerifyPostResumeMove,
		WaitPostResumeQuiet,
		// Combined focus regression: simulated Alt+Enter pending display change expires while unfocused.
		DisplayExpiryHoldAlt,
		DisplayExpiryTapEnter,
		DisplayExpiryReleaseAlt,
		DisplayExpiryWaitPending,
		DisplayExpiryDeactivate,
		DisplayExpiryWaitDeadlineWhileInactive,
		DisplayExpiryPostRevertBlockInactive,
		DisplayExpiryReactivatedBlock,
		DisplayExpiryClickToResume,
		DisplayExpiryWaitResumed,
		DisplayExpiryVerifyPostResumeMove,
		DisplayExpiryVerifyPostResumeSwap,
		DisplayExpiryWaitPostResumeSwap,
		DisplayExpiryWaitQuiet,
		OpenEscapeMenu,
		WaitEscapeMenuOpen,
		CaptureEscapeMenu,
		CloseEscapeMenu,
		WaitEscapeMenuClosed,
		OpenChat,
		WaitChatFocused,
		TypeChatAndProbeKeys,
		VerifyChatBlockedAndSubmit,
		WaitChatClosed,
		VerifyPrefsAndSimulatedScreen,
		VerifyOldSwapKeyIgnored,
		WaitOldSwapKeyCheck,
		TriggerNewSwapKey,
		WaitNewSwapCommitted,
		WaitGameplayQuietForShot,
		CaptureGameplayMinimap,
		FrameLimit,
		Done,
	};

	struct FRunner
	{
		bool bInitialized = false;
		bool bEnded = false;
		FString TestId;
		FString ShotsDir;
		EStage Stage = EStage::WaitReady;

		double RunStartedAt = 0.0;
		double StageEnteredAt = 0.0;
		float InitialLitSettled = 0.0f;
		float HoldElapsed = 0.0f;
		int32 QuietFrames = 0;

		// Key tracking
		TArray<FKey> PendingRelease;
		TSet<FKey> HeldKeys;

		// Captured reference positions / states
		FVector RefLoc = FVector::ZeroVector;
		ECalyxWeapon RefWeapon = ECalyxWeapon::Spear;
		bool bSentKeysInStage = false;

		// Combined display-expiry + focus-loss regression state
		int32 PendingDisplayMode = 0;
		double PendingDisplayStartedAt = 0.0;
		int32 InactiveProbeCount = 0;

		// The frame limit row, one move at a time.
		int32 CapStep = 0;
		int32 ModeBeforeF11 = 0;

		// Screenshot sub-state
		bool bShotRequested = false;
		FString ActiveShotPath;
		int32 ShotsCaptured = 0;

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StageEnteredAt = Now;
			QuietFrames = 0;
			HoldElapsed = 0.0f;
			bSentKeysInStage = false;
			bShotRequested = false;
			ActiveShotPath.Reset();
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

		void Finish(ACalyxController* PC, bool bPassed, const FString& Detail)
		{
			if (bEnded)
			{
				return;
			}
			const EStage FailedStage = Stage;
			bEnded = true;
			Stage = EStage::Done;
			if (PC)
			{
				ReleaseAllKeys(*PC);
			}
			if (bPassed)
			{
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK PASS %s"), *Detail);
			}
			else
			{
				UE_LOG(LogCalyx, Error, TEXT("DESKTOPCHECK FAIL stage=%d %s"), static_cast<int32>(FailedStage), *Detail);
			}
			FPlatformMisc::RequestExit(false);
		}

		bool StepCapture(ACalyxController& PC, const TCHAR* FileName, const TCHAR* MilestoneTag, EStage NextStage, double Now)
		{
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
				ActiveShotPath = ShotsDir / FileName;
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
			UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE %s file=%s bytes=%lld"), MilestoneTag, FileName, Bytes);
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
			if (!OutPath.Contains(TEXT("DesktopTests")) || !OutPath.Contains(TestId) || !OutPath.EndsWith(TEXT("Preferences.ini")))
			{
				OutError = FString::Printf(TEXT("preferences path not isolated to Saved/DesktopTests/%s: %s"), *TestId, *OutPath);
				return false;
			}
			return true;
		}

		bool AssertSuspendedAndBlocked(ACalyxController& PC, const UWorld* World, const ACalyxCharacter& Player, const TCHAR* Context)
		{
			if (!PC.Desktop->IsSuspended() || !CalyxPrefs::Suspended(World))
			{
				Finish(&PC, false, FString::Printf(TEXT("%s: audio/focus suspension dropped unexpectedly"), Context));
				return false;
			}
			if (!PC.IsCursorFree())
			{
				Finish(&PC, false, FString::Printf(TEXT("%s: cursor was recaptured while suspended"), Context));
				return false;
			}
			if (Player.bSprinting || Player.bAiming || !Player.GetPendingMovementInputVector().IsNearlyZero())
			{
				Finish(&PC, false, FString::Printf(TEXT("%s: held gameplay input bypassed suspension (sprint=%d aim=%d)"),
					Context, Player.bSprinting ? 1 : 0, Player.bAiming ? 1 : 0));
				return false;
			}
			const double Moved = FVector::Dist2D(Player.GetActorLocation(), RefLoc);
			if (Moved > 2.0)
			{
				Finish(&PC, false, FString::Printf(TEXT("%s: player moved %.1f cm while suspended"), Context, Moved));
				return false;
			}
			if (Player.Weapon != RefWeapon || Player.Combat->IsSwapping())
			{
				Finish(&PC, false, FString::Printf(TEXT("%s: weapon swap bypassed suspension"), Context));
				return false;
			}
			return true;
		}

		static TSharedPtr<SWidget> FindTagged(const TSharedRef<SWidget>& From, FName Tag)
		{
			if (From->GetTag() == Tag) return From;
			FChildren* Children = From->GetChildren();
			for (int32 i = 0; Children && i < Children->Num(); ++i)
			{
				if (TSharedPtr<SWidget> Found = FindTagged(Children->GetChildAt(i), Tag)) return Found;
			}
			return nullptr;
		}

		// A real left click in the middle of one of the row's choices.
		bool ClickFrameCap(const ACalyxController& PC, int32 Index)
		{
			const UGameViewportClient* Client = PC.GetWorld()->GetGameViewport();
			const TSharedPtr<SWindow> Window = Client ? Client->GetWindow() : nullptr;
			const TSharedPtr<SWidget> Button = Window ? FindTagged(Window.ToSharedRef(), FName(TEXT("FrameCap"), Index + 1)) : nullptr;
			if (!Button) return false;
			FSlateApplication& App = FSlateApplication::Get();
			const FGeometry& Where = Button->GetCachedGeometry();
			const FVector2D At = Where.LocalToAbsolute(Where.GetLocalSize() * 0.5);
			const FVector2D From = App.GetCursorPos();
			App.SetCursorPos(At);
			const TSet<FKey> Held{ EKeys::LeftMouseButton };
			App.ProcessMouseMoveEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, From, TSet<FKey>(), EKeys::Invalid, 0.f, FModifierKeysState()));
			App.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, Held, EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
			App.ProcessMouseButtonUpEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
			return true;
		}

		// Reach the row by keys, change it by key and by mouse, keep it, and see that F11 and VSync leave it alone.
		void TickFrameLimit(ACalyxController& PC, double Now)
		{
			if (Now - StageEnteredAt < 0.4) return;
			const auto Next = [this, Now] { ++CapStep; StageEnteredAt = Now; };
			const auto Tap = [this, &PC, &Next](const FKey& Key) { TapKey(PC, Key); Next(); };
			const auto Want = [this, &PC, &Next](bool bTrue, const TCHAR* What)
			{
				if (!bTrue)
				{
					Finish(&PC, false, FString::Printf(TEXT("frame limit: %s (cap=%d mode=%d)"), What, FCalScreen::Current().FrameCap, FCalScreen::Current().Mode));
					return;
				}
				Next();
			};
			switch (CapStep)
			{
			case 0: Tap(EKeys::Escape); return;
			case 1: case 2: case 3: Tap(EKeys::Down); return;
			case 4: Tap(EKeys::Enter); return;              // Display
			case 5: case 6: case 7: Tap(EKeys::Down); return;
			case 8: Tap(EKeys::Right); return;              // Off to 30
			case 9: Tap(EKeys::Right); return;              // 30 to 60
			case 10: Tap(EKeys::Down); return;
			case 11: Tap(EKeys::Enter); return;             // Apply
			case 12: Want(FCalScreen::Current().FrameCap == 60, TEXT("keys did not choose 60")); return;
			case 13: Tap(EKeys::Enter); return;             // keep
			case 14: Want(ClickFrameCap(PC, 3), TEXT("no 120 button")); return;
			case 15: Tap(EKeys::Enter); return;             // Apply, still the focused row
			case 16: Want(FCalScreen::Current().FrameCap == 120, TEXT("the mouse did not choose 120")); return;
			case 17: Tap(EKeys::Enter); return;
			case 18: ModeBeforeF11 = FCalScreen::Current().Mode; Tap(EKeys::F11); return;
			case 19: Tap(EKeys::Enter); return;
			case 20: Want(FCalScreen::Current().Mode != ModeBeforeF11 && FCalScreen::Current().FrameCap == 120, TEXT("F11 did not keep the limit")); return;
			case 21: Tap(EKeys::Up); return;                // back on the row
			case 22:
				if (StepCapture(PC, TEXT("04_frame_limit.png"), TEXT("frame_limit_captured"), EStage::FrameLimit, Now)) ++CapStep;
				return;
#if WITH_DEV_AUTOMATION_TESTS
			case 23: CalyxScreenInternal::SimulateVSyncForTest(true); Tap(EKeys::Up); return;
			case 24: Tap(EKeys::Down); return;              // the row redraws
			case 25: Tap(EKeys::Right); return;             // must do nothing
			case 26:
				if (StepCapture(PC, TEXT("05_frame_limit_vsync.png"), TEXT("frame_limit_vsync_captured"), EStage::FrameLimit, Now)) ++CapStep;
				return;
			case 27: Tap(EKeys::Down); return;
			case 28: Tap(EKeys::Enter); return;             // Apply has nothing to apply
			case 29: Want(FCalScreen::Current().FrameCap == 120, TEXT("VSync let the row change")); CalyxScreenInternal::SimulateVSyncForTest(false); return;
#else
			case 23: case 24: case 25: case 26: case 27: case 28: case 29: Next(); return;
#endif
			case 30: Tap(EKeys::Escape); return;
			default:
				if (PC.IsDesktopOpen()) return;
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE frame_limit_ok"));
				Finish(&PC, true, FString::Printf(TEXT("testId=%s shots=%d"), *TestId, ShotsCaptured));
				return;
			}
		}

		bool RunPrefsAndSimulatedScreenChecks(ACalyxController& PC, const UWorld* World)
		{
			FString PrefsPath, PathErr;
			if (!VerifyIsolatedPrefsPath(PrefsPath, PathErr))
			{
				Finish(&PC, false, PathErr);
				return false;
			}

			// 1. Save/load round-trip of all scalar/bool settings in isolated Saved/DesktopTests/<id>/Preferences.ini.
			FCalPreferences& Live = PC.Desktop->Prefs;
			Live.Sensitivity = 1.35f;
			Live.bInvertY = true;
			Live.bReduceShake = true;
			Live.bNumbers = false;
			Live.bNameplates = false;
			Live.bCompass = false;
			Live.bLog = true;
			Live.Scale = 1.15f;
			Live.Master = 0.65f;
			Live.Effects = 0.50f;
			Live.Ambience = 0.35f;

			// Verify reserved key rejection leaves bindings intact.
			FString BindFeedback;
			const FKey OrigSwap = Live.Key(ECalBind::Swap);
			if (Live.Rebind(ECalBind::Swap, EKeys::Escape, BindFeedback) || Live.Key(ECalBind::Swap) != OrigSwap)
			{
				Finish(&PC, false, TEXT("Rebind accepted reserved Escape key"));
				return false;
			}

			// Rebind Swap: Q -> G and verify conflict swap with Names (H <-> G), then restore Names -> H, Swap -> G.
			if (!Live.Rebind(ECalBind::Swap, EKeys::G, BindFeedback) || Live.Key(ECalBind::Swap) != EKeys::G)
			{
				Finish(&PC, false, FString::Printf(TEXT("Rebind Swap->G failed: %s"), *BindFeedback));
				return false;
			}
			if (!Live.Rebind(ECalBind::Names, EKeys::G, BindFeedback)
				|| Live.Key(ECalBind::Names) != EKeys::G
				|| Live.Key(ECalBind::Swap) != EKeys::H)
			{
				Finish(&PC, false, FString::Printf(TEXT("Conflict swap Names->G did not exchange with Swap: %s"), *BindFeedback));
				return false;
			}
			if (!Live.Rebind(ECalBind::Swap, EKeys::G, BindFeedback)
				|| Live.Key(ECalBind::Swap) != EKeys::G
				|| Live.Key(ECalBind::Names) != EKeys::H)
			{
				Finish(&PC, false, FString::Printf(TEXT("Restore Swap->G / Names->H failed: %s"), *BindFeedback));
				return false;
			}

			if (!Live.Save())
			{
				Finish(&PC, false, FString::Printf(TEXT("FCalPreferences::Save() failed for %s"), *PrefsPath));
				return false;
			}
			if (IFileManager::Get().FileSize(*PrefsPath) <= 0)
			{
				Finish(&PC, false, FString::Printf(TEXT("isolated preferences file missing/empty after Save: %s"), *PrefsPath));
				return false;
			}

			FCalPreferences Reloaded;
			Reloaded.Load();
			const bool bScalarsMatch =
				FMath::IsNearlyEqual(Reloaded.Sensitivity, 1.35f, 1e-3f)
				&& Reloaded.bInvertY == true
				&& Reloaded.bReduceShake == true
				&& Reloaded.bNumbers == false
				&& Reloaded.bNameplates == false
				&& Reloaded.bCompass == false
				&& Reloaded.bLog == true
				&& FMath::IsNearlyEqual(Reloaded.Scale, 1.15f, 1e-3f)
				&& FMath::IsNearlyEqual(Reloaded.Master, 0.65f, 1e-3f)
				&& FMath::IsNearlyEqual(Reloaded.Effects, 0.50f, 1e-3f)
				&& FMath::IsNearlyEqual(Reloaded.Ambience, 0.35f, 1e-3f)
				&& Reloaded.Key(ECalBind::Swap) == EKeys::G
				&& Reloaded.Key(ECalBind::Names) == EKeys::H;
			if (!bScalarsMatch)
			{
				Finish(&PC, false, TEXT("FCalPreferences::Load() did not restore saved settings and bindings"));
				return false;
			}

			// Restore clean HUD visibility (with Compass/minimap + Log enabled) while keeping Swap=G and Sensitivity=1.35 saved.
			Live.bInvertY = false;
			Live.bNumbers = true;
			Live.bNameplates = true;
			Live.bCompass = true;
			Live.bLog = true;
			Live.Scale = 1.0f;
			if (!Live.Save())
			{
				Finish(&PC, false, TEXT("second FCalPreferences::Save() failed"));
				return false;
			}

			const FCalPreferences& LiveViaGetter = CalyxPrefs::Get(World);
			if (LiveViaGetter.Key(ECalBind::Swap) != EKeys::G
				|| !FMath::IsNearlyEqual(LiveViaGetter.Sensitivity, 1.35f, 1e-3f)
				|| !LiveViaGetter.bCompass)
			{
				Finish(&PC, false, TEXT("CalyxPrefs::Get(World) did not reflect live controller preferences"));
				return false;
			}
			UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE prefs_save_load_ok file=%s swap=%s"), *PrefsPath, *Live.KeyLabel(ECalBind::Swap));

			// 2. Simulated display/quality checks (never switches any real display or OS settings).
			if (!FCalScreen::Simulated())
			{
				Finish(&PC, false, TEXT("FCalScreen::Simulated() was false during offscreen test"));
				return false;
			}
			const TArray<FIntPoint> Choices = FCalScreen::Choices();
			if (Choices.Num() == 0)
			{
				Finish(&PC, false, TEXT("FCalScreen::Choices() returned empty"));
				return false;
			}

			FString ScreenErr;
			FCalScreen Base;
			Base.Mode = 0; // Windowed
			Base.Quality = 2; // High
			Base.Resolution = FIntPoint(1600, 900);
			if (!Base.TryApply(ScreenErr))
			{
				Finish(&PC, false, FString::Printf(TEXT("simulated baseline Windowed apply failed: %s"), *ScreenErr));
				return false;
			}
			Base.Confirm();

			// Exercise all 4 quality tiers (0=Low, 1=Medium, 2=High, 3=Epic) + rollback.
			for (int32 Quality = 0; Quality <= 3; ++Quality)
			{
				FCalScreen QScreen = Base;
				QScreen.Quality = Quality;
				if (!QScreen.TryApply(ScreenErr) || FCalScreen::Current().Quality != Quality)
				{
					Finish(&PC, false, FString::Printf(TEXT("simulated quality=%d TryApply failed: %s"), Quality, *ScreenErr));
					return false;
				}
				QScreen.Confirm();
				if (FCalScreen::Current().Quality != Quality)
				{
					Finish(&PC, false, FString::Printf(TEXT("simulated quality=%d Confirm mismatch"), Quality));
					return false;
				}
			}
			// Quality rollback: Epic (3) -> Low (0) -> Revert -> Epic (3).
			{
				FCalScreen LowCand = Base;
				LowCand.Quality = 0;
				if (!LowCand.TryApply(ScreenErr) || FCalScreen::Current().Quality != 0)
				{
					Finish(&PC, false, TEXT("simulated quality rollback TryApply failed"));
					return false;
				}
				LowCand.Revert();
				if (FCalScreen::Current().Quality != 3)
				{
					Finish(&PC, false, FString::Printf(TEXT("simulated quality Revert expected 3, got %d"), FCalScreen::Current().Quality));
					return false;
				}
			}

			// Re-confirm Windowed 1600x900 High as baseline for mode transition + rollback matrix.
			if (!Base.TryApply(ScreenErr))
			{
				Finish(&PC, false, TEXT("simulated re-confirm Windowed baseline failed"));
				return false;
			}
			Base.Confirm();

			// Windowed (0) -> Borderless (1) -> Rollback -> Windowed (0) -> Borderless (1) -> Confirm.
			FCalScreen Borderless = Base;
			Borderless.Mode = 1;
			if (!Borderless.TryApply(ScreenErr) || FCalScreen::Current().Mode != 1)
			{
				Finish(&PC, false, FString::Printf(TEXT("simulated Borderless TryApply failed: %s"), *ScreenErr));
				return false;
			}
			Borderless.Revert();
			if (FCalScreen::Current().Mode != 0)
			{
				Finish(&PC, false, FString::Printf(TEXT("Borderless Revert expected Mode=0, got %d"), FCalScreen::Current().Mode));
				return false;
			}
			if (!Borderless.TryApply(ScreenErr))
			{
				Finish(&PC, false, TEXT("simulated Borderless second TryApply failed"));
				return false;
			}
			Borderless.Confirm();
			if (FCalScreen::Current().Mode != 1)
			{
				Finish(&PC, false, TEXT("Borderless Confirm did not hold Mode=1"));
				return false;
			}

			// Borderless (1) -> Exclusive (2, 1920x1080) -> Rollback -> Borderless (1, 1600x900) -> Exclusive (2) -> Confirm -> Windowed (0) -> Confirm.
			FCalScreen Exclusive = Borderless;
			Exclusive.Mode = 2;
			Exclusive.Resolution = FIntPoint(1920, 1080);
			if (!Exclusive.TryApply(ScreenErr)
				|| FCalScreen::Current().Mode != 2
				|| FCalScreen::Current().Resolution != FIntPoint(1920, 1080))
			{
				Finish(&PC, false, FString::Printf(TEXT("simulated Exclusive TryApply failed: %s"), *ScreenErr));
				return false;
			}
			Exclusive.Revert();
			if (FCalScreen::Current().Mode != 1 || FCalScreen::Current().Resolution != FIntPoint(1600, 900))
			{
				Finish(&PC, false, FString::Printf(
					TEXT("Exclusive Revert expected Mode=1 1600x900, got Mode=%d %dx%d"),
					FCalScreen::Current().Mode, FCalScreen::Current().Resolution.X, FCalScreen::Current().Resolution.Y));
				return false;
			}
			if (!Exclusive.TryApply(ScreenErr))
			{
				Finish(&PC, false, TEXT("simulated Exclusive second TryApply failed"));
				return false;
			}
			Exclusive.Confirm();
			if (FCalScreen::Current().Mode != 2)
			{
				Finish(&PC, false, TEXT("Exclusive Confirm did not hold Mode=2"));
				return false;
			}

			// Return to Windowed (0) and verify invalid mode rejection leaves state intact.
			if (!Base.TryApply(ScreenErr))
			{
				Finish(&PC, false, TEXT("simulated return to Windowed failed"));
				return false;
			}
			Base.Confirm();
			FCalScreen InvalidMode = Base;
			InvalidMode.Mode = 99;
			if (InvalidMode.TryApply(ScreenErr) || ScreenErr.IsEmpty() || FCalScreen::Current().Mode != 0)
			{
				Finish(&PC, false, TEXT("simulated invalid display mode was not rejected cleanly"));
				return false;
			}

			UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE simulated_screen_ok quality=0..3 modes=0/1/2+rollback"));
			return true;
		}

		void Tick(ACalyxController& PC, float Dt)
		{
			if (bEnded)
			{
				return;
			}

			const double Now = FPlatformTime::Seconds();
			if (!bInitialized)
			{
				if (!ParseConfig(TestId, ShotsDir))
				{
					return;
				}
				bInitialized = true;
				RunStartedAt = Now;
				StageEnteredAt = Now;
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK START testId=%s shots=%s"), *TestId, *ShotsDir);
			}

			const UWorld* World = PC.GetWorld();
			if (!World || World->GetNetMode() != NM_Standalone)
			{
				Finish(&PC, false, FString::Printf(TEXT("requires NM_Standalone, got NetMode=%d"), World ? int32(World->GetNetMode()) : -1));
				return;
			}

			if (Now - RunStartedAt > GlobalTimeoutSec)
			{
				Finish(&PC, false, FString::Printf(TEXT("global timeout (%.1fs) at stage=%d"), GlobalTimeoutSec, static_cast<int32>(Stage)));
				return;
			}
			const double ActiveStageTimeout = (Stage == EStage::DisplayExpiryWaitDeadlineWhileInactive)
				? DisplayExpiryStageTimeoutSec
				: StageTimeoutSec;
			if (Now - StageEnteredAt > ActiveStageTimeout)
			{
				Finish(&PC, false, FString::Printf(TEXT("stage timeout (%.1fs) at stage=%d"), ActiveStageTimeout, static_cast<int32>(Stage)));
				return;
			}

			if (FlushPendingReleases(PC))
			{
				return;
			}

			ACalyxCharacter* Player = Cast<ACalyxCharacter>(PC.GetPawn());
			if (!Player || !Player->Combat || !PC.Desktop.IsValid())
			{
				return;
			}

			switch (Stage)
			{
			case EStage::WaitReady:
			{
				if (Player->Profile && Player->Profile->Enabled())
				{
					Finish(&PC, false, TEXT("expected standard guest session without -CalyxProfiles"));
					return;
				}
				if (PC.IsDesktopOpen() || PC.Desktop->IsSuspended() || PC.IsCursorFree() || CalyxPrefs::Suspended(World))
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
					Finish(&PC, false, TEXT("FCalScreen::Simulated() must be true in offscreen desktop test"));
					return;
				}
				FString PrefsPath, PathErr;
				if (!VerifyIsolatedPrefsPath(PrefsPath, PathErr))
				{
					Finish(&PC, false, PathErr);
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE startup_ready viewport=%.0fx%.0f prefs=%s"), ViewSize.X, ViewSize.Y, *PrefsPath);
				EnterStage(EStage::HoldSprintMove, Now);
				return;
			}

			case EStage::HoldSprintMove:
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
					SetKeyHeld(PC, EKeys::W, true);
					SetKeyHeld(PC, EKeys::LeftShift, true);
					return;
				}
				if (Player->bSprinting && Player->GetVelocity().Size2D() > 150.0)
				{
					UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE sprint_active speed=%.1f"), Player->GetVelocity().Size2D());
					EnterStage(EStage::DeactivateWhileSprinting, Now);
				}
				return;

			case EStage::DeactivateWhileSprinting:
				// Focus loss while W + LeftShift are actively held must clear sprint/movement/cursor cleanly.
				PC.Desktop->ActivationChanged(false);
				if (!PC.Desktop->IsSuspended() || !CalyxPrefs::Suspended(World))
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) did not suspend desktop/prefs"));
					return;
				}
				if (Player->bSprinting || Player->bAiming)
				{
					Finish(&PC, false, FString::Printf(TEXT("ActivationChanged(false) did not clear sprint=%d aim=%d"),
						Player->bSprinting ? 1 : 0, Player->bAiming ? 1 : 0));
					return;
				}
				if (!PC.IsCursorFree())
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) did not free cursor"));
					return;
				}
				// Re-press W + LeftShift while inactive so we prove braking stops completely even with keys down.
				HeldKeys.Reset();
				ForcePressKey(PC, EKeys::W);
				ForcePressKey(PC, EKeys::LeftShift);
				EnterStage(EStage::WaitInactiveStop, Now);
				return;

			case EStage::WaitInactiveStop:
				if (Player->bSprinting || Player->bAiming)
				{
					Finish(&PC, false, TEXT("sprint or aim became active while window was inactive"));
					return;
				}
				if (!Player->GetPendingMovementInputVector().IsNearlyZero())
				{
					Finish(&PC, false, TEXT("movement input queued while window was inactive"));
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
					Finish(&PC, false, TEXT("ActivationChanged(true) did not enter Click-to-Resume state"));
					return;
				}
				RefLoc = Player->GetActorLocation();
				EnterStage(EStage::ReactivateAndBlockMotion, Now);
				return;

			case EStage::ReactivateAndBlockMotion:
				// Hold move + sprint + aim while waiting for click-to-resume; verify zero motion and zero stance changes.
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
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
					Finish(&PC, false, FString::Printf(TEXT("player moved %.1f cm while waiting for Click-to-Resume"),
						FVector::Dist2D(Player->GetActorLocation(), RefLoc)));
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
				StepCapture(PC, TEXT("01_click_to_resume.png"), TEXT("click_to_resume_captured"), EStage::ClickToResume, Now);
				return;

			case EStage::ClickToResume:
				TapKey(PC, EKeys::LeftMouseButton);
				EnterStage(EStage::WaitResumedAfterSprint, Now);
				return;

			case EStage::WaitResumedAfterSprint:
				if (PC.Desktop->IsSuspended() || CalyxPrefs::Suspended(World) || PC.IsCursorFree())
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE focus_loss_resume_ok"));
				EnterStage(EStage::HoldAimForFocusLoss, Now);
				return;

			case EStage::HoldAimForFocusLoss:
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
					SetKeyHeld(PC, EKeys::RightMouseButton, true);
					return;
				}
				if (Player->bAiming)
				{
					EnterStage(EStage::DeactivateWhileAiming, Now);
				}
				return;

			case EStage::DeactivateWhileAiming:
				PC.Desktop->ActivationChanged(false);
				HeldKeys.Reset();
				if (!PC.Desktop->IsSuspended() || Player->bAiming)
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) did not clear held Aim/Guard"));
					return;
				}
				EnterStage(EStage::ReactivateAfterAim, Now);
				return;

			case EStage::ReactivateAfterAim:
				PC.Desktop->ActivationChanged(true);
				EnterStage(EStage::ClickResumeAfterAim, Now);
				return;

			case EStage::ClickResumeAfterAim:
				// Wait 1 frame so GFrameCounter > ReactivatedFrame before clicking to resume.
				if (++QuietFrames < 2)
				{
					return;
				}
				TapKey(PC, EKeys::LeftMouseButton);
				EnterStage(EStage::WaitResumedAfterAim, Now);
				return;

			case EStage::WaitResumedAfterAim:
				if (PC.Desktop->IsSuspended() || PC.IsCursorFree())
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE aim_focus_loss_cleared_ok"));
				RefLoc = Player->GetActorLocation();
				EnterStage(EStage::VerifyPostResumeMove, Now);
				return;

			case EStage::VerifyPostResumeMove:
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
					SetKeyHeld(PC, EKeys::A, true);
					return;
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= PostResumeMoveHoldSec)
				{
					SetKeyHeld(PC, EKeys::A, false);
					const double Moved = FVector::Dist2D(Player->GetActorLocation(), RefLoc);
					if (Moved < 25.0)
					{
						Finish(&PC, false, FString::Printf(TEXT("movement did not resume after Click-to-Resume (moved=%.1f cm)"), Moved));
						return;
					}
					UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE post_resume_move_ok moved=%.1fcm"), Moved);
					EnterStage(EStage::WaitPostResumeQuiet, Now);
				}
				return;

			case EStage::WaitPostResumeQuiet:
				if (Player->GetVelocity().Size2D() >= 10.0)
				{
					return;
				}
				EnterStage(EStage::DisplayExpiryHoldAlt, Now);
				return;

			// =================================================================
			// Combined Focus Regression: Simulated Alt+Enter pending display
			// change expires (real 15s deadline) while game is unfocused.
			// Exercises CalyxDesktop.cpp ReleaseCursor guard (lines 2715-2718).
			// =================================================================
			case EStage::DisplayExpiryHoldAlt:
				if (!FCalScreen::Simulated())
				{
					Finish(&PC, false, TEXT("FCalScreen::Simulated() must be true before Alt+Enter focus-loss regression"));
					return;
				}
				if (FCalScreen::Current().Mode != 0 || PC.Desktop->IsOpen() || PC.Desktop->IsSuspended() || PC.IsCursorFree())
				{
					Finish(&PC, false, FString::Printf(TEXT("unexpected baseline before Alt+Enter regression (mode=%d open=%d susp=%d cursor=%d)"),
						FCalScreen::Current().Mode, PC.Desktop->IsOpen() ? 1 : 0, PC.Desktop->IsSuspended() ? 1 : 0, PC.IsCursorFree() ? 1 : 0));
					return;
				}
				SetKeyHeld(PC, EKeys::LeftAlt, true);
				EnterStage(EStage::DisplayExpiryTapEnter, Now);
				return;

			case EStage::DisplayExpiryTapEnter:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::DisplayExpiryReleaseAlt, Now);
				return;

			case EStage::DisplayExpiryReleaseAlt:
				SetKeyHeld(PC, EKeys::LeftAlt, false);
				EnterStage(EStage::DisplayExpiryWaitPending, Now);
				return;

			case EStage::DisplayExpiryWaitPending:
			{
				const int32 Mode = FCalScreen::Current().Mode;
				if (!PC.Desktop->IsOpen() || !PC.IsCursorFree() || Mode == 0)
				{
					return;
				}
				if (PC.Desktop->IsSuspended() || CalyxPrefs::Suspended(World))
				{
					Finish(&PC, false, TEXT("Alt+Enter unexpectedly suspended desktop/audio before focus loss"));
					return;
				}
				PendingDisplayMode = Mode;
				PendingDisplayStartedAt = Now;
				InactiveProbeCount = 0;
				RefLoc = Player->GetActorLocation();
				RefWeapon = Player->Weapon;
				EnterStage(EStage::DisplayExpiryDeactivate, Now);
				return;
			}

			case EStage::DisplayExpiryDeactivate:
				// Lose window focus while the 15s simulated display confirmation is pending.
				PC.Desktop->ActivationChanged(false);
				HeldKeys.Reset();
				if (!PC.Desktop->IsSuspended() || !CalyxPrefs::Suspended(World))
				{
					Finish(&PC, false, TEXT("ActivationChanged(false) while display confirm pending did not suspend audio/focus"));
					return;
				}
				if (!PC.IsCursorFree() || !PC.Desktop->IsOpen() || FCalScreen::Current().Mode != PendingDisplayMode)
				{
					Finish(&PC, false, FString::Printf(TEXT("focus loss corrupted pending display state (cursor=%d open=%d mode=%d)"),
						PC.IsCursorFree() ? 1 : 0, PC.Desktop->IsOpen() ? 1 : 0, FCalScreen::Current().Mode));
					return;
				}
				// Inject movement, sprint, aim, Enter (confirm), and Swap while unfocused; all must be swallowed.
				ForcePressKey(PC, EKeys::W);
				ForcePressKey(PC, EKeys::LeftShift);
				ForcePressKey(PC, EKeys::RightMouseButton);
				TapKey(PC, EKeys::Enter);
				TapKey(PC, PC.Desktop->Prefs.Key(ECalBind::Swap));
				EnterStage(EStage::DisplayExpiryWaitDeadlineWhileInactive, Now);
				return;

			case EStage::DisplayExpiryWaitDeadlineWhileInactive:
			{
				if (!AssertSuspendedAndBlocked(PC, World, *Player, TEXT("unfocused display countdown")))
				{
					return;
				}
				const double ElapsedSincePending = Now - PendingDisplayStartedAt;
				const int32 CurMode = FCalScreen::Current().Mode;
				const bool bStillPending = PC.Desktop->IsOpen();

				// Periodically re-probe Enter and Swap while unfocused to verify inputs stay swallowed across the countdown.
				if (bStillPending && ((InactiveProbeCount == 0 && ElapsedSincePending >= 5.0)
					|| (InactiveProbeCount == 1 && ElapsedSincePending >= 10.0)))
				{
					++InactiveProbeCount;
					TapKey(PC, EKeys::Enter);
					TapKey(PC, PC.Desktop->Prefs.Key(ECalBind::Swap));
					return;
				}

				if (bStillPending)
				{
					if (CurMode != PendingDisplayMode)
					{
						Finish(&PC, false, FString::Printf(TEXT("pending display mode drifted during unfocused countdown (%d -> %d)"),
							PendingDisplayMode, CurMode));
						return;
					}
					return;
				}

				// Pending modal closed while unfocused: must be deadline reversion to Windowed (0), never confirmation.
				if (CurMode != 0)
				{
					Finish(&PC, false, FString::Printf(TEXT("pending display change was confirmed (mode=%d) instead of reverting at deadline while unfocused"),
						CurMode));
					return;
				}
				if (ElapsedSincePending < DisplayExpiryMinElapsedSec)
				{
					Finish(&PC, false, FString::Printf(TEXT("display change reverted too early (%.2fs < %.1fs deadline)"),
						ElapsedSincePending, DisplayExpiryMinElapsedSec));
					return;
				}
				if (!AssertSuspendedAndBlocked(PC, World, *Player, TEXT("post-reversion while unfocused")))
				{
					return;
				}

				UE_LOG(LogCalyx, Display,
					TEXT("DESKTOPCHECK MILESTONE display_expiry_unfocused_reverted_ok elapsed=%.2fs mode=%d cursorFree=%d suspended=%d"),
					ElapsedSincePending, CurMode, PC.IsCursorFree() ? 1 : 0, CalyxPrefs::Suspended(World) ? 1 : 0);
				EnterStage(EStage::DisplayExpiryPostRevertBlockInactive, Now);
				return;
			}

			case EStage::DisplayExpiryPostRevertBlockInactive:
				// Remain unfocused after deadline reversion and keep probing held/tapped inputs.
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
					TapKey(PC, PC.Desktop->Prefs.Key(ECalBind::Swap));
					return;
				}
				if (FCalScreen::Current().Mode != 0 || PC.Desktop->IsOpen())
				{
					Finish(&PC, false, TEXT("reverted display state did not stay closed/windowed while still unfocused"));
					return;
				}
				if (!AssertSuspendedAndBlocked(PC, World, *Player, TEXT("post-revert unfocused hold")))
				{
					return;
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= SuspendedBlockHoldSec)
				{
					ReleaseAllKeys(PC);
					PC.Desktop->ActivationChanged(true);
					if (!PC.Desktop->IsSuspended() || !CalyxPrefs::Suspended(World) || !PC.IsCursorFree()
						|| PC.Desktop->IsOpen() || FCalScreen::Current().Mode != 0)
					{
						Finish(&PC, false, TEXT("ActivationChanged(true) after unfocused display expiry did not preserve Click-to-Resume/muted/free-cursor state"));
						return;
					}
					EnterStage(EStage::DisplayExpiryReactivatedBlock, Now);
				}
				return;

			case EStage::DisplayExpiryReactivatedBlock:
				// Reactivated but NOT yet clicked: audio must stay muted, cursor free, and all gameplay keys swallowed.
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
					ForcePressKey(PC, EKeys::W);
					ForcePressKey(PC, EKeys::LeftShift);
					ForcePressKey(PC, EKeys::RightMouseButton);
					TapKey(PC, PC.Desktop->Prefs.Key(ECalBind::Swap));
					return;
				}
				if (FCalScreen::Current().Mode != 0 || PC.Desktop->IsOpen())
				{
					Finish(&PC, false, TEXT("reactivation reopened display confirm or altered reverted mode"));
					return;
				}
				if (!AssertSuspendedAndBlocked(PC, World, *Player, TEXT("reactivated before click-to-resume")))
				{
					return;
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= SuspendedBlockHoldSec)
				{
					ReleaseAllKeys(PC);
					EnterStage(EStage::DisplayExpiryClickToResume, Now);
				}
				return;

			case EStage::DisplayExpiryClickToResume:
				if (++QuietFrames < 2)
				{
					return;
				}
				TapKey(PC, EKeys::LeftMouseButton);
				EnterStage(EStage::DisplayExpiryWaitResumed, Now);
				return;

			case EStage::DisplayExpiryWaitResumed:
				if (PC.Desktop->IsSuspended() || CalyxPrefs::Suspended(World) || PC.IsCursorFree() || PC.IsDesktopOpen())
				{
					return;
				}
				if (FCalScreen::Current().Mode != 0)
				{
					Finish(&PC, false, FString::Printf(TEXT("display mode changed after click-to-resume (mode=%d)"), FCalScreen::Current().Mode));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE display_expiry_resumed_ok mode=0 cursorFree=0 suspended=0"));
				RefLoc = Player->GetActorLocation();
				RefWeapon = Player->Weapon;
				EnterStage(EStage::DisplayExpiryVerifyPostResumeMove, Now);
				return;

			case EStage::DisplayExpiryVerifyPostResumeMove:
				if (!bSentKeysInStage)
				{
					bSentKeysInStage = true;
					SetKeyHeld(PC, EKeys::D, true);
					return;
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= PostResumeMoveHoldSec)
				{
					SetKeyHeld(PC, EKeys::D, false);
					const double Moved = FVector::Dist2D(Player->GetActorLocation(), RefLoc);
					if (Moved < 25.0)
					{
						Finish(&PC, false, FString::Printf(TEXT("movement key D failed after unfocused display-expiry resume (moved=%.1f cm)"), Moved));
						return;
					}
					EnterStage(EStage::DisplayExpiryVerifyPostResumeSwap, Now);
				}
				return;

			case EStage::DisplayExpiryVerifyPostResumeSwap:
				if (Player->Combat->IsSwapping())
				{
					return;
				}
				RefWeapon = Player->Weapon;
				TapKey(PC, PC.Desktop->Prefs.Key(ECalBind::Swap));
				EnterStage(EStage::DisplayExpiryWaitPostResumeSwap, Now);
				return;

			case EStage::DisplayExpiryWaitPostResumeSwap:
				if (Player->Weapon == RefWeapon || Player->Combat->IsSwapping())
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE display_expiry_keys_after_ok weapon=%d"), int32(Player->Weapon));
				EnterStage(EStage::DisplayExpiryWaitQuiet, Now);
				return;

			case EStage::DisplayExpiryWaitQuiet:
				if (Player->GetVelocity().Size2D() >= 10.0)
				{
					return;
				}
				EnterStage(EStage::OpenEscapeMenu, Now);
				return;

			case EStage::OpenEscapeMenu:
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
				EnterStage(EStage::CaptureEscapeMenu, Now);
				return;

			case EStage::CaptureEscapeMenu:
				StepCapture(PC, TEXT("02_escape_menu.png"), TEXT("escape_menu_captured"), EStage::CloseEscapeMenu, Now);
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
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE escape_menu_toggle_ok"));
				RefLoc = Player->GetActorLocation();
				RefWeapon = Player->Weapon;
				EnterStage(EStage::OpenChat, Now);
				return;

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
				SendSlateText(PC, ChatProbeMessage);
				// Also inject raw gameplay keys while chat is open to assert zero movement, sprint, aim, jump, or swap.
				TapKey(PC, EKeys::W);
				TapKey(PC, EKeys::LeftShift);
				TapKey(PC, EKeys::E);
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
				const bool bDelivered = PS && PS->GetVisibleChatHistory().ContainsByPredicate([](const FCalyxChatMessage& Msg)
				{
					return Msg.Text == ChatProbeMessage;
				});
				if (!bDelivered)
				{
					Finish(&PC, false, TEXT("submitted chat message was not delivered to local history"));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE chat_no_movement_ok"));
				EnterStage(EStage::VerifyPrefsAndSimulatedScreen, Now);
				return;
			}

			case EStage::VerifyPrefsAndSimulatedScreen:
				if (!RunPrefsAndSimulatedScreenChecks(PC, World))
				{
					return;
				}
				EnterStage(EStage::VerifyOldSwapKeyIgnored, Now);
				return;

			case EStage::VerifyOldSwapKeyIgnored:
				if (Player->Combat->IsSwapping())
				{
					return;
				}
				RefWeapon = Player->Weapon;
				// Swap was rebound from Q -> G; pressing old key Q must do nothing in ACalyxController::PostProcessInput.
				TapKey(PC, EKeys::Q);
				EnterStage(EStage::WaitOldSwapKeyCheck, Now);
				return;

			case EStage::WaitOldSwapKeyCheck:
				if (Player->Combat->IsSwapping() || Player->Weapon != RefWeapon)
				{
					Finish(&PC, false, TEXT("old Swap key Q still triggered weapon swap after rebind to G"));
					return;
				}
				if (++QuietFrames < 6)
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE old_bind_blocked_ok key=Q"));
				EnterStage(EStage::TriggerNewSwapKey, Now);
				return;

			case EStage::TriggerNewSwapKey:
				// Press newly bound key G and verify ACalyxController::PostProcessInput swaps the weapon.
				TapKey(PC, EKeys::G);
				EnterStage(EStage::WaitNewSwapCommitted, Now);
				return;

			case EStage::WaitNewSwapCommitted:
				if (Player->Weapon == RefWeapon || Player->Combat->IsSwapping())
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("DESKTOPCHECK MILESTONE new_bind_active_ok key=G weapon=%d"), int32(Player->Weapon));
				EnterStage(EStage::WaitGameplayQuietForShot, Now);
				return;

			case EStage::WaitGameplayQuietForShot:
				if (Player->GetVelocity().Size2D() >= 10.0 || PC.IsDesktopOpen() || PC.IsSocialOpen() || PC.Desktop->IsSuspended())
				{
					return;
				}
				EnterStage(EStage::CaptureGameplayMinimap, Now);
				return;

			case EStage::CaptureGameplayMinimap:
				StepCapture(PC, TEXT("03_gameplay_minimap.png"), TEXT("gameplay_minimap_captured"), EStage::FrameLimit, Now);
				return;

			case EStage::FrameLimit:
				TickFrameLimit(PC, Now);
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
	FString TestId;
	FString ShotsDir;
	return ParseConfig(TestId, ShotsDir);
}

void Tick(ACalyxController& PC, float Dt)
{
	if (!IsEnabled())
	{
		return;
	}
	Runner().Tick(PC, Dt);
}

} // namespace CalyxDesktopCheck

#endif // WITH_EDITOR
