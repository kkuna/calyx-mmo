#include "CalyxWardrobeCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxWorld.h"
#include "SeekerAppearanceComponent.h"

#include "AssetCompilingManager.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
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

namespace CalyxWardrobeCheck
{
namespace
{
	constexpr double GlobalTimeoutSec = 75.0;
	constexpr double StageTimeoutSec = 15.0;
	constexpr float InitialLitSettleSec = 1.25f;
	constexpr float CreateTurnHoldSec = 0.32f;
	constexpr float PlayMoveHoldSec = 0.22f;
	constexpr int32 TargetSlot = 2;
	constexpr const TCHAR* TargetSeekerName = TEXT("Kestrel Vale");

	// Expected look after Create keyboard sequence:
	// Preset 0 (Sunreach) -> Right x4 => Preset 4 (Foundry: Build=2, Face=2, Tone=6, Style=1, Hair=8, Iris=0, Freckles=0, Mark=3, Pigment=0, Dye=4)
	// Row 0 -> Up x2 => Row 10 (Cloth Dye) -> Right x2 => Dye=6 (Petrol)
	// Row 10 -> Up x2 => Row 8 (Marking) -> Right x1 => Mark=4 (Scar)
	FCalLook MakeExpectedLook()
	{
		FCalLook Look;
		Look.Build = 2;
		Look.Face = 2;
		Look.Tone = 6;
		Look.Style = 1;
		Look.Hair = 8;
		Look.Iris = 0;
		Look.Freckles = 0;
		Look.Mark = 4;
		Look.Pigment = 0;
		Look.Dye = 6;
		Look.bHideHelmet = false;
		return Look;
	}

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
			|| !FParse::Param(CmdLine, TEXT("CalyxProfiles"))
			|| FParse::Param(CmdLine, TEXT("CalyxLocalGuests")))
		{
			return false;
		}
		if (!FParse::Value(CmdLine, TEXT("CalyxProfileTest="), OutTestId)
			|| !FParse::Value(CmdLine, TEXT("CalyxWardrobeShots="), OutShotsDir))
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
		WaitChooseReady = 0,
		ChooseSelectSlot2,
		CaptureChoose,
		ChooseOpenSlot2,
		WaitCreateFocused,
		BlurCreateName,
		WaitCreateBlurred,
		CreateStepLook,
		CreateTurnHold,
		CreateZoomTorso,
		WaitCreateTorsoSettled,
		WaitCreateFaceSettled,
		CreateFocusName,
		WaitCreateNameRefocused,
		CreateTypeName,
		CaptureCreate,
		CreateSubmitEnter,
		WaitPlayingCommitted,
		SheetOpenWithC,
		WaitSheetOpenC,
		SheetCloseWithC,
		WaitSheetClosedC,
		SheetOpenWithI,
		WaitSheetOpenI,
		PreviewCopperGuards,
		WaitCopperGuardsPreview,
		RevertCopperGuardsPreview,
		WaitCopperGuardsReverted,
		ReSelectCopperGuardsStep1Up,
		ReSelectCopperGuardsStep2Down,
		WaitCopperGuardsDraftForShot,
		CaptureSheetDraft,
		CommitCopperGuards,
		WaitCopperGuardsCommitted,
		SelectReedCrown,
		CommitReedCrown,
		WaitReedCrownCommitted,
		ToggleHelmetHide,
		WaitHelmetHidden,
		ToggleHelmetShow,
		WaitHelmetShown,
		ZoomBackToFull,
		WaitFullZoomSettled,
		CaptureSheetEquipped,
		CloseSheetEscape,
		WaitSheetClosedEscape,
		VerifyGameplayMove,
		WaitGameplayQuiet,
		CapturePlayView,
		Done,
	};

	struct FRunner
	{
		bool bInitialized = false;
		bool bEnded = false;
		FString TestId;
		FString ShotsDir;
		EStage Stage = EStage::WaitChooseReady;

		double RunStartedAt = 0.0;
		double StageEnteredAt = 0.0;
		float InitialLitSettled = 0.0f;
		float HoldElapsed = 0.0f;
		int32 QuietFrames = 0;

		// Key state & release tracking
		TArray<FKey> PendingRelease;
		TSet<FKey> HeldKeys;

		// Create look keyboard script
		int32 LookStepIndex = 0;
		float PreTurnCameraYaw = 0.0f;

		// Screenshot sub-state
		bool bShotRequested = false;
		FString ActiveShotPath;
		int32 ShotsCaptured = 0;

		// Verified baseline & movement state
		int32 BaseRev = 0;
		int32 BaseArmor = 0;
		int32 BasePower = 0;
		FVector PreMoveLoc = FVector::ZeroVector;

		float LastLens = 0.f;
		int32 StableLensFrames = 0;
		bool LensSettled(const ACalyxController& PC, double Now)
		{
			if (!PC.PlayerCameraManager) return false;
			const float Lens = PC.PlayerCameraManager->GetFOVAngle();
			StableLensFrames = FMath::IsNearlyEqual(LastLens, Lens, .04f) ? StableLensFrames + 1 : 0;
			LastLens = Lens;
			return StableLensFrames >= 5 && Now - StageEnteredAt > 0.45;
		}

		void EnterStage(EStage Next, double Now)
		{
			Stage = Next;
			StableLensFrames = 0;
			StageEnteredAt = Now;
			QuietFrames = 0;
			HoldElapsed = 0.0f;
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
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK PASS %s"), *Detail);
			}
			else
			{
				UE_LOG(LogCalyx, Error, TEXT("WARDROBECHECK FAIL stage=%d %s"), static_cast<int32>(FailedStage), *Detail);
			}
			FPlatformMisc::RequestExit(false);
		}

		// Waits for assets + 3 quiet frames, requests a UI+3D viewport screenshot, and verifies PNG written.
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
				// bInShowUI=true routes through FSlateApplication::TakeScreenshot so Slate UI is composited over the 3D viewport.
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
			UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE %s file=%s bytes=%lld"), MilestoneTag, FileName, Bytes);
			EnterStage(NextStage, Now);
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
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK START testId=%s shots=%s"), *TestId, *ShotsDir);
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
			if (Now - StageEnteredAt > StageTimeoutSec)
			{
				Finish(&PC, false, FString::Printf(TEXT("stage timeout (%.1fs) at stage=%d"), StageTimeoutSec, static_cast<int32>(Stage)));
				return;
			}

			// Always finish releasing a tapped key on its own frame so repeated taps and LastConsumedFrame never collide.
			if (FlushPendingReleases(PC))
			{
				return;
			}

			ACalyxCharacter* Player = Cast<ACalyxCharacter>(PC.GetPawn());
			UCalyxProfileComponent* Profile = Player ? Player->Profile.Get() : nullptr;
			if (!Player || !Profile)
			{
				return;
			}

			switch (Stage)
			{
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
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE choose_ready viewport=%.0fx%.0f"), ViewSize.X, ViewSize.Y);
				EnterStage(EStage::ChooseSelectSlot2, Now);
				return;
			}

			case EStage::ChooseSelectSlot2:
				// Initial SelectedChooseSlot is 1; tap Right so Slot 2 is highlighted before capture & open.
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
					Finish(&PC, false, FString::Printf(TEXT("slot open failed: %s"), *Profile->Notice()));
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
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE create_opened slot=%d"), Profile->LocalSlot());
				EnterStage(EStage::BlurCreateName, Now);
				return;

			case EStage::BlurCreateName:
				// Use the panel's real desktop Tab shortcut via Slate to leave the name box for look/turn controls.
				SendSlateKeyTap(PC, EKeys::Tab);
				EnterStage(EStage::WaitCreateBlurred, Now);
				return;

			case EStage::WaitCreateBlurred:
				if (IsEditableTextFocused(PC))
				{
					return;
				}
				LookStepIndex = 0;
				EnterStage(EStage::CreateStepLook, Now);
				return;

			case EStage::CreateStepLook:
			{
				// Row 0 Preset: Right x4 (Foundry) -> Up x2 (Row 10 Cloth Dye) -> Right x2 (Petrol) -> Up x2 (Row 8 Marking) -> Right x1 (Scar).
				static const FKey Sequence[] =
				{
					EKeys::Right, EKeys::Right, EKeys::Right, EKeys::Right,
					EKeys::Up, EKeys::Up,
					EKeys::Right, EKeys::Right,
					EKeys::Up, EKeys::Up,
					EKeys::Right,
				};
				if (LookStepIndex < UE_ARRAY_COUNT(Sequence))
				{
					TapKey(PC, Sequence[LookStepIndex++]);
					return;
				}
				PreTurnCameraYaw = PC.PlayerCameraManager ? PC.PlayerCameraManager->GetCameraRotation().Yaw : 0.0f;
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
					if (PC.PlayerCameraManager)
					{
						const float NewYaw = PC.PlayerCameraManager->GetCameraRotation().Yaw;
						const float TurnDelta = FMath::Abs(FRotator::NormalizeAxis(NewYaw - PreTurnCameraYaw));
						if (TurnDelta < 8.0f)
						{
							Finish(&PC, false, FString::Printf(TEXT("Create stage A-turn did not rotate preview camera (delta=%.2f deg)"), TurnDelta));
							return;
						}
						UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE create_turned yawDelta=%.1f"), TurnDelta);
					}
					EnterStage(EStage::CreateZoomTorso, Now);
				}
				return;

			case EStage::CreateZoomTorso:
				// Full (46 deg) -> Torso (44 deg) hero portrait framing.
				TapKey(PC, EKeys::V);
				EnterStage(EStage::WaitCreateTorsoSettled, Now);
				return;

			case EStage::WaitCreateTorsoSettled:
				if (!LensSettled(PC, Now)) return;
				TapKey(PC, EKeys::V);
				EnterStage(EStage::WaitCreateFaceSettled, Now);
				return;

			case EStage::WaitCreateFaceSettled:
				if (!LensSettled(PC, Now)) return;
				EnterStage(EStage::CreateFocusName, Now);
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
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE create_named name='%s'"), TargetSeekerName);
				EnterStage(EStage::CaptureCreate, Now);
				return;

			case EStage::CaptureCreate:
				StepCapture(PC, TEXT("02_create.png"), TEXT("create_captured"), EStage::CreateSubmitEnter, Now);
				return;

			case EStage::CreateSubmitEnter:
				if (!IsEditableTextFocused(PC))
				{
					Finish(&PC, false, TEXT("Create name input lost focus before Enter submit"));
					return;
				}
				SendSlateKeyTap(PC, EKeys::Enter);
				EnterStage(EStage::WaitPlayingCommitted, Now);
				return;

			case EStage::WaitPlayingCommitted:
			{
				if (Profile->Busy())
				{
					return;
				}
				if (Profile->Step() == ECalProfileStep::Failed)
				{
					Finish(&PC, false, FString::Printf(TEXT("Create failed: %s"), *Profile->Notice()));
					return;
				}
				if (Profile->Step() != ECalProfileStep::Playing || PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				const FCalProgress& Prog = Profile->Progress();
				const FCalLook ExpectedLook = MakeExpectedLook();
				if (Prog.Name != TargetSeekerName)
				{
					Finish(&PC, false, FString::Printf(TEXT("committed Name mismatch: expected '%s', got '%s'"), TargetSeekerName, *Prog.Name));
					return;
				}
				if (!(Prog.Look == ExpectedLook))
				{
					Finish(&PC, false, FString::Printf(
						TEXT("committed Look mismatch: Build=%u Face=%u Tone=%u Style=%u Hair=%u Mark=%u Dye=%u"),
						Prog.Look.Build, Prog.Look.Face, Prog.Look.Tone, Prog.Look.Style, Prog.Look.Hair, Prog.Look.Mark, Prog.Look.Dye));
					return;
				}
				const FCalOutfit& Worn = Profile->Worn();
				if (!Worn.bActive || !(Worn.Look == ExpectedLook) || Worn.Head != 0 || Worn.Gloves != 0 || Worn.Chest != 1 || Worn.Legs != 1)
				{
					Finish(&PC, false, FString::Printf(
						TEXT("unexpected starter Worn outfit active=%d H=%u C=%u G=%u L=%u B=%u"),
						Worn.bActive ? 1 : 0, Worn.Head, Worn.Chest, Worn.Gloves, Worn.Legs, Worn.Back));
					return;
				}
				const FCalGearStats BaseStats = Profile->Stats(false);
				BaseRev = Prog.Revision;
				BaseArmor = BaseStats.Armor;
				BasePower = BaseStats.Power;
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE playing_verified name='%s' slot=%d rev=%d armor=%d power=%d bag=%d"),
					*Prog.Name, Profile->LocalSlot(), BaseRev, BaseArmor, BasePower, CalyxGear::BagCount(Prog));
				EnterStage(EStage::SheetOpenWithC, Now);
				return;
			}

			case EStage::SheetOpenWithC:
				TapKey(PC, EKeys::C);
				EnterStage(EStage::WaitSheetOpenC, Now);
				return;

			case EStage::WaitSheetOpenC:
				if (!PC.IsProfileOpen() || !PC.IsCursorFree())
				{
					return;
				}
				EnterStage(EStage::SheetCloseWithC, Now);
				return;

			case EStage::SheetCloseWithC:
				TapKey(PC, EKeys::C);
				EnterStage(EStage::WaitSheetClosedC, Now);
				return;

			case EStage::WaitSheetClosedC:
				if (PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE sheet_c_toggle_ok"));
				EnterStage(EStage::SheetOpenWithI, Now);
				return;

			case EStage::SheetOpenWithI:
				TapKey(PC, EKeys::I);
				EnterStage(EStage::WaitSheetOpenI, Now);
				return;

			case EStage::WaitSheetOpenI:
				if (!PC.IsProfileOpen() || !PC.IsCursorFree())
				{
					return;
				}
				EnterStage(EStage::PreviewCopperGuards, Now);
				return;

			case EStage::PreviewCopperGuards:
				// OpenSheet(bFocusBag=true) places KeyboardGridIndex at 7 (Bag[0]=ReedCrown); Right selects Bag[1]=CopperGuards and activates draft preview.
				TapKey(PC, EKeys::Right);
				EnterStage(EStage::WaitCopperGuardsPreview, Now);
				return;

			case EStage::WaitCopperGuardsPreview:
				if (!Player->Outfit || !Player->Outfit->WearsGuards())
				{
					return;
				}
				if (Profile->Worn().Gloves != 0)
				{
					Finish(&PC, false, TEXT("Copper Guards draft preview mutated committed Worn().Gloves before Enter"));
					return;
				}
				EnterStage(EStage::RevertCopperGuardsPreview, Now);
				return;

			case EStage::RevertCopperGuardsPreview:
				TapKey(PC, EKeys::R);
				EnterStage(EStage::WaitCopperGuardsReverted, Now);
				return;

			case EStage::WaitCopperGuardsReverted:
				if (!Player->Outfit || Player->Outfit->WearsGuards())
				{
					return;
				}
				if (Profile->Worn().Gloves != 0)
				{
					Finish(&PC, false, TEXT("R-revert left Gloves committed unexpectedly"));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE draft_preview_revert_ok"));
				EnterStage(EStage::ReSelectCopperGuardsStep1Up, Now);
				return;

			case EStage::ReSelectCopperGuardsStep1Up:
				// Index 8 (Bag[1]) -> Up -> Index 3 (Chest) without changing Full camera preset.
				TapKey(PC, EKeys::Up);
				EnterStage(EStage::ReSelectCopperGuardsStep2Down, Now);
				return;

			case EStage::ReSelectCopperGuardsStep2Down:
				// Index 3 (Chest) -> Down -> Index 8 (Bag[1]=CopperGuards), re-activating draft preview in Full view.
				TapKey(PC, EKeys::Down);
				EnterStage(EStage::WaitCopperGuardsDraftForShot, Now);
				return;

			case EStage::WaitCopperGuardsDraftForShot:
				if (!Player->Outfit || !Player->Outfit->WearsGuards() || Profile->Worn().Gloves != 0)
				{
					return;
				}
				EnterStage(EStage::CaptureSheetDraft, Now);
				return;

			case EStage::CaptureSheetDraft:
				StepCapture(PC, TEXT("03_sheet_draft.png"), TEXT("sheet_draft_captured"), EStage::CommitCopperGuards, Now);
				return;

			case EStage::CommitCopperGuards:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::WaitCopperGuardsCommitted, Now);
				return;

			case EStage::WaitCopperGuardsCommitted:
			{
				if (Profile->Busy() || Profile->Worn().Gloves != CalyxGear::Info(ECalItem::CopperGuards).Design)
				{
					return;
				}
				const FCalGearStats Stats = Profile->Stats(false);
				const FCalItemInfo& Info = CalyxGear::Info(ECalItem::CopperGuards);
				if (Stats.Armor != BaseArmor + Info.Armor || Stats.Power != BasePower + Info.Power)
				{
					Finish(&PC, false, FString::Printf(
						TEXT("Copper Guards stat delta mismatch: Armor=%d (want %d) Power=%d (want %d)"),
						Stats.Armor, BaseArmor + Info.Armor, Stats.Power, BasePower + Info.Power));
					return;
				}
				if (Profile->Progress().Revision <= BaseRev || CalyxGear::BagCount(Profile->Progress()) != 3)
				{
					Finish(&PC, false, FString::Printf(
						TEXT("Copper Guards commit metadata mismatch: rev=%d (base %d) bag=%d"),
						Profile->Progress().Revision, BaseRev, CalyxGear::BagCount(Profile->Progress())));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gloves_committed armor=%d power=%d rev=%d"),
					Stats.Armor, Stats.Power, Profile->Progress().Revision);
				EnterStage(EStage::SelectReedCrown, Now);
				return;
			}

			case EStage::SelectReedCrown:
				// Index 8 -> Left -> Index 7 (Bag[0]=ReedCrown, Head); previews ReedCrown & zooms Face.
				TapKey(PC, EKeys::Left);
				EnterStage(EStage::CommitReedCrown, Now);
				return;

			case EStage::CommitReedCrown:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::WaitReedCrownCommitted, Now);
				return;

			case EStage::WaitReedCrownCommitted:
			{
				if (Profile->Busy() || Profile->Worn().Head != CalyxGear::Info(ECalItem::ReedCrown).Design)
				{
					return;
				}
				const FCalGearStats Stats = Profile->Stats(false);
				const int32 WantArmor = BaseArmor + CalyxGear::Info(ECalItem::CopperGuards).Armor + CalyxGear::Info(ECalItem::ReedCrown).Armor;
				const int32 WantPower = BasePower + CalyxGear::Info(ECalItem::CopperGuards).Power + CalyxGear::Info(ECalItem::ReedCrown).Power;
				if (Stats.Armor != WantArmor || Stats.Power != WantPower || CalyxGear::BagCount(Profile->Progress()) != 2)
				{
					Finish(&PC, false, FString::Printf(
						TEXT("Reed Crown commit mismatch: Armor=%d/%d Power=%d/%d Bag=%d"),
						Stats.Armor, WantArmor, Stats.Power, WantPower, CalyxGear::BagCount(Profile->Progress())));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE crown_committed armor=%d power=%d rev=%d"),
					Stats.Armor, Stats.Power, Profile->Progress().Revision);
				EnterStage(EStage::ToggleHelmetHide, Now);
				return;
			}

			case EStage::ToggleHelmetHide:
				TapKey(PC, EKeys::H);
				EnterStage(EStage::WaitHelmetHidden, Now);
				return;

			case EStage::WaitHelmetHidden:
				if (Profile->Busy() || !Profile->Progress().Look.bHideHelmet || Profile->Worn().Head != 0)
				{
					return;
				}
				EnterStage(EStage::ToggleHelmetShow, Now);
				return;

			case EStage::ToggleHelmetShow:
				TapKey(PC, EKeys::H);
				EnterStage(EStage::WaitHelmetShown, Now);
				return;

			case EStage::WaitHelmetShown:
				if (Profile->Busy() || Profile->Progress().Look.bHideHelmet || Profile->Worn().Head != CalyxGear::Info(ECalItem::ReedCrown).Design)
				{
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE hide_helmet_roundtrip_ok"));
				EnterStage(EStage::ZoomBackToFull, Now);
				return;

			case EStage::ZoomBackToFull:
				// ReedCrown preview moved CamPreset to Face (40 deg); one V tap cycles Face -> Full (46 deg).
				TapKey(PC, EKeys::V);
				EnterStage(EStage::WaitFullZoomSettled, Now);
				return;

			case EStage::WaitFullZoomSettled:
				if (!LensSettled(PC, Now)) return;
				EnterStage(EStage::CaptureSheetEquipped, Now);
				return;

			case EStage::CaptureSheetEquipped:
				StepCapture(PC, TEXT("04_sheet_equipped.png"), TEXT("sheet_equipped_captured"), EStage::CloseSheetEscape, Now);
				return;

			case EStage::CloseSheetEscape:
				if (!PC.IsProfileOpen())
				{
					Finish(&PC, false, TEXT("sheet closed unexpectedly before Escape"));
					return;
				}
				TapKey(PC, EKeys::Escape);
				EnterStage(EStage::WaitSheetClosedEscape, Now);
				return;

			case EStage::WaitSheetClosedEscape:
				if (PC.IsProfileOpen() || PC.IsCursorFree())
				{
					return;
				}
				PreMoveLoc = Player->GetActorLocation();
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE sheet_closed_escape"));
				EnterStage(EStage::VerifyGameplayMove, Now);
				return;

			case EStage::VerifyGameplayMove:
				if (HoldElapsed == 0.0f)
				{
					SetKeyHeld(PC, EKeys::W, true);
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= PlayMoveHoldSec)
				{
					SetKeyHeld(PC, EKeys::W, false);
					const double Moved = FVector::Dist2D(Player->GetActorLocation(), PreMoveLoc);
					if (Moved < 25.0)
					{
						Finish(&PC, false, FString::Printf(TEXT("ordinary W movement inactive after closing sheet (moved=%.1f cm)"), Moved));
						return;
					}
					UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gameplay_controls_ok moved=%.1fcm"), Moved);
					EnterStage(EStage::WaitGameplayQuiet, Now);
				}
				return;

			case EStage::WaitGameplayQuiet:
				if (Player->GetVelocity().Size2D() >= 10.0)
				{
					return;
				}
				EnterStage(EStage::CapturePlayView, Now);
				return;

			case EStage::CapturePlayView:
				if (StepCapture(PC, TEXT("05_play.png"), TEXT("play_captured"), EStage::Done, Now))
				{
					const FCalGearStats FinalStats = Profile->Stats(false);
					Finish(&PC, true, FString::Printf(
						TEXT("slot=%d name='%s' rev=%d armor=%d->%d power=%d->%d bag=%d shots=%d"),
						Profile->LocalSlot(),
						*Profile->Progress().Name,
						Profile->Progress().Revision,
						BaseArmor, FinalStats.Armor,
						BasePower, FinalStats.Power,
						CalyxGear::BagCount(Profile->Progress()),
						ShotsCaptured));
				}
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

} // namespace CalyxWardrobeCheck

#endif // WITH_EDITOR
