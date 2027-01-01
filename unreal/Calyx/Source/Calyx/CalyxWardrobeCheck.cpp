#include "CalyxWardrobeCheck.h"

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxJobPanel.h"
#include "CalyxJobs.h"
#include "CalyxJobWorld.h"
#include "CalyxCraft.h"
#include "SunreachCamp.h"
#include "SunreachGather.h"
#include "ReachTraversal.h"
#include "WestReach.h"
#include "RoadCart.h"
#include "GameFramework/GameStateBase.h"
#include "CalyxCharacter.h"
#include "CalyxGear.h"
#include "CalyxCombatComponent.h"
#include "CalyxSupportComponent.h"
#include "HuntPlayerComponent.h"
#include "Misc/FileHelper.h"
#include "Widgets/Text/STextBlock.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SeekerImplementsComponent.h"
#include "WeaverWorkshop.h"
#include "CalyxProfileComponent.h"
#include "CalyxProfileTypes.h"
#include "CalyxWorld.h"
#include "SeekerAppearanceComponent.h"

#include "AssetCompilingManager.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Slate/SceneViewport.h"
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
#include "Layout/Children.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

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
		PortraitTorso, PortraitToFace, PortraitFace, PortraitToFull, PortraitFull,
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
		GearPage,
		CloseSheetEscape,
		WaitSheetClosedEscape,
		VerifyGameplayMove,
		WaitGameplayQuiet,
		CapturePlayView,
		KitTravel, KitOpen, KitTab, KitSlot, KitSelect, KitPreview, KitRevert, KitCommit, KitSaved,
		KitExit, KitCarry, KitSwap, KitCast, KitAction, KitEffect, Road, GearRun, Complete,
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
		double PreTurnRelativeYaw = 0.0;
		FRotator BeforeArmoryRotation = FRotator::ZeroRotator;

		// Screenshot sub-state
		bool bShotRequested = false;
		FString ActiveShotPath;
		int32 ShotsCaptured = 0;

		// -CalyxGearRun: wear, take off, temper and retune through the real sheet, all saved. -CalyxGearReload: a second
		// launch reads that save back. GearActs holds the script.
		bool bGearRun = false, bGearReload = false, bActed = false, bChecked = false;
		int32 GearAt = 0;
		double ActedAt = 0.0;
		FCalProgress Before;
		FGuid Crown, Guards, Spear, Tempered, Retuned;

		// The gear page with rolled finds. Only with CALYX_WARDROBE_GEAR=1 in the environment.
		int32 GearStep = 0;
		FCalProgress GearBefore;
		FTransform GearPlace;

		int32 RoadStep = 0, RoadXP = 0, RoadShards = 0, RoadSalves = 0;
		int32 Kit = 0, KitDown = 0, DraftRevision = 0, CastIndex = 0;
		bool bKitReverted = false;
		FVector FieldPlace = FVector::ZeroVector;
		double FieldYaw = 0.;
		ECalyxWeapon KitWeapon() const { return Kit == 0 ? ECalyxWeapon::Maul : (Kit == 1 ? ECalyxWeapon::Pulse : ECalyxWeapon::Mender); }
		ECalyxWeapon CastWeapon() const { return CastIndex == 0 ? ECalyxWeapon::Maul : (CastIndex == 1 ? ECalyxWeapon::Pulse : ECalyxWeapon::Mender); }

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

		// The sheet's tiles: seven worn places in this order, then the pack in the order things are held.
		static int32 TileOf(const FCalProgress& Saved, const FGuid& Id)
		{
			static constexpr ECalSlot Order[] = { ECalSlot::Primary, ECalSlot::Secondary, ECalSlot::Head, ECalSlot::Chest, ECalSlot::Gloves, ECalSlot::Legs, ECalSlot::Back };
			int32 Cell = UE_ARRAY_COUNT(Order);
			for (const FCalItemRow& Row : Saved.Items)
			{
				if (Row.Equipped != ECalSlot::None)
				{
					for (int32 I = 0; Row.Id == Id && I < UE_ARRAY_COUNT(Order); ++I) if (Order[I] == Row.Equipped) return I;
				}
				else if (Row.Kind != ECalItem::None)
				{
					if (Row.Id == Id) return Cell;
					++Cell;
				}
			}
			return INDEX_NONE;
		}

		static bool IsWorn(const FCalProgress& Saved, const FGuid& Id)
		{
			const FCalItemRow* Row = CalyxGear::Find(Saved, Id);
			return Row && Row->Equipped != ECalSlot::None;
		}

		// Only what is really on screen counts: a hidden page keeps its widgets.
		static bool OnScreen(const TSharedRef<SWidget>& From, TFunctionRef<bool(const TSharedRef<SWidget>&)> Is)
		{
			if (!From->GetVisibility().IsVisible()) return false;
			if (Is(From)) return true;
			FChildren* Children = From->GetChildren();
			for (int32 I = 0; Children && I < Children->Num(); ++I)
			{
				if (OnScreen(Children->GetChildAt(I), Is)) return true;
			}
			return false;
		}

		static bool SheetSays(const ACalyxController& PC, const TCHAR* Words)
		{
			const UGameViewportClient* Client = PC.GetWorld()->GetGameViewport();
			const TSharedPtr<SWindow> Window = Client ? Client->GetWindow() : nullptr;
			return Window && OnScreen(Window.ToSharedRef(), [Words](const TSharedRef<SWidget>& Widget)
			{
				return Widget->GetType() == FName(TEXT("STextBlock")) && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString().Contains(Words);
			});
		}

		static bool TileShows(const ACalyxController& PC, int32 Index)
		{
			const UGameViewportClient* Client = PC.GetWorld()->GetGameViewport();
			const TSharedPtr<SWindow> Window = Client ? Client->GetWindow() : nullptr;
			return Window && OnScreen(Window.ToSharedRef(), [Index](const TSharedRef<SWidget>& Widget) { return Widget->GetTag() == FName(TEXT("SheetTile"), Index + 1); });
		}

		// As Windows sends it: press, release, the double click, release.
		bool DoubleClickTile(const ACalyxController& PC, int32 Index)
		{
			if (!PointAtTile(PC, Index, EKeys::LeftMouseButton)) return false;
			FSlateApplication& App = FSlateApplication::Get();
			const FVector2D At(App.GetCursorPos());
			const TSet<FKey> Held{ EKeys::LeftMouseButton };
			App.ProcessMouseButtonDoubleClickEvent(nullptr, FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, Held, EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
			App.ProcessMouseButtonUpEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
			return true;
		}

		// Everything a temper, a retune or a change of clothes may touch, as text to compare across a restart.
		static FString Kept(const FCalProgress& Saved)
		{
			TArray<FString> Lines;
			for (const FCalItemRow& Row : Saved.Items)
			{
				FString Line = FString::Printf(TEXT("%s kind=%d level=%d quality=%d worn=%d count=%d"), *Row.Id.ToString(), int32(Row.Kind), int32(Row.ItemLevel), int32(Row.Quality), int32(Row.Equipped), Row.Quantity);
				for (const FCalAffix& Bonus : Row.Affixes) Line += FString::Printf(TEXT(" %d+%d"), int32(Bonus.Stat), int32(Bonus.Value));
				for (const FCalAffix& Bonus : Row.Pending) Line += FString::Printf(TEXT(" or%d+%d"), int32(Bonus.Stat), int32(Bonus.Value));
				for (const ECalItem Coil : Row.Coils) Line += FString::Printf(TEXT(" coil%d"), int32(Coil));
				Lines.Add(MoveTemp(Line));
			}
			Lines.Sort();
			return FString::Printf(TEXT("shards=%d salvage=%d\n"), Saved.Shards, Saved.Salvage) + FString::Join(Lines, TEXT("\n"));
		}

		struct FGearAct
		{
			const TCHAR* Name;
			TFunction<bool()> Do;
			TFunction<FString()> Check; // empty when all is as it should be
			const TCHAR* Shot = nullptr;
		};

		TArray<FGearAct> GearActs(ACalyxController& PC, ACalyxCharacter& Player, UCalyxProfileComponent& Profile)
		{
			using FWhy = FString;
			const auto Saved = [&Profile]() -> const FCalProgress& { return Profile.Progress(); };
			const auto Hit = [&Player](bool bNow) { Player.Hunt->LastHitTime = bNow ? Player.GetWorld()->GetTimeSeconds() : -100.f; };
			const auto Tile = [this, Saved](const FGuid& Id) { return TileOf(Saved(), Id); };
			const auto Right = [this, &PC, Tile](const FGuid& Id) { return PointAtTile(PC, Tile(Id), EKeys::RightMouseButton); };
			const auto Left = [this, &PC, Tile](const FGuid& Id) { return PointAtTile(PC, Tile(Id), EKeys::LeftMouseButton); };
			const auto Twice = [this, &PC, Tile](const FGuid& Id) { return DoubleClickTile(PC, Tile(Id)); };
			// Every act remembers what was saved before it.
			const auto With = [this, Saved](TFunction<bool()> Do) { return [this, Saved, Do = MoveTemp(Do)]() { Before = Saved(); return Do(); }; };
			const auto Worn = [this, Saved](const FGuid& Id, bool bWant) -> FWhy
			{
				if (Saved().Revision <= Before.Revision) return TEXT("nothing was saved");
				return IsWorn(Saved(), Id) == bWant ? FWhy() : FWhy(bWant ? TEXT("the piece is not worn") : TEXT("the piece is still worn"));
			};
			const auto Unchanged = [this, Saved]() -> FWhy
			{
				return Saved().Revision == Before.Revision && Kept(Saved()) == Kept(Before) ? FWhy() : FWhy(TEXT("the save changed when it must not"));
			};
			const auto Refused = [&PC, Unchanged](const TCHAR* Words) -> FWhy
			{
				const FWhy Why = Unchanged();
				if (!Why.IsEmpty()) return Why;
				return SheetSays(PC, Words) ? FWhy() : FString::Printf(TEXT("the sheet does not say \"%s\""), Words);
			};

			TArray<FGearAct> Acts;
			if (bGearReload)
			{
				Acts.Add({ TEXT("open the sheet"), [this, &PC] { TapKey(PC, EKeys::I); return true; }, [&PC]() -> FWhy { return PC.IsProfileOpen() ? FWhy() : FWhy(TEXT("the sheet did not open")); } });
				Acts.Add({ TEXT("read the save back"), [] { return true; }, [this, Saved]() -> FWhy
				{
					FString Wanted;
					if (!FFileHelper::LoadFileToString(Wanted, *(ShotsDir / TEXT("gear_saved.txt")))) return TEXT("no record from the first launch");
					Wanted.ReplaceInline(TEXT("\r"), TEXT(""));
					if (Wanted != Kept(Saved())) return FString::Printf(TEXT("the save differs after the restart:\n%s"), *Kept(Saved()));
					return FWhy();
				}, TEXT("gear_reloaded.png") });
				return Acts;
			}

			// Three Bull claims give shards, salvage and rolled finds the honest way, through the same award a fight pays.
			for (const TCHAR* const Claim : { TEXT("wardrobecheck:bull:1"), TEXT("wardrobecheck:bull:2"), TEXT("wardrobecheck:bull:3") })
			{
				Acts.Add({ TEXT("claim a Bull reward"), With([&Profile, Claim] { return Profile.ServerAward(Claim, TEXT("bellow_bull"), 3, [](bool) {}); }),
					[this, Saved]() -> FWhy { return Saved().Revision > Before.Revision && Saved().Shards > Before.Shards ? FWhy() : FWhy(TEXT("the reward was not saved")); } });
			}
			Acts.Add({ TEXT("open the sheet"), With([this, &PC, Saved]
			{
				for (const FCalItemRow& Row : Saved().Items)
				{
					if (Row.Kind == ECalItem::ReedCrown && Row.ItemLevel == 0) Crown = Row.Id;
					if (Row.Kind == ECalItem::CopperGuards && Row.ItemLevel == 0) Guards = Row.Id;
					if (Row.Kind == ECalItem::ArcSpear && Row.Equipped != ECalSlot::None) Spear = Row.Id;
				}
				TapKey(PC, EKeys::I);
				return Crown.IsValid() && Guards.IsValid() && Spear.IsValid();
			}), [&PC]() -> FWhy { return PC.IsProfileOpen() ? FWhy() : FWhy(TEXT("the sheet did not open")); } });

			// ---- wearing and taking off
			Acts.Add({ TEXT("one click only tries a piece on"), With([this, Left] { return Left(Crown); }), Unchanged });
			Acts.Add({ TEXT("right-click wears"), With([this, Right] { return Right(Crown); }), [this, Worn] { return Worn(Crown, true); } });
			Acts.Add({ TEXT("right-click takes off"), With([this, Right] { return Right(Crown); }), [this, Worn] { return Worn(Crown, false); } });
			Acts.Add({ TEXT("double-click wears"), With([this, Twice] { return Twice(Crown); }), [this, Worn] { return Worn(Crown, true); } });
			Acts.Add({ TEXT("double-click takes off"), With([this, Twice] { return Twice(Crown); }), [this, Worn] { return Worn(Crown, false); } });
			Acts.Add({ TEXT("double-click wears gloves"), With([this, Twice] { return Twice(Guards); }), [this, Worn] { return Worn(Guards, true); } });
			// A weapon never comes off. Its tile leads to the armory instead.
			Acts.Add({ TEXT("a worn weapon stays"), With([this, Twice] { return Twice(Spear); }), [this, &PC, Unchanged]() -> FWhy
			{
				const FWhy Why = Unchanged();
				return !Why.IsEmpty() ? Why : TileShows(PC, 0) ? FWhy(TEXT("the armory did not open")) : FWhy();
			}, TEXT("gear_weapon_armory.png") });
			Acts.Add({ TEXT("back to the gear page"), With([this, &PC] { TapKey(PC, EKeys::I); return true; }), [&PC]() -> FWhy { return TileShows(PC, 0) ? FWhy() : FWhy(TEXT("the gear page did not return")); } });

			// ---- refusals. A hit a moment ago counts as a fight
			Acts.Add({ TEXT("no dressing in a fight, right-click"), With([this, Right, Hit] { Hit(true); return Right(Crown); }), [Refused] { return Refused(TEXT("during combat")); }, TEXT("gear_refused_combat.png") });
			Acts.Add({ TEXT("no dressing in a fight, double-click"), With([this, Twice, Hit] { Hit(true); return Twice(Crown); }), [Refused] { return Refused(TEXT("during combat")); } });
			Acts.Add({ TEXT("no undressing in a fight"), With([this, Twice, Hit] { Hit(true); return Twice(Guards); }), [Refused] { return Refused(TEXT("during combat")); } });
			// A newer answer must not hide behind the older one.
			Acts.Add({ TEXT("the next refusal replaces the last"), With([this, &PC, Left, Hit] { Hit(false); if (!Left(Guards)) return false; TapKey(PC, EKeys::U); return true; }),
				[Refused] { return Refused(TEXT("No socketed coils")); } });
			Acts.Add({ TEXT("out of the fight she dresses"), With([this, Right] { return Right(Crown); }), [this, &PC, Worn]() -> FWhy
			{
				const FWhy Why = Worn(Crown, true);
				return !Why.IsEmpty() ? Why : SheetSays(PC, TEXT("during combat")) ? FWhy(TEXT("the old refusal is still shown")) : FWhy();
			} });
			// A level the Seeker lacks and a full pack are both turned down before anything is sent. Shown, never saved.
			Acts.Add({ TEXT("show a piece of level 14"), With([this, &Profile]
			{
				FCalItemRow Row;
				Row.Id = FGuid(0xCA1, 0, 1, 1);
				Row.Kind = ECalItem::HoundMantle;
				Row.ItemLevel = 14;
				Row.Quality = ECalRarity::Epic;
				FCalProgress& Shown = ShownProgress(Profile);
				Shown.Items.Add(Row);
				++Shown.Revision;
				return true;
			}), [] { return FWhy(); } });
			Acts.Add({ TEXT("too young for it"), [this, &PC, Tile, Saved] { const FGuid Id(0xCA1, 0, 1, 1); return PointAtTile(PC, Tile(Id), EKeys::RightMouseButton); }, [this, &PC, Saved]() -> FWhy
			{
				if (IsWorn(Saved(), FGuid(0xCA1, 0, 1, 1))) return TEXT("a piece of too high a level was worn");
				return SheetSays(PC, TEXT("requires level")) ? FWhy() : FWhy(TEXT("the sheet does not say which level it takes"));
			}, TEXT("gear_refused_level.png") });
			Acts.Add({ TEXT("fill the pack"), [this, &Profile]
			{
				FCalProgress& Shown = ShownProgress(Profile);
				Shown = Before;
				for (int32 I = 0; CalyxGear::BagCount(Shown) < CalyxGear::BagSize; ++I)
				{
					FCalItemRow Row;
					Row.Id = FGuid(0xCA1, 0, 2, I);
					Row.Kind = ECalItem::ReedCharm;
					Shown.Items.Add(Row);
				}
				Shown.Revision += 2;
				return true;
			}, [] { return FWhy(); } });
			const auto Full = [this, &PC, Saved]() -> FWhy
			{
				if (!IsWorn(Saved(), Guards)) return TEXT("the piece came off into a full pack");
				return SheetSays(PC, TEXT("Inventory is full")) ? FWhy() : FWhy(TEXT("the sheet does not say the pack is full"));
			};
			Acts.Add({ TEXT("full pack, right-click"), [this, Right] { return Right(Guards); }, Full, TEXT("gear_refused_full.png") });
			Acts.Add({ TEXT("full pack, double-click"), [this, Twice] { return Twice(Guards); }, Full });
			Acts.Add({ TEXT("the real pack again"), [this, &Profile] { FCalProgress& Shown = ShownProgress(Profile); Shown = Before; return true; }, [] { return FWhy(); } });

			// ---- the forge
			Acts.Add({ TEXT("walk to the forge"), [this, &PC] { TapKey(PC, EKeys::Escape); return true; }, [this, &PC, &Player, &Profile]() -> FWhy
			{
				if (PC.IsProfileOpen()) return TEXT("the sheet did not close");
				const double Half = Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				for (const FVector& Aside : { FVector::ZeroVector, FVector(150, 0, 0), FVector(-150, 0, 0), FVector(0, 150, 0), FVector(0, -150, 0) })
				{
					if (Player.TeleportTo(SunreachForgePosition() + Aside + FVector(0, 0, Half + 4.), Player.GetActorRotation(), false, false) && Profile.AtForge()) return FWhy();
				}
				return TEXT("no room to stand at the forge");
			} });
			Acts.Add({ TEXT("open the sheet at the forge"), [this, &PC, Saved]
			{
				Tempered = Crown;
				for (const FCalItemRow& Row : Saved().Items)
				{
					// A rolled find, so that there are bonus stats to replace.
					if (Row.Affixes.Num() > 0 && Row.Id != Tempered) { Retuned = Row.Id; break; }
				}
				TapKey(PC, EKeys::I);
				return Retuned.IsValid();
			}, [&PC]() -> FWhy { return PC.IsProfileOpen() ? FWhy() : FWhy(TEXT("the sheet did not open")); } });
			Acts.Add({ TEXT("temper"), With([this, &PC, Left] { if (!Left(Tempered)) return false; TapKey(PC, EKeys::T); return true; }), [this, Saved]() -> FWhy
			{
				const FCalItemRow* Was = CalyxGear::Find(Before, Tempered);
				const FCalItemRow* Is = CalyxGear::Find(Saved(), Tempered);
				if (!Was || !Is || Saved().Revision <= Before.Revision) return TEXT("the temper was not saved");
				const CalyxGear::FPrice Price = CalyxGear::TemperPrice(*Was);
				if (CalyxGear::ItemLevel(*Is) != CalyxGear::TemperStep(*Was).Level) return TEXT("the item level is not the one shown before paying");
				if (CalyxGear::Armor(*Is) + CalyxGear::Power(*Is) <= CalyxGear::Armor(*Was) + CalyxGear::Power(*Was)) return TEXT("the temper improved nothing");
				if (Saved().Shards != Before.Shards - Price.Shards || Saved().Salvage != Before.Salvage - Price.Salvage) return TEXT("the price paid differs from the price shown");
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gear_tempered level=%d->%d shards=%d salvage=%d"), CalyxGear::ItemLevel(*Was), CalyxGear::ItemLevel(*Is), Price.Shards, Price.Salvage);
				return FWhy();
			}, TEXT("gear_tempered.png") });
			Acts.Add({ TEXT("ask to retune"), With([this, &PC, Left] { if (!Left(Retuned)) return false; TapKey(PC, EKeys::G); return true; }), [&PC, Refused] { return Refused(TEXT("Retune it")); }, TEXT("gear_retune_ask.png") });
			Acts.Add({ TEXT("retune"), With([this, &PC] { TapKey(PC, EKeys::Enter); return true; }), [this, Saved]() -> FWhy
			{
				const FCalItemRow* Was = CalyxGear::Find(Before, Retuned);
				const FCalItemRow* Is = CalyxGear::Find(Saved(), Retuned);
				if (!Was || !Is || Saved().Revision <= Before.Revision) return TEXT("the retune was not saved");
				const CalyxGear::FPrice Price = CalyxGear::RetunePrice(*Was);
				if (Saved().Shards != Before.Shards - Price.Shards || Saved().Salvage != Before.Salvage - Price.Salvage) return TEXT("the price paid differs from the price shown");
				if (Is->Pending.Num() != Was->Affixes.Num() || Is->Affixes != Was->Affixes || Is->ItemLevel != Was->ItemLevel || Is->Quality != Was->Quality) return TEXT("the retune changed more than what it offers");
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gear_retuned shards=%d salvage=%d"), Price.Shards, Price.Salvage);
				return FWhy();
			}, TEXT("gear_retune_choice.png") });
			Acts.Add({ TEXT("take the new stats"), With([this, &PC] { TapKey(PC, EKeys::Two); return true; }), [this, Saved]() -> FWhy
			{
				const FCalItemRow* Was = CalyxGear::Find(Before, Retuned);
				const FCalItemRow* Is = CalyxGear::Find(Saved(), Retuned);
				if (!Was || !Is || Saved().Revision <= Before.Revision) return TEXT("the choice was not saved");
				if (Is->Affixes != Was->Pending || Is->Pending.Num() > 0) return TEXT("the piece does not have the stats that were offered");
				if (Saved().Shards != Before.Shards || Saved().Salvage != Before.Salvage) return TEXT("the choice cost something");
				if (!FFileHelper::SaveStringToFile(Kept(Saved()), *(ShotsDir / TEXT("gear_saved.txt")))) return TEXT("could not write the record");
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gear_retune_chosen"));
				return FWhy();
			}, TEXT("gear_retuned.png") });
			return Acts;
		}

		// One act, half a second to settle, its check, and a picture where one helps.
		void TickGearRun(ACalyxController& PC, ACalyxCharacter& Player, UCalyxProfileComponent& Profile, double Now)
		{
			if (GearAt == 0 && !bActed)
			{
				// A saved Seeker waits on the "Ready to set out" screen.
				if (Profile.Step() == ECalProfileStep::Ready && !Profile.Busy() && Now - ActedAt > 2.0)
				{
					TapKey(PC, EKeys::Enter);
					ActedAt = Now;
				}
				if (Profile.Step() != ECalProfileStep::Playing || Profile.Busy() || PC.IsProfileOpen())
				{
					if (Now - StageEnteredAt > 12.0)
					{
						Finish(&PC, false, FString::Printf(TEXT("the saved Seeker did not return: step=%d busy=%d sheet=%d notice='%s'"),
							int32(Profile.Step()), Profile.Busy() ? 1 : 0, PC.IsProfileOpen() ? 1 : 0, *Profile.Notice()));
					}
					return;
				}
				if (Now - StageEnteredAt < 1.5) return; // the world settles round a returning Seeker
			}
			const TArray<FGearAct> Acts = GearActs(PC, Player, Profile);
			const FGearAct& Step = Acts[GearAt];
			if (!bActed)
			{
				if (!Step.Do())
				{
					Finish(&PC, false, FString::Printf(TEXT("could not %s"), Step.Name));
					return;
				}
				bActed = true;
				ActedAt = StageEnteredAt = Now;
				return;
			}
			if (Profile.Busy() || Now - ActedAt < 0.6) return;
			if (!bChecked)
			{
				const FString Why = Step.Check();
				if (!Why.IsEmpty())
				{
					Finish(&PC, false, FString::Printf(TEXT("%s: %s"), Step.Name, *Why));
					return;
				}
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK gear ok: %s"), Step.Name);
				bChecked = true;
			}
			if (Step.Shot && !StepCapture(PC, Step.Shot, Step.Shot, EStage::GearRun, Now)) return;
			bActed = bChecked = false;
			EnterStage(EStage::GearRun, Now);
			if (++GearAt < Acts.Num()) return;
			UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE %s"), bGearReload ? TEXT("gear_reload_complete") : TEXT("gear_run_complete"));
			EnterStage(EStage::Complete, Now);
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

		// Reposition the offscreen viewport on both halves of the click. Slate can send
		// a synthetic mouse move between frames. Never move the desktop cursor.
		bool PointAtMeadow(ACalyxController& PC)
		{
			UGameViewportClient* Client = PC.GetWorld()->GetGameViewport();
			FSceneViewport* Scene = Client ? Client->GetGameViewport() : nullptr;
			if (!Scene) return false;
			const FVector2D Size(Scene->GetSizeXY());
			const FGeometry Geometry = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
			const FVector2D Point = Size * FVector2D(.235, .585);
			const TSet<FKey> Buttons;
			const FPointerEvent Move(0, Point, Point, Buttons, EKeys::Invalid, 0.f, FModifierKeysState());
			Scene->OnMouseMove(Geometry, Move);
			float X = 0.f, Y = 0.f;
			const bool bMoved = PC.GetMousePosition(X, Y);
			return bMoved && FVector2D(X, Y).Equals(Point, 1.1);
		}

		static TSharedPtr<SWidget> FindTagged(const TSharedRef<SWidget>& From, FName Tag)
		{
			if (From->GetTag() == Tag) return From;
			FChildren* Children = From->GetAllChildren();
			for (int32 i = 0; Children && i < Children->Num(); ++i)
			{
				if (TSharedPtr<SWidget> Found = FindTagged(Children->GetChildAt(i), Tag)) return Found;
			}
			return nullptr;
		}

		// A real pointer path through Slate. Offscreen runs own a cursor of their own, so the desktop's never moves.
		bool PointAtTile(const ACalyxController& PC, int32 Index, const FKey& Click = EKeys::Invalid)
		{
			UGameViewportClient* Client = PC.GetWorld()->GetGameViewport();
			const TSharedPtr<SWindow> Window = Client ? Client->GetWindow() : nullptr;
			const TSharedPtr<SWidget> Tile = Window ? FindTagged(Window.ToSharedRef(), FName(TEXT("SheetTile"), Index + 1)) : nullptr;
			if (!Tile) return false;
			FSlateApplication& App = FSlateApplication::Get();
			const FVector2D At(Tile->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
			App.SetCursorPos(At);
			App.ProcessMouseMoveEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>(), EKeys::Invalid, 0.f, FModifierKeysState()));
			if (Click.IsValid())
			{
				App.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>{ Click }, Click, 0.f, FModifierKeysState()));
				App.ProcessMouseButtonUpEvent(FPointerEvent(FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>(), Click, 0.f, FModifierKeysState()));
			}
			return Tile->IsHovered();
		}

		static FCalProgress& ShownProgress(UCalyxProfileComponent& Profile)
		{
			const FStructProperty* Found = FindFProperty<FStructProperty>(UCalyxProfileComponent::StaticClass(), TEXT("State"));
			check(Found && Found->Struct == FCalProgress::StaticStruct());
			return *Found->ContainerPtrToValuePtr<FCalProgress>(&Profile);
		}

		// Finds of every quality on this screen only. Nothing here is saved, and the real progress returns before the sheet closes.
		static FCalProgress RolledFinds(const FCalProgress& From)
		{
			FCalProgress Out = From;
			Out.XP = CalyxGear::LevelXP(6) + 900;
			Out.Shards = 148;
			Out.Salvage = 63;
			Out.Revision += 1000;
			Out.Items.Reset();
			auto Add = [&Out](ECalItem Kind, int32 Level, ECalRarity Quality, ECalSlot Slot, TArray<FCalAffix> Affixes = {}, TArray<ECalItem> Coils = {}, int32 Quantity = 1)
			{
				FCalItemRow& Row = Out.Items.AddDefaulted_GetRef();
				Row.Id = FGuid(0xCA1, 0, 0, Out.Items.Num());
				Row.Kind = Kind;
				Row.ItemLevel = uint8(Level);
				Row.Quality = Quality;
				Row.Equipped = Slot;
				Row.Affixes = MoveTemp(Affixes);
				Row.Coils = MoveTemp(Coils);
				Row.Quantity = Quantity;
			};
			using enum ECalItem;
			using Bonus = ECalAffix;
			constexpr ECalRarity Common = ECalRarity::Common, Uncommon = ECalRarity::Uncommon, Rare = ECalRarity::Rare, Epic = ECalRarity::Epic;
			constexpr ECalSlot Bag = ECalSlot::None;
			Add(ArcSpear, 6, Rare, ECalSlot::Primary, { { Bonus::Might, 2 }, { Bonus::Focus, 45 } }, { FocusCoil });
			Add(HunterBow, 0, Common, ECalSlot::Secondary);
			Add(ReedCrown, 5, Uncommon, ECalSlot::Head, { { Bonus::Vigor, 30 } });
			Add(FoundryCuirass, 7, Epic, ECalSlot::Chest, { { Bonus::Guard, 4 }, { Bonus::Tearing, 50 }, { Bonus::Mending, 40 } }, { TearCoil });
			Add(CopperGuards, 0, Common, ECalSlot::Gloves);
			Add(HoundMantle, 6, Rare, ECalSlot::Back, { { Bonus::Haste, 20 }, { Bonus::Guard, 2 } });
			Add(BullGauntlets, 8, Epic, Bag, { { Bonus::Might, 3 }, { Bonus::Tearing, 60 }, { Bonus::Haste, 25 } });
			Add(ForgeVisor, 7, Rare, Bag, { { Bonus::Guard, 3 }, { Bonus::Focus, 35 } });
			Add(WeaverCoat, 6, Uncommon, Bag, { { Bonus::Mending, 45 } });
			Add(FurnaceGreaves, 6, Uncommon, Bag, { { Bonus::Guard, 2 } });
			Add(ReedGaiters, 4, Common, Bag);
			Add(ArcSpear, 8, Epic, Bag, { { Bonus::Might, 4 }, { Bonus::Focus, 60 }, { Bonus::Frost, 50 } });
			Add(HoundMantle, 14, Epic, Bag, { { Bonus::Haste, 40 }, { Bonus::Guard, 5 }, { Bonus::Vigor, 60 } });
			Add(ReedCharm, 5, Uncommon, Bag, { { Bonus::Vigor, 35 } });
			Add(ShockMaul, 7, Rare, Bag, { { Bonus::Might, 3 }, { Bonus::Tearing, 45 } });
			Add(MenderStaff, 5, Uncommon, Bag, { { Bonus::Mending, 50 } });
			Add(FrostCoil, 0, Common, Bag);
			Add(MendingCoil, 0, Common, Bag);
			Add(HealingSalve, 0, Common, Bag, {}, {}, 4);
			Add(Sunleaf, 0, Common, Bag, {}, {}, 11);
			return Out;
		}

		// One act per step, then half a second to settle, then its picture.
		void TickGearPage(ACalyxController& PC, ACalyxCharacter& Player, UCalyxProfileComponent& Profile, double Now)
		{
			auto Hover = [&](int32 Tile) { return PointAtTile(PC, Tile); };
			auto Act = [&](int32 Step) -> bool
			{
				switch (Step)
				{
				case 0: // scrap a real starter piece, saved like any other change
					GearBefore = Profile.Progress();
					if (!PointAtTile(PC, 7, EKeys::LeftMouseButton)) return false;
					TapKey(PC, EKeys::X);
					return true;
				case 1:
					TapKey(PC, EKeys::Enter);
					return true;
				case 2:
				{
					const FCalProgress& Saved = Profile.Progress();
					if (Saved.Revision <= GearBefore.Revision || Saved.Items.Num() != GearBefore.Items.Num() - 1)
					{
						Finish(&PC, false, FString::Printf(TEXT("scrap was not saved: rev=%d->%d items=%d->%d"), int32(GearBefore.Revision), int32(Saved.Revision), GearBefore.Items.Num(), Saved.Items.Num()));
						return true;
					}
					UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gear_scrap_saved rev=%d->%d items=%d->%d"), int32(GearBefore.Revision), int32(Saved.Revision), GearBefore.Items.Num(), Saved.Items.Num());
				}
					GearBefore = Profile.Progress();
					GearPlace = Player.GetActorTransform();
					ShownProgress(Profile) = RolledFinds(GearBefore);
					return true;
				case 3: return PointAtTile(PC, 7, EKeys::LeftMouseButton);  // try on the epic gauntlets
				case 4: return Hover(8);                                    // the rare visor beside the worn crown
				case 5: return Hover(13);                                   // a mantle she is too young for
				case 6: return Hover(3);                                    // the worn cuirass
				case 7:
					if (!PointAtTile(PC, 12, EKeys::LeftMouseButton)) return false;
					TapKey(PC, EKeys::X);
					return true;
				case 8:
					TapKey(PC, EKeys::Escape); // answers the question, not the sheet
					return true;
				case 9:
				{
					const double Half = Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
					for (const FVector& Aside : { FVector::ZeroVector, FVector(150, 0, 0), FVector(-150, 0, 0), FVector(0, 150, 0), FVector(0, -150, 0) })
					{
						if (Player.TeleportTo(SunreachForgePosition() + Aside + FVector(0, 0, Half + 4.), GearPlace.Rotator(), false, false) && Profile.AtForge()) break;
					}
					return PointAtTile(PC, 3, EKeys::LeftMouseButton);
				}
				case 10:
					TapKey(PC, EKeys::U);
					return true;
				case 12: // the worn crown, whose price she can pay
					if (!PointAtTile(PC, 2, EKeys::LeftMouseButton)) return false;
					TapKey(PC, EKeys::G);
					return true;
				default:
					TapKey(PC, EKeys::Escape);
					return true;
				}
			};
			static const TCHAR* const Files[] = { nullptr, nullptr, TEXT("gear_finds"), TEXT("gear_trying"), TEXT("gear_compare"), TEXT("gear_locked"), TEXT("gear_worn"),
				TEXT("gear_scrap"), nullptr, TEXT("gear_forge"), TEXT("gear_sockets"), nullptr, TEXT("gear_retune"), nullptr };
			if (GearStep >= UE_ARRAY_COUNT(Files))
			{
				ShownProgress(Profile) = GearBefore;
				Player.SetActorTransform(GearPlace, false, nullptr, ETeleportType::TeleportPhysics);
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE gear_page forge=%d"), GearStep);
				EnterStage(EStage::CloseSheetEscape, Now);
				return;
			}
			if (!PC.IsProfileOpen())
			{
				Finish(&PC, false, FString::Printf(TEXT("the sheet closed in gear step %d"), GearStep));
				return;
			}
			if (HoldElapsed == 0.0f)
			{
				if (!Act(GearStep))
				{
					Finish(&PC, false, FString::Printf(TEXT("no tile under the pointer in gear step %d"), GearStep));
					return;
				}
				HoldElapsed = 1.0f;
				return;
			}
			if (Now - StageEnteredAt < 0.7) return;
			if (!Files[GearStep])
			{
				++GearStep;
				EnterStage(EStage::GearPage, Now);
			}
			else if (StepCapture(PC, *FString::Printf(TEXT("%s.png"), Files[GearStep]), Files[GearStep], EStage::GearPage, Now)) ++GearStep;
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
				if (Key == EKeys::RightMouseButton && PC.Jobs && PC.Jobs->Current() == ECalJobView::Map) PointAtMeadow(PC);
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
				bGearRun = FParse::Param(FCommandLine::Get(), TEXT("CalyxGearRun"));
				bGearReload = FParse::Param(FCommandLine::Get(), TEXT("CalyxGearReload"));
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

			if (Now - RunStartedAt > GlobalTimeoutSec * (bGearRun ? 2.0 : 1.0))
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
				EnterStage(bGearReload ? EStage::GearRun : EStage::WaitCreateFocused, Now);
				return;

			case EStage::GearRun:
				TickGearRun(PC, *Player, *Profile, Now);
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
				if (LookStepIndex == 2 && FParse::Param(FCommandLine::Get(), TEXT("CalyxWardrobePortraits")))
				{
					// Reedwalker and Foundry exercise opposite ends of the skin-tone range.
					TapKey(PC, EKeys::V);
					EnterStage(EStage::PortraitTorso, Now);
					return;
				}
				if (LookStepIndex < UE_ARRAY_COUNT(Sequence))
				{
					TapKey(PC, Sequence[LookStepIndex++]);
					return;
				}
				// At a wall the preview turns the local mesh to finish the requested orbit.
				if (!PC.PlayerCameraManager || !Player->GetMesh()) return;
				PreTurnRelativeYaw = PC.PlayerCameraManager->GetCameraRotation().Yaw - Player->GetMesh()->GetComponentRotation().Yaw;
				EnterStage(EStage::CreateTurnHold, Now);
				return;
			}

			case EStage::PortraitTorso:
				if (!LensSettled(PC, Now)) return;
				StepCapture(PC, TEXT("portrait_torso.png"), TEXT("portrait_torso"), EStage::PortraitToFace, Now);
				return;
			case EStage::PortraitToFace:
				TapKey(PC, EKeys::V);
				EnterStage(EStage::PortraitFace, Now);
				return;
			case EStage::PortraitFace:
				if (!LensSettled(PC, Now)) return;
				if (!Player->FindComponentByTag<USpotLightComponent>(TEXT("Calyx.Portrait")))
					return Finish(&PC, false, TEXT("missing portrait light in Face"));
				StepCapture(PC, TEXT("portrait_face.png"), TEXT("portrait_face"), EStage::PortraitToFull, Now);
				return;
			case EStage::PortraitToFull:
				TapKey(PC, EKeys::V);
				EnterStage(EStage::PortraitFull, Now);
				return;
			case EStage::PortraitFull:
				if (!LensSettled(PC, Now) || Player->FindComponentByTag<USpotLightComponent>(TEXT("Calyx.Portrait"))) return;
				// Third preset step in the ordinary sequence. The next frame will take us to Foundry.
				TapKey(PC, EKeys::Right);
				++LookStepIndex;
				EnterStage(EStage::CreateStepLook, Now);
				return;

			case EStage::CreateTurnHold:
				if (HoldElapsed == 0.0f)
				{
					SetKeyHeld(PC, EKeys::D, true);
				}
				HoldElapsed += FMath::Clamp(Dt, 0.0f, 0.1f);
				if (HoldElapsed >= CreateTurnHoldSec)
				{
					SetKeyHeld(PC, EKeys::D, false);
					if (PC.PlayerCameraManager)
					{
						const double NewYaw = PC.PlayerCameraManager->GetCameraRotation().Yaw - Player->GetMesh()->GetComponentRotation().Yaw;
						const double TurnDelta = FMath::Abs(FRotator::NormalizeAxis(NewYaw - PreTurnRelativeYaw));
						if (TurnDelta < 8.0f)
						{
							Finish(&PC, false, FString::Printf(TEXT("Create stage D-turn did not rotate the preview (delta=%.2f deg)"), TurnDelta));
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
				if (Player->FindComponentByTag<USpotLightComponent>(TEXT("Calyx.Portrait")))
					return Finish(&PC, false, TEXT("portrait light leaked into the world"));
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
				EnterStage(bGearRun ? EStage::GearRun : FParse::Param(FCommandLine::Get(), TEXT("CalyxRoadJobs")) ? EStage::Road : EStage::SheetOpenWithC, Now);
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
				// Trying on ReedCrown moved the camera to her face. Wearing it ends the try-on, so the full view returns by itself.
				EnterStage(EStage::WaitFullZoomSettled, Now);
				return;

			case EStage::WaitFullZoomSettled:
				if (!LensSettled(PC, Now)) return;
				EnterStage(EStage::CaptureSheetEquipped, Now);
				return;

			case EStage::CaptureSheetEquipped:
				StepCapture(PC, TEXT("04_sheet_equipped.png"), TEXT("sheet_equipped_captured"),
					FPlatformMisc::GetEnvironmentVariable(TEXT("CALYX_WARDROBE_GEAR")) == TEXT("1") ? EStage::GearPage : EStage::CloseSheetEscape, Now);
				return;

			case EStage::GearPage:
				TickGearPage(PC, *Player, *Profile, Now);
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
				StepCapture(PC, TEXT("05_play.png"), TEXT("play_captured"),
					FParse::Param(FCommandLine::Get(), TEXT("CalyxWardrobeKits")) ? EStage::KitTravel : EStage::Complete, Now);
				return;

			// Only available in the isolated, standalone editor test. Move the fixture between the loom
			// and the clearing. The panel, commits, Q swaps and casts use normal player input.
			case EStage::KitTravel:
			{
				if (!Player->Combat || Player->Combat->IsSwapping() || Player->Combat->Action() != ECalAction::None || Profile->Busy()) return;
				if (Kit == 0)
				{
					FieldPlace = Player->GetActorLocation();
					FieldYaw = PC.GetControlRotation().Yaw;
				}
				const double Half = Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				if (!Player->TeleportTo(WeaverLoomPosition() + FVector(0, 0, Half + 2.), FRotator(0,-90,0), false, true))
				{
					Finish(&PC, false, TEXT("camp fixture could not move to the loom"));
					return;
				}
				Player->GetCharacterMovement()->StopMovementImmediately();
				PC.SetControlRotation(FRotator(-12,-90,0));
				EnterStage(EStage::KitOpen, Now);
				return;
			}
			case EStage::KitOpen:
				if (!Profile->AtCamp() || Profile->Busy() || Now - StageEnteredAt < .3) return;
				BeforeArmoryRotation = Player->GetMesh()->GetRelativeRotation();
				DraftRevision = Profile->Progress().Revision;
				TapKey(PC, EKeys::C);
				EnterStage(EStage::KitTab, Now);
				return;
			case EStage::KitTab:
				if (!PC.IsProfileOpen() || !PC.IsCursorFree()) return;
				TapKey(PC, EKeys::Tab);
				EnterStage(EStage::KitSlot, Now);
				return;
			case EStage::KitSlot:
				TapKey(PC, Kit == 0 ? EKeys::One : EKeys::Two);
				KitDown = Kit == 0 ? 2 : 1;
				EnterStage(EStage::KitSelect, Now);
				return;
			case EStage::KitSelect:
				TapKey(PC, EKeys::Down);
				if (--KitDown == 0) EnterStage(EStage::KitPreview, Now);
				return;
			case EStage::KitPreview:
			{
				const FCalOutfit* Draft = Profile->PreviewForDisplay();
				const ECalyxWeapon Target = KitWeapon();
				if (Profile->Progress().Revision != DraftRevision || CalyxGear::WeaponAt(Profile->Progress(), Kit != 0) == Target || Player->Weapon == Target)
				{
					Finish(&PC, false, TEXT("armory preview changed a saved slot or combat weapon"));
					return;
				}
				if (!Draft || (Kit == 0 ? Draft->Primary : Draft->Secondary) != Target) return;
				if (Player->PoseInput.Held != (Kit == 1 ? ECalyxWeapon::Maul : Target)) return;
				if (Kit == 0 && !bKitReverted)
				{
					TapKey(PC, EKeys::R);
					EnterStage(EStage::KitRevert, Now);
					return;
				}
				if (!LensSettled(PC, Now)) return;
				const TCHAR* File = Kit == 0 ? TEXT("06_maul_draft.png") : (Kit == 1 ? TEXT("07_pulse_draft.png") : TEXT("11_mender_draft.png"));
				StepCapture(PC, File, TEXT("kit_draft"), EStage::KitCommit, Now);
				return;
			}
			case EStage::KitRevert:
				if (Profile->PreviewForDisplay() || Player->PoseInput.Held != ECalyxWeapon::Spear) return;
				bKitReverted = true;
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE armory_reverted"));
				EnterStage(EStage::KitSlot, Now);
				return;
			case EStage::KitCommit:
				TapKey(PC, EKeys::Enter);
				EnterStage(EStage::KitSaved, Now);
				return;
			case EStage::KitSaved:
				if (Profile->Busy() || Profile->PreviewForDisplay() || Profile->Progress().Revision <= DraftRevision) return;
				if (CalyxGear::WeaponAt(Profile->Progress(), Kit != 0) != KitWeapon()
					|| Player->Weapon != (Kit == 1 ? ECalyxWeapon::Maul : KitWeapon())) return;
				UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE armory_commit kit=%d rev=%d"), Kit, Profile->Progress().Revision);
				TapKey(PC, EKeys::Escape);
				EnterStage(EStage::KitExit, Now);
				return;
			case EStage::KitExit:
				if (PC.IsProfileOpen() || PC.IsCursorFree()) return;
				if (!Player->GetMesh()->GetRelativeRotation().Equals(BeforeArmoryRotation, 0.01))
				{
					Finish(&PC, false, TEXT("preview rotation still applied after closing the armory"));
					return;
				}
				if (Kit == 0)
				{
					++Kit;
					EnterStage(EStage::KitOpen, Now);
					return;
				}
				if (!Player->TeleportTo(FieldPlace, FRotator(0,FieldYaw,0), false, true))
				{
					Finish(&PC, false, TEXT("could not return to clearing"));
					return;
				}
				PC.SetControlRotation(FRotator(Kit == 1 ? -13 : -25,FieldYaw,0));
				EnterStage(Kit == 1 ? EStage::KitCarry : EStage::KitCast, Now);
				return;
			case EStage::KitCarry:
				if (Now - StageEnteredAt < .8 || Player->Combat->StowedWeapon() != ECalyxWeapon::Pulse) return;
				StepCapture(PC, TEXT("08_carry.png"), TEXT("kit_carry"), EStage::KitCast, Now);
				return;
			case EStage::KitSwap:
				if (Player->Combat->Action() != ECalAction::None) return;
				TapKey(PC, EKeys::Q);
				PC.SetControlRotation(FRotator(-24,FieldYaw,0));
				EnterStage(EStage::KitCast, Now);
				return;
			case EStage::KitCast:
			{
				if (Now - StageEnteredAt < .8 || Player->Combat->IsSwapping() || Player->Weapon != CastWeapon() || Player->PoseInput.Held != CastWeapon()) return;
				FVector Light;
				if (!Player->Implements || !Player->Implements->GlowPoint(Light) || Light.ContainsNaN() || FVector::Dist(Light, Player->GetActorLocation()) > 330.) return;
				TapKey(PC, CastIndex == 0 ? EKeys::Two : EKeys::One);
				EnterStage(EStage::KitAction, Now);
				return;
			}
			case EStage::KitAction:
			{
				if (CastIndex == 0 && Player->Combat->Action() == ECalAction::Whirlwind && Player->Combat->ActionAge() > .46f)
					EnterStage(EStage::KitEffect, Now);
				if (CastIndex == 1 && Player->FireField.IsLit(Player->Combat->GetClockTime()))
					EnterStage(EStage::KitEffect, Now);
				if (CastIndex == 2 && Player->Support && Player->Support->CircleRemaining() > 0.f)
					EnterStage(EStage::KitEffect, Now);
				return;
			}
			case EStage::KitEffect:
			{
				if (CastIndex != 0 && Now - StageEnteredAt < .35) return;
				const TCHAR* File = CastIndex == 0 ? TEXT("09_whirlwind.png") : (CastIndex == 1 ? TEXT("10_blaze.png") : TEXT("12_circle.png"));
				const EStage Next = CastIndex == 0 ? EStage::KitSwap : (CastIndex == 1 ? EStage::KitTravel : EStage::Complete);
				if (StepCapture(PC, File, TEXT("kit_effect"), Next, Now))
				{
					if (CastIndex == 1) ++Kit;
					++CastIndex;
				}
				return;
			}

			// One optional desktop walkthrough. The only shortcuts are placing the isolated
			// character at each stop. All interactions, travel and saves use the normal UI.
			case EStage::Road:
			{
				if (!PC.Jobs || Profile->Busy() || Now - StageEnteredAt < .28) return;
				const FCalProgress& State = Profile->Progress();
				const FCalJobRun* Job = CalyxJobs::Run(State.Journal, 1);
				auto Next = [&]{ ++RoadStep; EnterStage(EStage::Road, Now); };
				auto Key = [&](const FKey& K){ TapKey(PC, K); Next(); };
				auto Shot = [&](const TCHAR* Name){
					if (StepCapture(PC, Name, Name, EStage::Road, Now)) ++RoadStep;
				};
				auto Stand = [&](FVector Feet, double Yaw, double Pitch = -8.){
					Feet.Z += Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.;
					if (!Player->TeleportTo(Feet, FRotator(0,Yaw,0), false, true))
						return Finish(&PC, false, TEXT("Cannot reach the job fixture"));
					Player->GetCharacterMovement()->StopMovementImmediately();
					PC.SetControlRotation(FRotator(Pitch,Yaw,0));
					Next();
				};
				auto Smith = [&]{ Stand(FVector(555,-2640,ReachTraversal::SurfaceZ(FVector2D(555,-2640))), -119); };
				auto Use = [&](ECalJobSite Site){
					if (CalyxJobUI::Context(*Player) == Site) Key(EKeys::F);
				};
				if (Now - StageEnteredAt > 9.)
					return Finish(&PC, false, FString::Printf(TEXT("job step=%d view=%d near=%d details=%s at=%s"),
						RoadStep, int32(PC.Jobs->Current()), int32(CalyxJobUI::Context(*Player)), *Profile->Notice(), *Player->GetActorLocation().ToString()));
				if (FParse::Param(FCommandLine::Get(), TEXT("CalyxWestVisit")))
				{
					// Start a fresh Seeker at the Lodge. Cross the old boundary on foot and
					// exercise both clues, the journal, travel and the save using game input.
					const FCalJobRun* Shift = CalyxJobs::Run(State.Journal, 6);
					auto At = [&](const FVector2D& P, double Yaw, double Pitch = -8.) {
						Stand(WestReach::Feet(P), Yaw, Pitch);
					};
					switch (RoadStep)
					{
					case 0:
						RoadXP = State.XP; RoadShards = State.Shards;
						Stand(CalyxJobWorld::At(ECalJobSite::Lodge, World), -119); break;
					case 1: Use(ECalJobSite::Lodge); break;
					case 2: if (PC.Jobs->Current() == ECalJobView::Giver && PC.Jobs->ChosenId() == 3) Key(EKeys::Down); break;
					case 3: if (PC.Jobs->ChosenId() == 6 && !Shift) Shot(TEXT("west_offer.png")); break;
					case 4: Key(EKeys::Enter); break;
					case 5: if (Shift && State.Journal.Pinned == 6 && !PC.IsJobsOpen()) Key(EKeys::M); break;
					case 6:
						if (PC.Jobs->Current() == ECalJobView::Map)
						{
							if (!PointAtMeadow(PC)) return Finish(&PC, false, TEXT("No cursor in map viewport"));
							Key(EKeys::RightMouseButton);
						}
						break;
					case 7:
						if (const TOptional<FVector2D>& Pin = PC.Jobs->Waypoint(); Pin.IsSet())
						{
							if (Pin->X > -7000. || Pin->Y <= 0. || State.Journal.Pinned != 6)
								return Finish(&PC, false, TEXT("Pin missed the west meadow or changed the tracked job"));
							Shot(TEXT("west_map.png"));
						}
						break; break;
					case 8: Key(EKeys::Escape); break;
					case 9: if (!PC.IsJobsOpen()) At(FVector2D(-3950, 1240), 163); break;
					case 10: SetKeyHeld(PC, EKeys::W, true); Next(); break;
					case 11:
						if (Player->GetActorLocation().X <= -5740.)
						{
							SetKeyHeld(PC, EKeys::W, false);
							UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE meadow_crossing %s"), *Player->GetActorLocation().ToString());
							Next();
						}
						break;
					case 12: if (Player->GetCharacterMovement()->IsMovingOnGround()) Shot(TEXT("west_meadow.png")); break;
					case 13: At(WestReach::LostCart + FVector2D(-36, -172), 78., -13.); break;
					case 14: if (CalyxJobUI::Context(*Player) == ECalJobSite::LostCart) Shot(TEXT("west_cart.png")); break;
					case 15: Use(ECalJobSite::LostCart); break;
					case 16: if (Shift && Shift->Counts.IsValidIndex(1) && Shift->Counts[0] == 1 && Shift->Counts[1] == 0)
						Key(EKeys::J); break;
					case 17: if (PC.Jobs->Current() == ECalJobView::Journal) Shot(TEXT("west_journal.png")); break;
					case 18: Key(EKeys::Escape); break;
					case 19: if (!PC.IsJobsOpen()) At(FVector2D(-9760, 0), -162., 3.); break;
					case 20: Shot(TEXT("west_road.png")); break;
					case 21: At(WestReach::Depot + FVector2D(151, 50), -163., -5.); break;
					case 22: if (CalyxJobUI::Context(*Player) == ECalJobSite::WestDepot) Shot(TEXT("west_depot.png")); break;
					case 23: Use(ECalJobSite::WestDepot); break;
					case 24: if (Shift && Shift->State == ECalJobState::Ready && Shift->Counts.IsValidIndex(1)
						&& Shift->Counts[0] == 1 && Shift->Counts[1] == 1) Shot(TEXT("west_board.png")); break;
					// Climb the fallen deck from its broken lip under movement physics.
					case 25: At(WestReach::Depot + FVector2D(-446., 107.).GetRotated(14.), -76., 7.); break;
					case 26: SetKeyHeld(PC, EKeys::W, true); Next(); break;
					case 27:
					{
						const FVector Here = Player->GetActorLocation();
						const double Floor = Here.Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
						if (Here.Y < -856. && Floor > WestReach::Feet(WestReach::Depot).Z + 222.)
						{
							SetKeyHeld(PC, EKeys::W, false);
							PC.SetControlRotation(FRotator(-15., 55., 0.));
							UE_LOG(LogCalyx, Display, TEXT("WARDROBECHECK MILESTONE climbed_span %s"), *Here.ToString());
							Next();
						}
						break;
					}
					case 28: if (Player->GetCharacterMovement()->IsMovingOnGround()) Shot(TEXT("west_span.png")); break;
					case 29:
					{
						const FCalGatherSpot* Scrap = SunreachGather::Find(12);
						if (!Scrap) return Finish(&PC, false, TEXT("Missing ridge salvage"));
						At(FVector2D(Scrap->Feet) + FVector2D(124., 42.), -149., -18.);
						break;
					}
					case 30: if (const auto* Spot = CalyxJobUI::GatherSpot(*Player); Spot && Spot->Id == 12) Key(EKeys::F); break;
					case 31: if (Profile->GatherSecondsLeft(12) > 0 && State.Salvage > 0)
						At(WestReach::Lookout + FVector2D(396, 409), -134., 6.); break;
					case 32: Shot(TEXT("west_ridge.png")); break;
					case 33: Key(EKeys::M); break;
					case 34:
						if (PC.Jobs->Current() == ECalJobView::Map && PC.Jobs->Waypoint().IsSet())
							Key(EKeys::Delete);
						break;
					case 35:
						if (PC.Jobs->Current() == ECalJobView::Map && !PC.Jobs->Waypoint().IsSet())
							Shot(TEXT("west_return.png"));
						break;
					case 36: Key(EKeys::Enter); break;
					case 37: if (!PC.IsJobsOpen() && FVector::Dist2D(Player->GetActorLocation(), CalyxJobWorld::At(ECalJobSite::Camp, World)) < 1000.)
						Stand(CalyxJobWorld::At(ECalJobSite::Lodge, World), -119); break;
					case 38: Use(ECalJobSite::Lodge); break;
					case 39: if (PC.Jobs->Current() == ECalJobView::Giver && PC.Jobs->ChosenId() == 6) Shot(TEXT("west_reward.png")); break;
					case 40: Key(EKeys::Enter); break;
					case 41: if (Shift && Shift->Completions == 1 && State.XP >= RoadXP + CalyxJobs::Find(6)->RewardXP && State.Shards == RoadShards + 20)
						StepCapture(PC, TEXT("west_lodge.png"), TEXT("west_complete"), EStage::Complete, Now); break;
					}
					return;
				}
				switch (RoadStep)
				{
				case 0: RoadXP = State.XP; RoadShards = State.Shards; RoadSalves = CalyxGear::ItemCount(State, ECalItem::HealingSalve); Shot(TEXT("road_start.png")); break;
				case 1: Smith(); break;
				case 2: Use(ECalJobSite::Mechanic); break;
				case 3: if (PC.Jobs->Current() == ECalJobView::Giver && !Job && Now - StageEnteredAt > 1.) Shot(TEXT("road_offer.png")); break;
				case 4: Key(EKeys::Enter); break;
				case 5: if (Job && State.Journal.Pinned == 1 && !PC.IsJobsOpen()) Key(EKeys::J); break;
				case 6: if (PC.Jobs->Current() == ECalJobView::Journal) Shot(TEXT("road_journal.png")); break;
				case 7: Key(EKeys::Escape); break;
				case 8:
				{
					const FTransform Cart = SampleRoadCart(World->GetGameState()->GetServerWorldTimeSeconds()).Cart;
					const FVector Side = Cart.TransformPosition(FVector(35, -185, 0));
					Stand(FVector(Side.X, Side.Y, ReachTraversal::SurfaceZ(FVector2D(Side))), Cart.Rotator().Yaw + 105., -11.);
					break;
				}
				case 9: Shot(TEXT("road_lamp.png")); break;
				case 10: Use(ECalJobSite::Cart); break;
				case 11: if (Job && Job->Counts.IsValidIndex(0) && Job->Counts[0] == 1)
					Stand(CalyxJobWorld::At(ECalJobSite::Relay, World) + FVector(0,-82,0), 94, -3); break;
				case 12: Shot(TEXT("road_ford.png")); break;
				case 13: Use(ECalJobSite::Relay); break;
				case 14: if (Job && Job->State == ECalJobState::Ready && Profile->RelayRestored()
					&& CalyxJobUI::KnowsRelay(State.Journal) && Now - StageEnteredAt > 5.6) Shot(TEXT("road_repair.png")); break;
				case 15: Key(EKeys::M); break;
				case 16: if (PC.Jobs->Current() == ECalJobView::Map) Shot(TEXT("road_map.png")); break;
				case 17: Key(EKeys::Enter); break;
				case 18: if (!PC.IsJobsOpen() && FVector::Dist2D(Player->GetActorLocation(), CalyxJobWorld::At(ECalJobSite::Camp, World)) < 1000.) Smith(); break;
				case 19: Use(ECalJobSite::Mechanic); break;
				case 20: if (PC.Jobs->Current() == ECalJobView::Giver && Now - StageEnteredAt > 1.) Shot(TEXT("road_reward.png")); break;
				case 21: Key(EKeys::Enter); break;
				case 22: if (Job && Job->Completions == 1 && PC.Jobs->ChosenId() == 2 && State.XP >= RoadXP + CalyxJobs::Find(1)->RewardXP && State.Shards == RoadShards + 20)
					Shot(TEXT("road_followup.png")); break;
				case 23: Key(EKeys::Escape); break;
				case 24: if (!PC.IsJobsOpen()) Stand(CalyxJobWorld::At(ECalJobSite::Lodge, World), -119); break;
				case 25: Use(ECalJobSite::Lodge); break;
				case 26:
				{
					const bool bContinue = FParse::Param(FCommandLine::Get(), TEXT("CalyxWorkshopVisit"));
					if (PC.Jobs->Current() == ECalJobView::Giver && PC.Jobs->ChosenId() == 3
						&& StepCapture(PC, TEXT("road_lodge.png"), TEXT("road_complete"), bContinue ? EStage::Road : EStage::Complete, Now))
						++RoadStep;
					break;
				}
				case 27: Key(EKeys::Escape); break;
				case 28: case 31: case 34:
				{
					const int32 Node = RoadStep == 28 ? 1 : RoadStep == 31 ? 2 : 6;
					const FCalGatherSpot* Spot = SunreachGather::Find(Node);
					if (!Spot) return Finish(&PC, false, TEXT("Missing gathering place"));
					// Approach from the side so the camera can see the plant over the shoulder.
					const FVector2D Where = FVector2D(Spot->Feet) + FVector2D(124., 58.);
					Stand(FVector(Where, ReachTraversal::SurfaceZ(Where)), -105., -17.);
					break;
				}
				case 29: if (CalyxJobUI::GatherSpot(*Player)) Shot(TEXT("workshop_leaf.png")); break;
				case 30: case 33: case 35: if (CalyxJobUI::GatherSpot(*Player)) Key(EKeys::F); break;
				case 32: if (CalyxJobUI::GatherSpot(*Player) && CalyxCraft::LeafCount(State) == 2 && State.ForagingXP == 50
					&& Profile->GatherSecondsLeft(1) > 0) Shot(TEXT("workshop_scrap.png")); break;
				case 36: if (State.Salvage == 2 && State.SalvagingXP == 100 && Profile->GatherSecondsLeft(2) > 0
					&& Profile->GatherSecondsLeft(6) > 0) Smith(); break;
				case 37: if (SunreachGather::AtForge(*Player)) Key(EKeys::B); break;
				case 38: if (PC.Jobs->Current() == ECalJobView::Workshop && PC.Jobs->RecipeId() == 1)
					Shot(TEXT("workshop_menu.png")); break;
				case 39: Key(EKeys::Enter); break;
				case 40: if (State.BrewingXP == 50 && CalyxCraft::LeafCount(State) == 0
					&& CalyxGear::ItemCount(State, ECalItem::HealingSalve) == RoadSalves + 1) Key(EKeys::Down); break;
				case 41: if (PC.Jobs->RecipeId() == 2) Key(EKeys::Enter); break;
				case 42: if (State.ForgingXP == 75 && State.Shards == RoadShards && State.Salvage == 0
					&& CalyxGear::Owns(State, ECalItem::TearCoil))
					StepCapture(PC, TEXT("workshop_made.png"), TEXT("workshop_complete"), EStage::Complete, Now); break;
				}
				return;
			}

			case EStage::Complete:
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
