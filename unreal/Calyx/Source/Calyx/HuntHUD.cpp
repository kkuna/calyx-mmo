#include "CalyxWorld.h"
#include "BellowBull.h"
#include "CalyxGuestSession.h"
#include "CalyxParty.h"
#include "CalyxRescue.h"
#include "CalyxSocial.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxCraft.h"
#include "CalyxElements.h"
#include "CalyxFitting.h"
#include "CalyxDesktop.h"
#include "CalyxDebugRegistry.h"
#include "CalyxJobPanel.h"
#include "CalyxJobs.h"
#include "CalyxJobWorld.h"
#include "CalyxMachineData.h"
#include "CalyxMachineLevels.h"
#include "CalyxProfileComponent.h"
#include "CalyxPopulationCheck.h"
#include "CalyxPreferences.h"
#include "CalyxSupportComponent.h"
#include "CalyxTrainingDummy.h"
#include "CalyxWeaponData.h"
#include "CalyxWeaponKind.h"
#include "HuntPlayerComponent.h"
#include "ReachMachine.h"
#include "ReachMachineRig.h"
#include "ReachTraversal.h"
#include "RelayLandmark.h"
#include "RoadCart.h"
#include "ScrapHound.h"
#include "SunreachCamp.h"
#include "SunreachGather.h"
#include "SunreachTown.h"
#include "WeaverWorkshop.h"
#include "WestReach.h"
#include "CanvasItem.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Canvas.h"
#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineFontServices.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "CalyxTypeface.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GlobalRenderResources.h"
#include "InputCoreTypes.h"

namespace CalyxHuntHUD
{
	// ------------------------------------------------------------------ palette (sRGB -> linear)

	static FLinearColor SRGB(uint8 R, uint8 G, uint8 B, float A = 1.f)
	{
		FLinearColor C = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
		C.A = A;
		return C;
	}

	static FLinearColor WithAlpha(const FLinearColor& C, float A)
	{
		return FLinearColor(C.R, C.G, C.B, C.A * A);
	}

	struct FPalette
	{
		// Earthy ivory inks (legible off-white tones for bright daylight & dark scrims)
		FLinearColor Ivory       = SRGB(245, 240, 229, 1.00f);
		FLinearColor IvorySoft   = SRGB(228, 221, 207, 0.94f);
		FLinearColor IvoryMuted  = SRGB(198, 191, 177, 0.80f);
		// Warm bark and charcoal behind fine type
		FLinearColor ScrimDark   = SRGB(26, 18, 18, 0.82f);
		FLinearColor ScrimSoft   = SRGB(35, 24, 21, 0.62f);
		FLinearColor ScrimVeil   = SRGB(32, 22, 18, 0.42f);
		FLinearColor Well        = SRGB(19, 14, 13, 0.88f);
		FLinearColor Shadow      = SRGB(13, 8, 6, 0.86f);
		FLinearColor Hairline    = SRGB(236, 228, 212, 0.24f);
		FLinearColor HairlineHi  = SRGB(236, 228, 212, 0.46f);
		// Verdigris teal (vitality, evade, equipped gear, ally tag, awakened ring)
		FLinearColor TealDeep    = SRGB(34, 114, 106, 1.00f);
		FLinearColor Teal        = SRGB(68, 172, 160, 1.00f);
		FLinearColor TealBright  = SRGB(148, 234, 222, 1.00f);
		FLinearColor TealTint    = SRGB(20, 56, 54, 0.72f);
		// Soft periwinkle-teal (quiet teammate crest inspired by valley palette)
		FLinearColor AllyCrest   = SRGB(146, 192, 228, 1.00f);
		// Burnished amber / copper-gold (relay beacons, loom, weakpoint, bow focus, claim)
		FLinearColor Copper      = SRGB(168, 98, 46, 1.00f);
		FLinearColor Amber       = SRGB(222, 168, 86, 1.00f);
		FLinearColor AmberBright = SRGB(248, 220, 148, 1.00f);
		FLinearColor AmberTint   = SRGB(64, 46, 22, 0.74f);
		// Terracotta ember (telegraph, danger, low vitality, burn)
		FLinearColor EmberDeep   = SRGB(152, 52, 38, 1.00f);
		FLinearColor Ember       = SRGB(220, 96, 70, 1.00f);
		FLinearColor EmberBright = SRGB(248, 158, 128, 1.00f);
		// Frost / Exposed ice-cyan
		FLinearColor Frost       = SRGB(125, 216, 247, 1.00f);
	};

	static const FPalette& Colors()
	{
		static const FPalette P;
		return P;
	}

	// Exact jaw weakpoint collider radius in AScrapHound (ScrapHound.cpp: JawCollider->InitSphereRadius(34.f))
	static constexpr float JawWeakpointRadiusCm = 34.f;
	static constexpr float WorkshopGuideNearDistCm = 1500.f;

	// ------------------------------------------------------------------ state (multiplayer / PIE safe)

	struct FDamagePop
	{
		int32 Amount = 0;
		bool bWeak = false;
		bool bJawBreak = false;
		bool bDot = false;
		bool bExposed = false;
		bool bEmpowered = false;
		bool bSecondary = false;
		bool bHeal = false;
		bool bEventBanner = false;
		bool bGlancing = false; // Cut down because the machine is above this Seeker
		FString EventLabel;
		FLinearColor EventColor = FLinearColor::White;
		float SpawnTime = -1000.f;
		FVector WorldAnchor = FVector::ZeroVector;
		float DriftX = 0.f;
	};

	struct FMachineTrack
	{
		bool bInit = false;
		uint32 LastEpoch = 0;
		uint32 LastHitSerial = 0;
		uint32 LastFuelBurstSerial = 0;
		uint8 PrevBrokenMask = 0;
		float ShownHp = -1.f;
		float GhostHp = -1.f;
		float GhostHold = 0.f;
		float LastSeenHitTime = -1000.f;
		float DeathTime = -1000.f;
		bool bWasDead = false;
		TArray<FDamagePop, TInlineAllocator<4>> EventPops;
	};

	struct FHoundTrack
	{
		float ShownHp = -1.f;
		float GhostHp = -1.f;
		float GhostHold = 0.f;
		float LastSeenHitTime = -1000.f;
		int32 PrevJawHp = -1;
		float JawBreakTime = -1000.f;
		float DeathTime = -1000.f;
		bool bWasDead = false;
		TArray<FDamagePop, TInlineAllocator<4>> EventPops;
	};

	struct FDummyTrack
	{
		bool bInit = false;
		uint32 LastEpoch = 0;
		uint32 LastSeenHitId = 0;
		float ShownHp = -1.f;
		float GhostHp = -1.f;
		float GhostHold = 0.f;
		float LastSeenHitTime = -1000.f;
	};

	struct FPostTrack
	{
		float LastSeenHitTime = -1000.f;
		float GhostHp = 100.f;
		float GhostHold = 0.f;
	};

	struct FBullTrack
	{
		bool bInit = false;
		uint32 LastEpoch = 0;
		uint32 LastHitSerial = 0;
		uint8 PrevBrokenMask = 0;
		float ShownHp = -1.f;
		float GhostHp = -1.f;
		float GhostHold = 0.f;
		float LastSeenHitTime = -1000.f;
		float DeathTime = -1000.f;
		bool bWasDead = false;
		uint32 SharedPopSeq = 0;
		TArray<FDamagePop, TInlineAllocator<8>> EventPops;
	};

	struct FRecentLocalBullHit
	{
		TWeakObjectPtr<const ABellowBull> Bull;
		int32 Amount = 0;
		float When = -1000.f;
	};

	/** Cached player-rebindable key labels refreshed only when FCalPreferences::Keys changes (zero per-frame allocs). */
	struct FHudKeyLabels
	{
		static constexpr int32 BindCount = static_cast<int32>(ECalBind::Count);
		bool bInit = false;
		FKey Keys[BindCount];
		FString Labels[BindCount];
		FString Move;
		FString SkillsRange;
		FString SheetBag;
		FString AttackAim;

		static const TCHAR* FallbackLabel(ECalBind Bind)
		{
			switch (Bind)
			{
			case ECalBind::Forward:   return TEXT("W");
			case ECalBind::Back:      return TEXT("S");
			case ECalBind::Left:      return TEXT("A");
			case ECalBind::Right:     return TEXT("D");
			case ECalBind::Walk:      return TEXT("X");
			case ECalBind::Sprint:    return TEXT("Shift");
			case ECalBind::Jump:      return TEXT("E");
			case ECalBind::Dodge:     return TEXT("Space");
			case ECalBind::Slide:     return TEXT("LCtrl");
			case ECalBind::Primary:   return TEXT("LMB");
			case ECalBind::Aim:       return TEXT("RMB");
			case ECalBind::Swap:      return TEXT("Q");
			case ECalBind::First:     return TEXT("1");
			case ECalBind::Second:    return TEXT("2");
			case ECalBind::Third:     return TEXT("3");
			case ECalBind::Fourth:    return TEXT("4");
			case ECalBind::Salve:     return TEXT("5");
			case ECalBind::Interact:  return TEXT("F");
			case ECalBind::Character: return TEXT("C");
			case ECalBind::Inventory: return TEXT("I");
			case ECalBind::Names:     return TEXT("H");
			case ECalBind::Journal:   return TEXT("J");
			case ECalBind::Map:       return TEXT("M");
			case ECalBind::Workshop:  return TEXT("B");
			default:                  return TEXT("?");
			}
		}

		void Sync(const FCalPreferences& Prefs)
		{
			bool bDirty = !bInit;
			if (!bDirty)
			{
				for (int32 I = 0; I < BindCount; ++I)
				{
					if (Keys[I] != Prefs.Keys[I])
					{
						bDirty = true;
						break;
					}
				}
			}
			if (!bDirty)
			{
				return;
			}
			bInit = true;
			for (int32 I = 0; I < BindCount; ++I)
			{
				Keys[I] = Prefs.Keys[I];
				FString L = Prefs.KeyLabel(static_cast<ECalBind>(I));
				if (L.IsEmpty())
				{
					L = FallbackLabel(static_cast<ECalBind>(I));
				}
				Labels[I] = MoveTemp(L);
			}

			const FString& W = Labels[static_cast<int32>(ECalBind::Forward)];
			const FString& A = Labels[static_cast<int32>(ECalBind::Left)];
			const FString& SKey = Labels[static_cast<int32>(ECalBind::Back)];
			const FString& D = Labels[static_cast<int32>(ECalBind::Right)];
			if (W.Len() == 1 && A.Len() == 1 && SKey.Len() == 1 && D.Len() == 1)
			{
				Move = W + A + SKey + D;
			}
			else
			{
				Move = FString::Printf(TEXT("%s/%s/%s/%s"), *W, *A, *SKey, *D);
			}

			const FString& K1 = Labels[static_cast<int32>(ECalBind::First)];
			const FString& K2 = Labels[static_cast<int32>(ECalBind::Second)];
			const FString& K3 = Labels[static_cast<int32>(ECalBind::Third)];
			const FString& K4 = Labels[static_cast<int32>(ECalBind::Fourth)];
			if (K1 == TEXT("1") && K2 == TEXT("2") && K3 == TEXT("3") && K4 == TEXT("4"))
			{
				SkillsRange = TEXT("1-4");
			}
			else
			{
				SkillsRange = FString::Printf(TEXT("%s/%s/%s/%s"), *K1, *K2, *K3, *K4);
			}

			SheetBag = FString::Printf(TEXT("%s/%s"),
				*Labels[static_cast<int32>(ECalBind::Character)],
				*Labels[static_cast<int32>(ECalBind::Inventory)]);
			AttackAim = FString::Printf(TEXT("%s/%s"),
				*Labels[static_cast<int32>(ECalBind::Primary)],
				*Labels[static_cast<int32>(ECalBind::Aim)]);
		}

		FStringView Get(ECalBind Bind) const
		{
			const int32 Idx = static_cast<int32>(Bind);
			if (bInit && Idx >= 0 && Idx < BindCount && !Labels[Idx].IsEmpty())
			{
				return FStringView(Labels[Idx]);
			}
			return FStringView(FallbackLabel(Bind));
		}

		FStringView Skill(int32 Slot) const
		{
			switch (Slot)
			{
			case 0: return Get(ECalBind::First);
			case 1: return Get(ECalBind::Second);
			case 2: return Get(ECalBind::Third);
			case 3: return Get(ECalBind::Fourth);
			default: return FStringView(TEXT("?"));
			}
		}
	};

	enum class ECombatLogKind : uint8
	{
		HitNormal = 0,
		HitWeak,
		HitDot,
		DamageTaken,
		HealOrRevive,
		BreakOrDefeat,
	};

	struct FCombatLogEntry
	{
		ECombatLogKind Kind = ECombatLogKind::HitNormal;
		float Time = -1000.f;
		TCHAR Text[80] = {};
		TCHAR Value[20] = {};
	};

	struct FHudState
	{
		static constexpr int32 CombatLogCapacity = 24;

		TWeakObjectPtr<UWorld> World;
		float LastTime = -1.f;
		float FirstDrawTime = -1.f;

		bool bPlayerInit = false;
		float PlayerShownHp = 100.f;
		float PlayerGhostHp = 100.f;
		float PlayerGhostHold = 0.f;
		int32 PrevPlayerHp = 100;
		float PlayerHurtTime = -1000.f;
		float LastLoggedPlayerHitTime = -1000.f;
		bool bPrevPlayerDowned = false;
		bool bPrevPlayerDead = false;

		float AimAlpha = 0.f;
		float DodgeAlpha = 0.f;
		float StaminaAlpha = 0.f;
		float CombatDockAlpha = 0.f;
		float FooterAlpha = 1.f;
		float HelpOverlayAlpha = 0.f;

		// Cached rebindable key labels & reusable frame triangle buffer (zero per-frame heap allocs)
		FHudKeyLabels Keys;
		TArray<FCanvasUVTri> ReusableTris;
		TArray<TWeakObjectPtr<const ACalyxCharacter>> CachedChars;
		float LastCharScanTime = -1000.f;

		// Bounded recent combat log ring buffer (fixed inline storage, zero heap allocs)
		FCombatLogEntry CombatLog[CombatLogCapacity];
		int32 CombatLogHead = 0;
		int32 CombatLogCount = 0;

		// Exact owner impact receipts from ACalyxCharacter::RecentImpacts() & support receipts from UCalyxSupportComponent::RecentReceipts()
		bool bImpactSerialInit = false;
		uint32 LastSeenImpactSerial = 0;
		bool bSupportSerialInit = false;
		uint32 LastSeenSupportSerial = 0;
		float LastSupportHealTime = -1000.f;
		uint32 LocalPopSerial = 0;
		TArray<FDamagePop, TInlineAllocator<16>> LocalPops;

		float HitConfirmTime = -1000.f;
		bool bHitConfirmWeak = false;

		// Trail wake feedback tracking
		bool bTrailInit = false;
		int32 PrevTrailAwakened = 0;
		float TrailWakeTime = -1000.f;

		// Hunt stage shimmer
		int32 LastHuntStage = -1;
		float HuntStageTime = -1000.f;

		// Nameplates toggle feedback ([H])
		bool bShowNamesInit = false;
		bool bPrevShowNames = true;
		float NamesToggleTime = -1000.f;

		// Per-ally smoothed visibility (for occlusion fade; strictly pruned every frame)
		TMap<TWeakObjectPtr<const ACalyxCharacter>, float> AllyAlphas;

		TMap<TWeakObjectPtr<const AScrapHound>, FHoundTrack> Hounds;
		TMap<TWeakObjectPtr<const AReachMachine>, FMachineTrack> Machines;
		TMap<TWeakObjectPtr<const ACalyxTrainingDummy>, FDummyTrack> Dummies;
		TMap<TWeakObjectPtr<const ACalyxPost>, FPostTrack> Posts;
		TMap<TWeakObjectPtr<const ABellowBull>, FBullTrack> Bulls;
		TArray<FRecentLocalBullHit, TInlineAllocator<6>> RecentLocalBullHits;

		void PushCombatLog(ECombatLogKind Kind, float When, const TCHAR* TextStr, const TCHAR* ValueStr)
		{
			FCombatLogEntry& Slot = CombatLog[CombatLogHead];
			Slot.Kind = Kind;
			Slot.Time = When;
			FCString::Strncpy(Slot.Text, TextStr ? TextStr : TEXT(""), UE_ARRAY_COUNT(Slot.Text));
			FCString::Strncpy(Slot.Value, ValueStr ? ValueStr : TEXT(""), UE_ARRAY_COUNT(Slot.Value));
			CombatLogHead = (CombatLogHead + 1) % CombatLogCapacity;
			if (CombatLogCount < CombatLogCapacity)
			{
				++CombatLogCount;
			}
		}

		void Reset(UWorld* InWorld, float Now)
		{
			*this = FHudState();
			World = InWorld;
			LastTime = Now;
			FirstDrawTime = Now;
		}
	};

	static TMap<TWeakObjectPtr<const ACalyxHUD>, FHudState>& StateRegistry()
	{
		static TMap<TWeakObjectPtr<const ACalyxHUD>, FHudState> Registry;
		return Registry;
	}

	static FHudState& AcquireState(const ACalyxHUD* Hud, UWorld* World, float Now, float& OutDt)
	{
		auto& Reg = StateRegistry();
		for (auto It = Reg.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}

		FHudState& State = Reg.FindOrAdd(TWeakObjectPtr<const ACalyxHUD>(Hud));
		if (State.World.Get() != World || State.LastTime < 0.f || Now < State.LastTime - 0.1f)
		{
			State.Reset(World, Now);
			OutDt = 0.016f;
		}
		else
		{
			OutDt = FMath::Clamp(Now - State.LastTime, 0.f, 0.1f);
			State.LastTime = Now;
			if (State.FirstDrawTime < 0.f)
			{
				State.FirstDrawTime = Now;
			}
		}

		for (auto It = State.Hounds.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = State.Machines.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = State.Dummies.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = State.Posts.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = State.Bulls.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = State.AllyAlphas.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		return State;
	}

	// ------------------------------------------------------------------ batched translucent geometry

	struct FTriBatch
	{
		TArray<FCanvasUVTri> Tris;

		explicit FTriBatch(int32 InitialReserve = 256)
		{
			if (InitialReserve > 0)
			{
				Tris.Reserve(InitialReserve);
			}
		}

		void SwapWith(TArray<FCanvasUVTri>& Backing)
		{
			Swap(Tris, Backing);
			Tris.Reset();
		}

		void AddTri(const FVector2D& A, const FVector2D& B, const FVector2D& C,
			const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC)
		{
			if (CA.A <= 0.001f && CB.A <= 0.001f && CC.A <= 0.001f)
			{
				return;
			}
			FCanvasUVTri T;
			T.V0_Pos = A; T.V0_UV = FVector2D::ZeroVector; T.V0_Color = CA;
			T.V1_Pos = B; T.V1_UV = FVector2D::ZeroVector; T.V1_Color = CB;
			T.V2_Pos = C; T.V2_UV = FVector2D::ZeroVector; T.V2_Color = CC;
			Tris.Add(T);
		}

		void AddTri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color)
		{
			AddTri(A, B, C, Color, Color, Color);
		}

		void AddQuad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D,
			const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC, const FLinearColor& CD)
		{
			AddTri(A, B, C, CA, CB, CC);
			AddTri(A, C, D, CA, CC, CD);
		}

		void AddQuad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, const FLinearColor& Color)
		{
			AddQuad(A, B, C, D, Color, Color, Color, Color);
		}

		void AddRect(float X, float Y, float W, float H, const FLinearColor& Color)
		{
			if (W <= 0.f || H <= 0.f || Color.A <= 0.001f)
			{
				return;
			}
			AddQuad(FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H), Color);
		}

		void AddRectGradH(float X, float Y, float W, float H, const FLinearColor& Left, const FLinearColor& Right)
		{
			if (W <= 0.f || H <= 0.f)
			{
				return;
			}
			AddQuad(FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H), Left, Right, Right, Left);
		}

		void AddRectGradV(float X, float Y, float W, float H, const FLinearColor& Top, const FLinearColor& Bottom)
		{
			if (W <= 0.f || H <= 0.f)
			{
				return;
			}
			AddQuad(FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H), Top, Top, Bottom, Bottom);
		}

		void AddStroke(const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color)
		{
			if (Color.A <= 0.001f || Thickness <= 0.05f)
			{
				return;
			}
			const FVector2D D = B - A;
			const double Len = D.Size();
			if (Len < 0.01)
			{
				return;
			}
			const FVector2D N(-D.Y / Len * (Thickness * 0.5), D.X / Len * (Thickness * 0.5));
			AddQuad(A + N, B + N, B - N, A - N, Color);
		}

		void AddBackedStroke(const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color, const FLinearColor& Back)
		{
			const FVector2D D = B - A;
			const double Len = D.Size();
			if (Len < 0.01)
			{
				return;
			}
			const FVector2D Dir = D / Len;
			const double Pad = FMath::Max(1.0, Thickness * 0.55);
			AddStroke(A - Dir * Pad, B + Dir * Pad, Thickness + static_cast<float>(Pad * 1.9), Back);
			AddStroke(A, B, Thickness, Color);
		}

		void AddPolyline(const FVector2D* Pts, int32 Count, bool bClosed, float Thickness, const FLinearColor& Color)
		{
			if (Count < 2 || Color.A <= 0.001f)
			{
				return;
			}
			const int32 Segs = bClosed ? Count : Count - 1;
			for (int32 I = 0; I < Segs; ++I)
			{
				AddStroke(Pts[I], Pts[(I + 1) % Count], Thickness, Color);
			}
		}

		void AddConvexPoly(const FVector2D* Pts, int32 Count, const FLinearColor& Color)
		{
			if (Count < 3 || Color.A <= 0.001f)
			{
				return;
			}
			for (int32 I = 1; I < Count - 1; ++I)
			{
				AddTri(Pts[0], Pts[I], Pts[I + 1], Color);
			}
		}

		/** Octagonal / diagonally chamfered Calyx panel with optional bevel border. */
		void AddChamferPanel(float X, float Y, float W, float H, float CutTL, float CutTR, float CutBR, float CutBL,
			const FLinearColor& FillLeft, const FLinearColor& FillRight, const FLinearColor& Border, float BorderThick = 1.f)
		{
			if (W <= 1.f || H <= 1.f)
			{
				return;
			}
			const float MaxC = FMath::Min(W, H) * 0.45f;
			CutTL = FMath::Clamp(CutTL, 0.f, MaxC);
			CutTR = FMath::Clamp(CutTR, 0.f, MaxC);
			CutBR = FMath::Clamp(CutBR, 0.f, MaxC);
			CutBL = FMath::Clamp(CutBL, 0.f, MaxC);

			const FVector2D Pts[8] = {
				FVector2D(X + CutTL, Y),
				FVector2D(X + W - CutTR, Y),
				FVector2D(X + W, Y + CutTR),
				FVector2D(X + W, Y + H - CutBR),
				FVector2D(X + W - CutBR, Y + H),
				FVector2D(X + CutBL, Y + H),
				FVector2D(X, Y + H - CutBL),
				FVector2D(X, Y + CutTL)
			};

			const FVector2D Center(X + W * 0.5, Y + H * 0.5);
			const FLinearColor CenterCol = FMath::Lerp(FillLeft, FillRight, 0.5f);
			for (int32 I = 0; I < 8; ++I)
			{
				const FVector2D& P0 = Pts[I];
				const FVector2D& P1 = Pts[(I + 1) % 8];
				const float T0 = FMath::Clamp(static_cast<float>((P0.X - X) / W), 0.f, 1.f);
				const float T1 = FMath::Clamp(static_cast<float>((P1.X - X) / W), 0.f, 1.f);
				AddTri(Center, P0, P1, CenterCol, FMath::Lerp(FillLeft, FillRight, T0), FMath::Lerp(FillLeft, FillRight, T1));
			}

			if (Border.A > 0.001f && BorderThick > 0.f)
			{
				AddPolyline(Pts, 8, true, BorderThick, Border);
			}
		}

		void AddDiamond(const FVector2D& C, float R, const FLinearColor& Fill)
		{
			if (R <= 0.1f || Fill.A <= 0.001f)
			{
				return;
			}
			const FVector2D Pts[4] = {
				C + FVector2D(0.0, -R),
				C + FVector2D(R, 0.0),
				C + FVector2D(0.0, R),
				C + FVector2D(-R, 0.0)
			};
			AddConvexPoly(Pts, 4, Fill);
		}

		void AddDiamondOutline(const FVector2D& C, float R, float Thickness, const FLinearColor& Color)
		{
			if (R <= 0.1f || Color.A <= 0.001f)
			{
				return;
			}
			const FVector2D Pts[4] = {
				C + FVector2D(0.0, -R),
				C + FVector2D(R, 0.0),
				C + FVector2D(0.0, R),
				C + FVector2D(-R, 0.0)
			};
			AddPolyline(Pts, 4, true, Thickness, Color);
		}

		void AddBackedDiamondOutline(const FVector2D& C, float R, float Thickness, const FLinearColor& Color, const FLinearColor& Back)
		{
			const FVector2D Pts[4] = {
				C + FVector2D(0.0, -R),
				C + FVector2D(R, 0.0),
				C + FVector2D(0.0, R),
				C + FVector2D(-R, 0.0)
			};
			for (int32 I = 0; I < 4; ++I)
			{
				AddBackedStroke(Pts[I], Pts[(I + 1) % 4], Thickness, Color, Back);
			}
		}

		void AddArc(const FVector2D& Center, float Radius, float StartDeg, float EndDeg, int32 Segs, float Thickness, const FLinearColor& Color)
		{
			if (Segs < 1 || Radius <= 0.2f || Color.A <= 0.001f || FMath::IsNearlyEqual(StartDeg, EndDeg))
			{
				return;
			}
			const float HalfT = Thickness * 0.5f;
			const float RIn = FMath::Max(0.1f, Radius - HalfT);
			const float ROut = Radius + HalfT;
			for (int32 I = 0; I < Segs; ++I)
			{
				const float A0 = FMath::DegreesToRadians(FMath::Lerp(StartDeg, EndDeg, static_cast<float>(I) / Segs));
				const float A1 = FMath::DegreesToRadians(FMath::Lerp(StartDeg, EndDeg, static_cast<float>(I + 1) / Segs));
				const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0));
				const FVector2D D1(FMath::Cos(A1), FMath::Sin(A1));
				AddQuad(Center + D0 * ROut, Center + D1 * ROut, Center + D1 * RIn, Center + D0 * RIn, Color);
			}
		}

		/** Crisp compass-dart directional glyph oriented along unit screen vector Dir ((0,-1) = ahead). */
		void AddBearingDart(const FVector2D& C, const FVector2D& Dir, float R, const FLinearColor& Fill, const FLinearColor& Back)
		{
			if (R <= 0.2f || Fill.A <= 0.001f)
			{
				return;
			}
			const FVector2D D = Dir.GetSafeNormal();
			if (D.IsNearlyZero())
			{
				return;
			}
			const FVector2D Perp(-D.Y, D.X);
			auto EmitDart = [&](float Scale, const FLinearColor& Col)
			{
				const FVector2D Tip   = C + D * (R * Scale);
				const FVector2D Left  = C - D * (R * 0.56f * Scale) + Perp * (R * 0.72f * Scale);
				const FVector2D Notch = C - D * (R * 0.14f * Scale);
				const FVector2D Right = C - D * (R * 0.56f * Scale) - Perp * (R * 0.72f * Scale);
				AddTri(Tip, Left, Notch, Col);
				AddTri(Tip, Notch, Right, Col);
			};
			if (Back.A > 0.001f)
			{
				EmitDart(1.26f, Back);
			}
			EmitDart(1.0f, Fill);
		}

		void Flush(UCanvas* Canvas)
		{
			if (!Canvas || Tris.Num() == 0)
			{
				return;
			}
			FCanvasTriangleItem Item(Tris, GWhiteTexture);
			Item.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Item);
			Tris.Reset();
		}
	};

	// ------------------------------------------------------------------ Field journal and HUD typography

	enum class EWeight : uint8
	{
		Light,
		Regular,
		Bold,
		Title
	};

	struct FTextDrawer
	{
		UCanvas* Canvas = nullptr;
		UFont* Font = nullptr;
		bool bUseSlateRuntime = false;

		explicit FTextDrawer(UCanvas* InCanvas)
			: Canvas(InCanvas)
		{
			if (GEngine)
			{
				Font = GEngine->GetMediumFont();
				if (!Font)
				{
					Font = GEngine->GetSmallFont();
				}
			}
			bUseSlateRuntime = Font != nullptr
				&& Font->FontCacheType == EFontCacheType::Runtime
				&& FEngineFontServices::IsInitialized()
				&& FEngineFontServices::Get().GetFontMeasure().IsValid();
		}

		static FSlateFontInfo Typeface(float Size, EWeight Weight)
		{
			return Weight == EWeight::Title ? CalyxTypeface::Title(Size) : CalyxTypeface::Body(Size, Weight == EWeight::Bold);
		}

		FVector2D Measure(FStringView Text, float PtSize, EWeight Weight = EWeight::Regular, float Tracking = 0.f) const
		{
			if (!Canvas || !Font || Text.IsEmpty())
			{
				return FVector2D::ZeroVector;
			}
			const float ClampedPt = FMath::Clamp(PtSize, 6.5f, 72.f);
			if (bUseSlateRuntime)
			{
				const FSlateFontInfo Info = Typeface(ClampedPt, Weight);
				const FVector2f Raw = FEngineFontServices::Get().GetFontMeasure()->Measure(Text, Info, 1.f);
				const float ExtraW = Tracking * static_cast<float>(FMath::Max(0, Text.Len() - 1));
				return FVector2D(Raw.X + ExtraW, Raw.Y);
			}
			float W = 0.f, H = 0.f;
			const float FallbackScale = ClampedPt / 11.f;
			Canvas->TextSize(Font, Text, W, H, FallbackScale, FallbackScale);
			return FVector2D(W + Tracking * static_cast<float>(FMath::Max(0, Text.Len() - 1)), H);
		}

		FVector2D Draw(FStringView Text, float X, float Y, float PtSize, const FLinearColor& Color,
			EWeight Weight = EWeight::Regular, float AlignX = 0.f, float AlignY = 0.f,
			float Tracking = 0.f, float ShadowStrength = 0.72f) const
		{
			if (!Canvas || !Font || Text.IsEmpty() || Color.A <= 0.004f)
			{
				return FVector2D::ZeroVector;
			}

			const FVector2D Size = Measure(Text, PtSize, Weight, Tracking);
			const float DrawX = FMath::RoundToFloat(X - static_cast<float>(Size.X) * AlignX);
			const float DrawY = FMath::RoundToFloat(Y - static_cast<float>(Size.Y) * AlignY);
			const float ClampedPt = FMath::Clamp(PtSize, 6.5f, 72.f);
			const float ShadowOff = FMath::Clamp(ClampedPt * 0.085f, 1.f, 2.2f);

			auto Emit = [&](float PX, float PY, const FLinearColor& Col)
			{
				if (bUseSlateRuntime)
				{
					const FSlateFontInfo Info = Typeface(ClampedPt, Weight);
					FCanvasTextStringViewItem Item(FVector2D(PX, PY), Text, Info, Col);
					// Canvas validates its UFont and resolves the blend mode from it.
					// The supplied Slate font info still owns all measurement and glyphs.
					Item.Font = Font;
					Item.HorizSpacingAdjust = Tracking;
					Item.Scale = FVector2D(1.0, 1.0);
					Item.bDontCorrectStereoscopic = true;
					Canvas->DrawItem(Item);
				}
				else
				{
					const float FallbackScale = ClampedPt / 11.f;
					FCanvasTextStringViewItem Item(FVector2D(PX, PY), Text, Font, Col);
					Item.HorizSpacingAdjust = Tracking;
					Item.Scale = FVector2D(FallbackScale, FallbackScale);
					Item.bDontCorrectStereoscopic = true;
					Canvas->DrawItem(Item);
				}
			};

			if (ShadowStrength > 0.01f)
			{
				const FLinearColor Sh = SRGB(14, 8, 6, FMath::Clamp(Color.A * ShadowStrength, 0.f, 0.95f));
				Emit(DrawX + ShadowOff, DrawY + ShadowOff, Sh);
			}
			Emit(DrawX, DrawY, Color);
			return Size;
		}
	};

	// ------------------------------------------------------------------ hand-crafted geometric glyphs

	/** Minimal standing relay beacon emblem (ring prongs + crystal seed). */
	static void DrawBeaconGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Rim, const FLinearColor& Core)
	{
		B.AddArc(C + FVector2D(0.0, -R * 0.10f), R * 0.62f, -155.f, -25.f, 8, FMath::Max(1.1f, R * 0.15f), Rim);
		B.AddArc(C + FVector2D(0.0, -R * 0.10f), R * 0.62f, 25.f, 155.f, 8, FMath::Max(1.1f, R * 0.15f), Rim);
		B.AddDiamond(C + FVector2D(0.0, -R * 0.10f), R * 0.30f, Core);
		B.AddStroke(C + FVector2D(0.0, R * 0.50f), C + FVector2D(0.0, R * 0.96f), FMath::Max(1.2f, R * 0.16f), WithAlpha(Rim, 0.85f));
		B.AddStroke(C + FVector2D(-R * 0.42f, R * 0.96f), C + FVector2D(R * 0.42f, R * 0.96f), FMath::Max(1.2f, R * 0.14f), WithAlpha(Rim, 0.85f));
	}

	/** Minimal weaver's loom frame + warp threads emblem. */
	static void DrawLoomGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Frame, const FLinearColor& Thread)
	{
		const float HalfW = R * 0.72f;
		const float HalfH = R * 0.78f;
		const float Thick = FMath::Max(1.2f, R * 0.16f);
		B.AddStroke(C + FVector2D(-HalfW, -HalfH), C + FVector2D(-HalfW, HalfH), Thick, Frame);
		B.AddStroke(C + FVector2D( HalfW, -HalfH), C + FVector2D( HalfW, HalfH), Thick, Frame);
		B.AddStroke(C + FVector2D(-HalfW * 1.15f, -HalfH * 0.82f), C + FVector2D(HalfW * 1.15f, -HalfH * 0.82f), Thick, Frame);
		B.AddStroke(C + FVector2D(-HalfW * 1.10f,  HalfH * 0.78f), C + FVector2D(HalfW * 1.10f,  HalfH * 0.78f), Thick, Frame);
		// Woven diamond cloth in center
		B.AddDiamond(C, R * 0.40f, Thread);
		B.AddStroke(C + FVector2D(-HalfW * 0.55f, 0.0), C + FVector2D(HalfW * 0.55f, 0.0), FMath::Max(1.0f, R * 0.11f), WithAlpha(Frame, 0.85f));
	}

	/** Diagonal Calyx spear glyph inside box centered at C with half-extent R. */
	static void DrawSpearGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const FVector2D Dir(0.7071, -0.7071);
		const FVector2D Perp(-Dir.Y, Dir.X);
		const FVector2D Butt = C - Dir * (R * 0.86f);
		const FVector2D Collar = C + Dir * (R * 0.34f);
		const FVector2D Tip = C + Dir * (R * 0.94f);
		const FVector2D BladeMid = C + Dir * (R * 0.56f);

		B.AddStroke(Butt, Collar, FMath::Max(1.6f, R * 0.12f), WithAlpha(Ink, 0.9f));
		B.AddStroke(Collar - Dir * (R * 0.08f), Collar + Dir * (R * 0.06f), FMath::Max(2.4f, R * 0.22f), Accent);
		const FVector2D Blade[4] = {
			Collar + Dir * (R * 0.04f),
			BladeMid + Perp * (R * 0.22f),
			Tip,
			BladeMid - Perp * (R * 0.22f)
		};
		B.AddConvexPoly(Blade, 4, Ink);
		B.AddStroke(Collar - Dir * (R * 0.06f), Collar - Dir * (R * 0.30f) - Perp * (R * 0.24f), FMath::Max(1.2f, R * 0.09f), WithAlpha(Accent, 0.85f));
		B.AddStroke(Collar - Dir * (R * 0.10f), Collar - Dir * (R * 0.34f) - Perp * (R * 0.11f), FMath::Max(1.1f, R * 0.08f), WithAlpha(Accent, 0.65f));
	}

	/** Recurve hunter bow + nocked arrow glyph inside box centered at C with half-extent R. */
	static void DrawBowGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const FVector2D AimDir(0.7071, -0.7071);
		const FVector2D LimbAxis(-AimDir.Y, AimDir.X);
		const FVector2D TopTip = C + LimbAxis * (R * 0.82f) - AimDir * (R * 0.36f);
		const FVector2D TopMid = C + LimbAxis * (R * 0.44f) + AimDir * (R * 0.24f);
		const FVector2D Grip   = C + AimDir * (R * 0.32f);
		const FVector2D BotMid = C - LimbAxis * (R * 0.44f) + AimDir * (R * 0.24f);
		const FVector2D BotTip = C - LimbAxis * (R * 0.82f) - AimDir * (R * 0.36f);

		const FVector2D BowPts[5] = { TopTip, TopMid, Grip, BotMid, BotTip };
		B.AddPolyline(BowPts, 5, false, FMath::Max(1.8f, R * 0.14f), Ink);
		B.AddStroke(Grip - LimbAxis * (R * 0.14f), Grip + LimbAxis * (R * 0.14f), FMath::Max(2.2f, R * 0.18f), Accent);
		const FVector2D Nock = C - AimDir * (R * 0.42f);
		B.AddStroke(TopTip, Nock, FMath::Max(1.0f, R * 0.07f), WithAlpha(Ink, 0.55f));
		B.AddStroke(BotTip, Nock, FMath::Max(1.0f, R * 0.07f), WithAlpha(Ink, 0.55f));
		const FVector2D Head = C + AimDir * (R * 0.86f);
		B.AddStroke(Nock, Head, FMath::Max(1.2f, R * 0.09f), Accent);
		const FVector2D Tri[3] = {
			Head + AimDir * (R * 0.12f),
			Head - AimDir * (R * 0.16f) + LimbAxis * (R * 0.15f),
			Head - AimDir * (R * 0.16f) - LimbAxis * (R * 0.15f)
		};
		B.AddConvexPoly(Tri, 3, Ink);
	}

	/** Heavy double-faced Shock-Maul glyph inside box centered at C with half-extent R. */
	static void DrawMaulGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const FVector2D Dir(0.7071, -0.7071);
		const FVector2D Perp(-Dir.Y, Dir.X);
		const FVector2D Butt = C - Dir * (R * 0.86f);
		const FVector2D Neck = C + Dir * (R * 0.42f);
		B.AddStroke(Butt, Neck, FMath::Max(1.8f, R * 0.15f), WithAlpha(Ink, 0.92f));

		const FVector2D HeadC = C + Dir * (R * 0.48f);
		const FVector2D Head[4] = {
			HeadC - Dir * (R * 0.24f) + Perp * (R * 0.56f),
			HeadC + Dir * (R * 0.26f) + Perp * (R * 0.46f),
			HeadC + Dir * (R * 0.26f) - Perp * (R * 0.46f),
			HeadC - Dir * (R * 0.24f) - Perp * (R * 0.56f)
		};
		B.AddConvexPoly(Head, 4, Ink);
		B.AddStroke(HeadC + Perp * (R * 0.52f), HeadC - Perp * (R * 0.52f), FMath::Max(1.6f, R * 0.14f), Accent);
	}

	/** Twin-prong elemental Pulse Staff glyph inside box centered at C with half-extent R. */
	static void DrawPulseStaffGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const FVector2D Dir(0.7071, -0.7071);
		const FVector2D Perp(-Dir.Y, Dir.X);
		const FVector2D Butt = C - Dir * (R * 0.86f);
		const FVector2D Fork = C + Dir * (R * 0.22f);
		const FVector2D Core = C + Dir * (R * 0.62f);
		const float Thick = FMath::Max(1.5f, R * 0.13f);
		B.AddStroke(Butt, Fork, Thick, WithAlpha(Ink, 0.92f));
		B.AddStroke(Fork, Core + Perp * (R * 0.34f), Thick * 0.9f, Ink);
		B.AddStroke(Fork, Core - Perp * (R * 0.34f), Thick * 0.9f, Ink);
		B.AddStroke(Core + Perp * (R * 0.34f), C + Dir * (R * 0.86f) + Perp * (R * 0.20f), Thick * 0.85f, Ink);
		B.AddStroke(Core - Perp * (R * 0.34f), C + Dir * (R * 0.86f) - Perp * (R * 0.20f), Thick * 0.85f, Ink);
		B.AddDiamond(Core, R * 0.26f, Accent);
	}

	/** Botanical cradle Mender's Staff glyph inside box centered at C with half-extent R. */
	static void DrawMenderStaffGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Ink, const FLinearColor& Accent)
	{
		const FVector2D Dir(0.7071, -0.7071);
		const FVector2D Butt = C - Dir * (R * 0.86f);
		const FVector2D Cradle = C + Dir * (R * 0.44f);
		const float Thick = FMath::Max(1.5f, R * 0.13f);
		B.AddStroke(Butt, Cradle - Dir * (R * 0.22f), Thick, WithAlpha(Ink, 0.92f));
		B.AddArc(Cradle, R * 0.38f, -150.f, 110.f, 14, Thick, Ink);
		B.AddStroke(Cradle + FVector2D(-R * 0.22f, 0.0), Cradle + FVector2D(R * 0.22f, 0.0), Thick * 0.95f, Accent);
		B.AddStroke(Cradle + FVector2D(0.0, -R * 0.22f), Cradle + FVector2D(0.0, R * 0.22f), Thick * 0.95f, Accent);
	}

	/** Dispatches the geometric emblem for any of the 5 weapon archetypes. */
	static void DrawWeaponGlyph(FTriBatch& B, ECalyxWeapon Weapon, const FVector2D& C, float R,
		const FLinearColor& Ink, const FLinearColor& Accent)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Bow:    DrawBowGlyph(B, C, R, Ink, Accent); break;
		case ECalyxWeapon::Maul:   DrawMaulGlyph(B, C, R, Ink, Accent); break;
		case ECalyxWeapon::Pulse:  DrawPulseStaffGlyph(B, C, R, Ink, Accent); break;
		case ECalyxWeapon::Mender: DrawMenderStaffGlyph(B, C, R, Ink, Accent); break;
		default:                   DrawSpearGlyph(B, C, R, Ink, Accent); break;
		}
	}

	static ECalyxWeapon ResolveHeldWeapon(const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat)
	{
		if (Combat && CalyxRoster::Valid(Combat->CurrentWeapon()))
		{
			return Combat->CurrentWeapon();
		}
		if (Me && CalyxRoster::Valid(Me->Weapon))
		{
			return Me->Weapon;
		}
		return ECalyxWeapon::Spear;
	}

	static ECalyxWeapon ResolveStowedWeapon(const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat, const UCalyxProfileComponent* Profile)
	{
		const ECalyxWeapon Held = ResolveHeldWeapon(Me, Combat);
		if (Profile && Profile->Worn().bActive)
		{
			const ECalyxWeapon P = CalyxRoster::Valid(Profile->Worn().Primary) ? Profile->Worn().Primary : ECalyxWeapon::Spear;
			const ECalyxWeapon S = (CalyxRoster::Valid(Profile->Worn().Secondary) && Profile->Worn().Secondary != P)
				? Profile->Worn().Secondary
				: (P == ECalyxWeapon::Spear ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
			return CalyxRoster::Alternate(Held, P, S);
		}
		if (Combat)
		{
			return Combat->StowedWeapon();
		}
		return CalyxRoster::Alternate(Held, ECalyxWeapon::Spear, ECalyxWeapon::Bow);
	}

	static const TCHAR* WeaponShortUpperName(ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return TEXT("SPEAR");
		case ECalyxWeapon::Bow:    return TEXT("BOW");
		case ECalyxWeapon::Maul:   return TEXT("MAUL");
		case ECalyxWeapon::Pulse:  return TEXT("PULSE");
		case ECalyxWeapon::Mender: return TEXT("MENDER");
		default:                   return TEXT("SPEAR");
		}
	}

	static const TCHAR* WeaponShortTitleName(ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return TEXT("Spear");
		case ECalyxWeapon::Bow:    return TEXT("Bow");
		case ECalyxWeapon::Maul:   return TEXT("Maul");
		case ECalyxWeapon::Pulse:  return TEXT("Pulse");
		case ECalyxWeapon::Mender: return TEXT("Mender");
		default:                   return TEXT("Spear");
		}
	}

	static const TCHAR* WeaponPrimaryHelpText(ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return TEXT("3-hit thrust");
		case ECalyxWeapon::Bow:    return TEXT("Hold to draw bow");
		case ECalyxWeapon::Maul:   return TEXT("Maul Swing");
		case ECalyxWeapon::Pulse:  return TEXT("Pulse Bolt");
		case ECalyxWeapon::Mender: return TEXT("Mender Bolt");
		default:                   return TEXT("Primary attack");
		}
	}

	static const TCHAR* WeaponSecondaryHelpText(ECalyxWeapon Weapon)
	{
		switch (Weapon)
		{
		case ECalyxWeapon::Spear:  return TEXT("Hold Kinetic Guard");
		case ECalyxWeapon::Bow:    return TEXT("Hold Zoom Aim (2\u00D7)");
		case ECalyxWeapon::Maul:   return TEXT("Hold Maul Smash");
		case ECalyxWeapon::Pulse:  return TEXT("Hold Pulse Lob");
		case ECalyxWeapon::Mender: return TEXT("Hold Heal Beam");
		default:                   return TEXT("Secondary action");
		}
	}

	/** Compact timed ailment pills (Burn, Shock, Corrupt) tucked above local player vitals only when active. */
	static void DrawPlayerAilmentStrip(FTriBatch& B, const FTextDrawer& Text,
		const UCalyxSupportComponent* Support, float LeftX, float BottomY, float S, float Now)
	{
		if (!Support || !Support->HasAnyAilment())
		{
			return;
		}
		const FPalette& P = Colors();
		struct FAilChip
		{
			TCHAR Label[24] = {};
			FLinearColor Accent = FLinearColor::White;
			FLinearColor Fill = FLinearColor::Black;
			float Frac = 0.f;
			int32 Kind = 0; // 0=Burn, 1=Shock, 2=Corrupt
			float W = 0.f;
		};
		TArray<FAilChip, TInlineAllocator<3>> Chips;

		if (Support->Burning())
		{
			const float Rem = Support->BurnRemaining();
			FAilChip& C = Chips.AddDefaulted_GetRef();
			FCString::Snprintf(C.Label, UE_ARRAY_COUNT(C.Label), TEXT("BURN %.1fs"), Rem);
			C.Accent = P.EmberBright;
			C.Fill = SRGB(52, 18, 14, 0.92f);
			C.Frac = FMath::Clamp(Rem / FMath::Max(0.1f, CalyxSupportRules::BurnDurationSec), 0.f, 1.f);
			C.Kind = 0;
		}
		if (Support->Shocked())
		{
			const float Rem = Support->ShockRemaining();
			FAilChip& C = Chips.AddDefaulted_GetRef();
			FCString::Snprintf(C.Label, UE_ARRAY_COUNT(C.Label), TEXT("SHOCK %.1fs"), Rem);
			C.Accent = P.AmberBright;
			C.Fill = P.AmberTint;
			C.Frac = FMath::Clamp(Rem / FMath::Max(0.1f, CalyxSupportRules::ShockDurationSec), 0.f, 1.f);
			C.Kind = 1;
		}
		if (Support->Corrupted())
		{
			const float Rem = Support->CorruptRemaining();
			FAilChip& C = Chips.AddDefaulted_GetRef();
			FCString::Snprintf(C.Label, UE_ARRAY_COUNT(C.Label), TEXT("CORRUPT %.1fs"), Rem);
			C.Accent = SRGB(216, 132, 244, 1.0f);
			C.Fill = SRGB(44, 16, 52, 0.92f);
			C.Frac = FMath::Clamp(Rem / FMath::Max(0.1f, CalyxSupportRules::CorruptDurationSec), 0.f, 1.f);
			C.Kind = 2;
		}
		if (Chips.Num() == 0)
		{
			return;
		}

		const float Pt = FMath::Max(7.2f, 8.0f * S);
		const float ChipH = 17.5f * S;
		const float IconSlot = 13.f * S;
		const float Gap = 4.5f * S;
		const float TopY = BottomY - ChipH;
		const float Pulse = 0.80f + 0.20f * FMath::Sin(Now * 8.f);

		float CurX = LeftX;
		for (FAilChip& C : Chips)
		{
			const FVector2D Sz = Text.Measure(FStringView(C.Label), Pt, EWeight::Bold, 0.35f * S);
			C.W = IconSlot + static_cast<float>(Sz.X) + 8.f * S;
			B.AddChamferPanel(CurX, TopY, C.W, ChipH, 3.f * S, 3.f * S, 3.f * S, 3.f * S,
				C.Fill, WithAlpha(P.ScrimDark, 0.92f), WithAlpha(C.Accent, 0.84f * Pulse), FMath::Max(1.f, 1.0f * S));

			const FVector2D IC(CurX + 7.2f * S, TopY + ChipH * 0.45f);
			const float IR = 3.5f * S;
			const float Thick = FMath::Max(1.0f, IR * 0.26f);
			if (C.Kind == 0)
			{
				const FVector2D Flame[4] = {
					IC + FVector2D( 0.0,       -IR * 0.92f),
					IC + FVector2D( IR * 0.56f, IR * 0.16f),
					IC + FVector2D( 0.0,        IR * 0.80f),
					IC + FVector2D(-IR * 0.56f, IR * 0.16f)
				};
				B.AddConvexPoly(Flame, 4, C.Accent);
			}
			else if (C.Kind == 1)
			{
				const FVector2D Bolt[4] = {
					IC + FVector2D( IR * 0.28f, -IR * 0.90f),
					IC + FVector2D(-IR * 0.34f,  IR * 0.02f),
					IC + FVector2D( IR * 0.34f, -IR * 0.02f),
					IC + FVector2D(-IR * 0.28f,  IR * 0.90f)
				};
				B.AddPolyline(Bolt, 4, false, Thick * 1.15f, C.Accent);
			}
			else
			{
				B.AddDiamondOutline(IC, IR * 0.80f, Thick, C.Accent);
				B.AddStroke(IC + FVector2D(-IR * 0.40f, -IR * 0.40f), IC + FVector2D(IR * 0.40f, IR * 0.40f), Thick * 0.9f, C.Accent);
				B.AddStroke(IC + FVector2D(-IR * 0.40f,  IR * 0.40f), IC + FVector2D(IR * 0.40f, -IR * 0.40f), Thick * 0.9f, C.Accent);
			}

			const float BarW = C.W - 4.f * S;
			const float BarH = FMath::Max(1.5f, 1.9f * S);
			const float BarY = TopY + ChipH - BarH - 1.f;
			B.AddRect(CurX + 2.f * S, BarY, BarW, BarH, WithAlpha(P.Well, 0.92f));
			if (C.Frac > 0.01f)
			{
				B.AddRect(CurX + 2.f * S, BarY, BarW * C.Frac, BarH, C.Accent);
			}
			CurX += C.W + Gap;
		}
		B.Flush(Text.Canvas);

		CurX = LeftX;
		for (const FAilChip& C : Chips)
		{
			Text.Draw(FStringView(C.Label), CurX + IconSlot, TopY + ChipH * 0.45f, Pt,
				C.Accent, EWeight::Bold, 0.f, 0.5f, 0.35f * S, 0.82f);
			CurX += C.W + Gap;
		}
	}

	/** Calyx mantle clasp glyph (layered shoulder drape + core diamond). */
	static void DrawMantleGlyph(FTriBatch& B, const FVector2D& C, float R, const FLinearColor& Rim, const FLinearColor& Core)
	{
		const FVector2D LeftWing[3] = {
			C + FVector2D(0.0, -R * 0.45f),
			C + FVector2D(-R * 0.92f, R * 0.12f),
			C + FVector2D(-R * 0.42f, R * 0.72f)
		};
		const FVector2D RightWing[3] = {
			C + FVector2D(0.0, -R * 0.45f),
			C + FVector2D(R * 0.42f, R * 0.72f),
			C + FVector2D(R * 0.92f, R * 0.12f)
		};
		B.AddConvexPoly(LeftWing, 3, WithAlpha(Rim, 0.85f));
		B.AddConvexPoly(RightWing, 3, WithAlpha(Rim, 0.85f));
		B.AddDiamond(C + FVector2D(0.0, -R * 0.12f), R * 0.34f, Core);
	}

	/** A soft patch of shadow under floating ink, with no frame and no hard top or bottom. */
	static void DrawFieldWash(FTriBatch& B, float X, float Y, float Width, float Height, float Spread, float Opacity)
	{
		const FLinearColor Dark = SRGB(19, 11, 8, Opacity), Clear = WithAlpha(Dark, 0.f);
		const float L = X - Spread, R = X + Width + Spread;
		const float T = Y - Spread * .38f, D = Y + Height + Spread * .38f;
		const float Xs[] = { L, X, X + Width, R };
		const float Ys[] = { T, Y + Height * .23f, Y + Height * .76f, D };
		auto Tint = [&](int32 I, int32 J) { return I == 0 || I == 3 || J == 0 || J == 3 ? Clear : Dark; };
		for (int32 J = 0; J < 3; ++J)
			for (int32 I = 0; I < 3; ++I)
				B.AddQuad(FVector2D(Xs[I], Ys[J]), FVector2D(Xs[I+1], Ys[J]),
					FVector2D(Xs[I+1], Ys[J+1]), FVector2D(Xs[I], Ys[J+1]),
					Tint(I,J), Tint(I+1,J), Tint(I+1,J+1), Tint(I,J+1));
	}

	static float MeasureKeycapWidth(const FTextDrawer& Text, FStringView KeyLabel, float S)
	{
		const float Pt = 8.8f * S;
		const FVector2D Sz = Text.Measure(KeyLabel, Pt, EWeight::Bold, 0.35f * S);
		return FMath::Max(19.f * S, static_cast<float>(Sz.X) + 11.f * S);
	}

	/** Keycap badge (subtle dark bevel + ivory border + bold key label). Returns total badge width. */
	static float DrawKeycap(FTriBatch& B, const FTextDrawer& Text, FStringView KeyLabel,
		float X, float CenterY, float S, const FLinearColor& Border, const FLinearColor& Ink, float Alpha = 1.f)
	{
		const float Pt = 8.8f * S;
		const float W = MeasureKeycapWidth(Text, KeyLabel, S);
		const float H = 17.5f * S;
		const float Y = CenterY - H * 0.5f;
		const float Cut = 3.0f * S;

		const FPalette& P = Colors();
		B.AddChamferPanel(X, Y, W, H, Cut, Cut, Cut, Cut,
			WithAlpha(P.Well, Alpha), WithAlpha(P.ScrimDark, Alpha), WithAlpha(Border, Alpha), FMath::Max(1.f, 1.05f * S));
		B.Flush(Text.Canvas);
		Text.Draw(KeyLabel, X + W * 0.5f, CenterY, Pt, WithAlpha(Ink, Alpha), EWeight::Bold, 0.5f, 0.5f, 0.35f * S, 0.5f);
		return W;
	}

	// ------------------------------------------------------------------ safe projection, bearing & ray targeting

	struct FProjPoint
	{
		FVector2D Pos = FVector2D::ZeroVector;
		float Dist = 0.f;
		bool bValid = false;
	};

	static FProjPoint ProjectSafe(const ACalyxHUD* Hud, const FVector& CamLoc, const FVector& CamFwd,
		const FVector& WorldPos, float ViewW, float ViewH, float Margin)
	{
		FProjPoint Out;
		const FVector Delta = WorldPos - CamLoc;
		const float Forward = static_cast<float>(FVector::DotProduct(Delta, CamFwd));
		if (Forward <= 12.f)
		{
			return Out;
		}
		const FVector Screen = Hud->Project(WorldPos, true);
		if (Screen.Z <= 0.f || !FMath::IsFinite(Screen.X) || !FMath::IsFinite(Screen.Y))
		{
			return Out;
		}
		if (Screen.X < -Margin || Screen.X > ViewW + Margin || Screen.Y < -Margin || Screen.Y > ViewH + Margin)
		{
			return Out;
		}
		Out.Pos = FVector2D(Screen.X, Screen.Y);
		Out.Dist = static_cast<float>(Delta.Size());
		Out.bValid = true;
		return Out;
	}

	/** Horizontal 2D bearing vector in screen space: (0,-1)=ahead, (1,0)=right, (-1,0)=left, (0,1)=behind. */
	static FVector2D HorizontalBearing2D(const FVector& From, const FVector& To, const FVector& CamFwd)
	{
		FVector FlatFwd(CamFwd.X, CamFwd.Y, 0.f);
		if (!FlatFwd.Normalize())
		{
			FlatFwd = FVector::ForwardVector;
		}
		// UE left-handed: Up x Forward = +Right
		const FVector FlatRight(-FlatFwd.Y, FlatFwd.X, 0.f);
		FVector To2D(To.X - From.X, To.Y - From.Y, 0.f);
		if (!To2D.Normalize())
		{
			return FVector2D(0.0, -1.0);
		}
		const float FwdDot = static_cast<float>(FVector::DotProduct(To2D, FlatFwd));
		const float RightDot = static_cast<float>(FVector::DotProduct(To2D, FlatRight));
		return FVector2D(RightDot, -FwdDot).GetSafeNormal();
	}

	/** Returns true when WorldPos is strictly inside the safe visible screen frame in front of the camera. */
	static bool IsWorldPointOnScreen(const ACalyxHUD* Hud, const FVector& CamLoc, const FVector& CamFwd,
		const FVector& WorldPos, float ViewW, float ViewH, float Inset, FVector2D& OutScreen)
	{
		const FVector Delta = WorldPos - CamLoc;
		if (FVector::DotProduct(Delta, CamFwd) <= 20.f)
		{
			return false;
		}
		const FVector Screen = Hud->Project(WorldPos, true);
		if (Screen.Z <= 0.f || !FMath::IsFinite(Screen.X) || !FMath::IsFinite(Screen.Y))
		{
			return false;
		}
		OutScreen = FVector2D(Screen.X, Screen.Y);
		return Screen.X >= Inset && Screen.X <= ViewW - Inset && Screen.Y >= Inset && Screen.Y <= ViewH - Inset;
	}

	static float RayToPointDistance(const FVector& RayOrigin, const FVector& RayDir, const FVector& Point, float& OutAlong)
	{
		const FVector ToP = Point - RayOrigin;
		OutAlong = static_cast<float>(FVector::DotProduct(ToP, RayDir));
		if (OutAlong <= 0.f)
		{
			return BIG_NUMBER;
		}
		const FVector Closest = RayOrigin + RayDir * OutAlong;
		return static_cast<float>(FVector::Dist(Closest, Point));
	}

	static FVector HoundTorsoWorld(const AScrapHound* Hound)
	{
		return Hound->GetActorTransform().TransformPosition(FVector(0.f, 0.f, 95.f));
	}

	static FVector HoundJawWorld(const AScrapHound* Hound)
	{
		return Hound->GetActorTransform().TransformPosition(FVector(112.f, 0.f, 90.f));
	}

	/** Keep the stable seat label only until the replicated profile arrives. */
	static FString TeammateDisplayName(const ACalyxCharacter* Ally)
	{
		if (!Ally) return FString();
		if (const ACalyxPlayerState* State = Ally->GetPlayerState<ACalyxPlayerState>())
		{
			const FString& DisplayName = State->GetGuestDisplayName();
			if (!DisplayName.IsEmpty()) return State->IsAway() ? DisplayName + TEXT(" (away)") : DisplayName;
		}
		return Ally->SeatName();
	}

	static const TCHAR* CombatActionLogName(ECalAction Action, bool bFireBurn)
	{
		if (bFireBurn)
		{
			return TEXT("Burn");
		}
		switch (Action)
		{
		case ECalAction::Thrust1:
		case ECalAction::Thrust2:
		case ECalAction::Thrust3:    return TEXT("Spear");
		case ECalAction::Arrow:      return TEXT("Bow");
		case ECalAction::MaulSwing:  return TEXT("Maul");
		case ECalAction::PulseBolt:  return TEXT("Pulse");
		case ECalAction::MenderBolt: return TEXT("Mender");
		default:
			if (CalyxWeapons::IsValid(Action))
			{
				const TCHAR* Name = CalyxWeapons::Get(Action).Name;
				if (Name && Name[0] != TEXT('\0'))
				{
					return Name;
				}
			}
			return TEXT("Hit");
		}
	}

	/**
	 * Consumes new exact owner impact receipts from ACalyxCharacter::RecentImpacts() strictly once per Serial.
	 * Records confirmed hits into the bounded combat log, emits one local damage number per hit,
	 * and triggers reticle hit confirmation on direct hits with zero false positives from other players.
	 */
	static void ConsumeLocalImpacts(const ACalyxCharacter* Me, FHudState& State, float Now, double ServerNow, bool bSuppressPopups = false)
	{
		if (!Me)
		{
			return;
		}
		const TArray<FCalyxImpact>& Impacts = Me->RecentImpacts();
		if (!State.bImpactSerialInit)
		{
			State.bImpactSerialInit = true;
			uint32 InitialSerial = 0;
			for (const FCalyxImpact& Imp : Impacts)
			{
				if (Now - Imp.When > 0.6f)
				{
					InitialSerial = FMath::Max(InitialSerial, Imp.Serial);
				}
			}
			State.LastSeenImpactSerial = InitialSerial;
		}

		static const float Scatter[8] = { -16.f, 18.f, -28.f, 26.f, -9.f, 11.f, -22.f, 22.f };
		const int32 FireBaseDmg = CalyxWeapons::Get(ECalAction::Fire).Damage;
		const int32 BlazeBaseDmg = CalyxWeapons::Get(ECalAction::Blaze).Damage;

		for (const FCalyxImpact& Imp : Impacts)
		{
			if (Imp.Serial <= State.LastSeenImpactSerial)
			{
				continue;
			}
			State.LastSeenImpactSerial = Imp.Serial;

			if (Imp.Amount <= 0 || (Now - Imp.When) > 1.25f)
			{
				continue;
			}

			const AActor* Target = Imp.Target.Get();
			const AScrapHound* TargetHound = Cast<AScrapHound>(Target);
			const AReachMachine* TargetMachine = Cast<AReachMachine>(Target);
			const ACalyxTrainingDummy* TargetDummy = Cast<ACalyxTrainingDummy>(Target);
			const ABellowBull* TargetBull = Cast<ABellowBull>(Target);

			const float GapScale = CalyxMachines::GapBetween(Target, Me).PlayerDamage;
			const bool bFireBurn = (Imp.Action == ECalAction::Fire && !Imp.bWeak && Imp.Amount < CalyxMachines::ScaleByGap(FireBaseDmg, GapScale))
				|| (Imp.Action == ECalAction::Blaze && !Imp.bWeak && Imp.Amount < CalyxMachines::ScaleByGap(BlazeBaseDmg, GapScale))
				|| (Imp.Action == ECalAction::None && !Imp.bWeak);
			const bool bExposed = (TargetHound && (TargetHound->IsExposed() || TargetHound->Status().IsBrittle(ServerNow)))
				|| (TargetMachine && (TargetMachine->IsExposed() || TargetMachine->IsBrittle()))
				|| (TargetBull && (TargetBull->IsExposed() || TargetBull->IsBrittle()))
				|| (TargetDummy && TargetDummy->IsExposed());
			const bool bEmpowered = (Imp.Action == ECalAction::Slam && Imp.Amount
				>= CalyxMachines::ScaleByGap(CalyxWeapons::Get(ECalAction::Slam).Damage + CalyxWeapons::Get(ECalAction::Slam).EmpoweredBonusDamage, GapScale));

			// Record confirmed outgoing hit in bounded combat log (zero heap allocations)
			{
				const TCHAR* TargetLabel = TEXT("Target");
				if (TargetBull)         TargetLabel = TargetBull->DisplayName();
				else if (TargetMachine) TargetLabel = TargetMachine->DisplayName();
				else if (TargetHound)   TargetLabel = TEXT("Scrap-Hound");
				else if (TargetDummy)   TargetLabel = TEXT("Automaton");
				else if (Cast<ACalyxPost>(Target)) TargetLabel = TEXT("Practice Post");

				TCHAR LineBuf[80];
				FCString::Snprintf(LineBuf, UE_ARRAY_COUNT(LineBuf), TEXT("%s \u00B7 %s"),
					CombatActionLogName(Imp.Action, bFireBurn), TargetLabel);

				TCHAR ValBuf[20];
				if (Imp.bWeak)
				{
					FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("%d WK"), Imp.Amount);
				}
				else if (bEmpowered)
				{
					FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("%d EMP"), Imp.Amount);
				}
				else
				{
					FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("%d"), Imp.Amount);
				}

				const ECombatLogKind LogKind = bFireBurn
					? ECombatLogKind::HitDot
					: ((Imp.bWeak || bEmpowered) ? ECombatLogKind::HitWeak : ECombatLogKind::HitNormal);
				State.PushCombatLog(LogKind, Now, LineBuf, ValBuf);
			}

			if (bSuppressPopups)
			{
				continue;
			}

			FVector Anchor = Imp.At;
			if (Anchor.IsNearlyZero())
			{
				if (TargetDummy)
				{
					Anchor = Imp.bWeak ? TargetDummy->GetCrownWorldLocation() : TargetDummy->GetBodyWorldLocation();
				}
				else if (TargetBull)
				{
					Anchor = TargetBull->TargetCenter();
				}
				else if (TargetMachine)
				{
					Anchor = TargetMachine->TargetCenter();
				}
				else if (TargetHound)
				{
					Anchor = Imp.bWeak ? HoundJawWorld(TargetHound) : HoundTorsoWorld(TargetHound);
				}
				else if (Target)
				{
					Anchor = Target->GetActorLocation() + FVector(0.f, 0.f, 110.f);
				}
			}

			if (TargetBull)
			{
				if (State.RecentLocalBullHits.Num() >= 6)
				{
					State.RecentLocalBullHits.RemoveAt(0);
				}
				State.RecentLocalBullHits.Add(FRecentLocalBullHit{ TargetBull, Imp.Amount, Now });
			}

			++State.LocalPopSerial;
			FDamagePop Pop;
			Pop.Amount = Imp.Amount;
			Pop.bWeak = Imp.bWeak;
			Pop.bJawBreak = false;
			Pop.bDot = bFireBurn;
			Pop.bExposed = bExposed;
			Pop.bEmpowered = bEmpowered;
			Pop.bGlancing = GapScale < 1.f;
			Pop.SpawnTime = Now;
			Pop.WorldAnchor = Anchor + FVector(0.f, 0.f, Imp.bWeak ? 16.f : (bFireBurn ? 10.f : 22.f));
			Pop.DriftX = Scatter[State.LocalPopSerial % UE_ARRAY_COUNT(Scatter)];

			if (State.LocalPops.Num() >= 14)
			{
				State.LocalPops.RemoveAt(0);
			}
			State.LocalPops.Add(Pop);

			if (!bFireBurn)
			{
				State.HitConfirmTime = Now;
				State.bHitConfirmWeak = Imp.bWeak;
			}
		}
	}

	/**
	 * Consumes owner-only cosmetic support receipts from UCalyxSupportComponent::RecentReceipts() once per Serial.
	 * Records confirmed heals, cleanses, shields, absorbs, and beacons into the bounded combat log and floating pops.
	 */
	static void ConsumeSupportReceipts(const ACalyxCharacter* Me, FHudState& State, float Now, bool bSuppressPopups = false)
	{
		const UCalyxSupportComponent* Support = Me ? Me->Support.Get() : nullptr;
		if (!Support)
		{
			return;
		}
		const TArray<FCalyxSupportReceipt>& Receipts = Support->RecentReceipts();
		if (!State.bSupportSerialInit)
		{
			State.bSupportSerialInit = true;
			uint32 InitialSerial = 0;
			for (const FCalyxSupportReceipt& Rec : Receipts)
			{
				if (Now - Rec.When > 0.6f)
				{
					InitialSerial = FMath::Max(InitialSerial, Rec.Serial);
				}
			}
			State.LastSeenSupportSerial = InitialSerial;
		}

		static const float Scatter[6] = { -14.f, 16.f, -24.f, 22.f, -8.f, 10.f };
		const FPalette& P = Colors();

		for (const FCalyxSupportReceipt& Rec : Receipts)
		{
			if (Rec.Serial <= State.LastSeenSupportSerial)
			{
				continue;
			}
			State.LastSeenSupportSerial = Rec.Serial;
			if ((Now - Rec.When) > 1.25f)
			{
				continue;
			}

			const FVector Anchor = Rec.At.IsNearlyZero()
				? (Me->GetActorLocation() + FVector(0.f, 0.f, 112.f))
				: (Rec.At + FVector(0.f, 0.f, 20.f));

			if (Rec.DidAbsorb())
			{
				TCHAR ValBuf[20];
				if (Rec.Amount > 0)
				{
					FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("-%d SHD"), Rec.Amount);
				}
				else
				{
					FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("ABSORB"));
				}
				State.PushCombatLog(ECombatLogKind::HealOrRevive, Now, TEXT("Beacon Shield"), ValBuf);
				if (!bSuppressPopups)
				{
					++State.LocalPopSerial;
					FDamagePop Pop;
					Pop.bEventBanner = true;
					Pop.EventLabel = TEXT("ABSORBED");
					Pop.EventColor = P.TealBright;
					Pop.SpawnTime = Now;
					Pop.WorldAnchor = Anchor;
					Pop.DriftX = Scatter[State.LocalPopSerial % UE_ARRAY_COUNT(Scatter)];
					if (State.LocalPops.Num() >= 14) State.LocalPops.RemoveAt(0);
					State.LocalPops.Add(Pop);
				}
				continue;
			}

			if (Rec.DidCleanse())
			{
				State.PushCombatLog(ECombatLogKind::HealOrRevive, Now, TEXT("Purge \u00B7 Cleansed"), TEXT("CLEAN"));
				if (!bSuppressPopups)
				{
					++State.LocalPopSerial;
					FDamagePop Pop;
					Pop.bEventBanner = true;
					Pop.EventLabel = TEXT("CLEANSED");
					Pop.EventColor = P.Frost;
					Pop.SpawnTime = Now;
					Pop.WorldAnchor = Anchor + FVector(0.f, 0.f, 14.f);
					Pop.DriftX = Scatter[State.LocalPopSerial % UE_ARRAY_COUNT(Scatter)];
					if (State.LocalPops.Num() >= 14) State.LocalPops.RemoveAt(0);
					State.LocalPops.Add(Pop);
				}
			}

			if (Rec.DidBeacon())
			{
				State.PushCombatLog(ECombatLogKind::HealOrRevive, Now, TEXT("Revive Beacon"), TEXT("ACTIVE"));
				if (!bSuppressPopups)
				{
					++State.LocalPopSerial;
					FDamagePop Pop;
					Pop.bEventBanner = true;
					Pop.EventLabel = TEXT("BEACON");
					Pop.EventColor = P.TealBright;
					Pop.SpawnTime = Now;
					Pop.WorldAnchor = Anchor + FVector(0.f, 0.f, 10.f);
					Pop.DriftX = Scatter[State.LocalPopSerial % UE_ARRAY_COUNT(Scatter)];
					if (State.LocalPops.Num() >= 14) State.LocalPops.RemoveAt(0);
					State.LocalPops.Add(Pop);
				}
				continue;
			}

			if (Rec.DidShield())
			{
				TCHAR ValBuf[20];
				FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("+%d SHD"), FMath::Max(0, Rec.Amount));
				State.PushCombatLog(ECombatLogKind::HealOrRevive, Now, TEXT("Beacon Shield"), ValBuf);
				if (!bSuppressPopups)
				{
					++State.LocalPopSerial;
					FDamagePop Pop;
					Pop.bEventBanner = true;
					Pop.EventLabel = Rec.Amount > 0 ? FString::Printf(TEXT("+%d SHIELD"), Rec.Amount) : FString(TEXT("SHIELDED"));
					Pop.EventColor = P.TealBright;
					Pop.SpawnTime = Now;
					Pop.WorldAnchor = Anchor;
					Pop.DriftX = Scatter[State.LocalPopSerial % UE_ARRAY_COUNT(Scatter)];
					if (State.LocalPops.Num() >= 14) State.LocalPops.RemoveAt(0);
					State.LocalPops.Add(Pop);
				}
				continue;
			}

			if (Rec.Amount > 0)
			{
				if (Rec.IsIncoming())
				{
					State.LastSupportHealTime = Now;
				}
				TCHAR ValBuf[20];
				FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("+%d"), Rec.Amount);
				const TCHAR* SourceName = (Rec.Action != ECalAction::None)
					? CombatActionLogName(Rec.Action, false)
					: TEXT("Mender Heal");
				State.PushCombatLog(ECombatLogKind::HealOrRevive, Now, SourceName, ValBuf);
				if (!bSuppressPopups)
				{
					++State.LocalPopSerial;
					FDamagePop Pop;
					Pop.Amount = Rec.Amount;
					Pop.bHeal = true;
					Pop.SpawnTime = Now;
					Pop.WorldAnchor = Anchor;
					Pop.DriftX = Scatter[State.LocalPopSerial % UE_ARRAY_COUNT(Scatter)];
					if (State.LocalPops.Num() >= 14) State.LocalPops.RemoveAt(0);
					State.LocalPops.Add(Pop);
				}
			}
		}
	}

	// ------------------------------------------------------------------ HUD sections: exploration trail & workshop guide

	/**
	 * Top-left restrained exploration card:
	 * - Named relay trail + 0/3 progress + waypoint distance + bearing glyph + quiet wake pulse.
	 * - Transitions gently to the weaver's workshop guide after 3/3 or adds a subtle workshop cue when near the loom.
	 * Returns bottom Y coordinate so any contextual hunt prompt stacks cleanly below.
	 */
	static float DrawExplorationHeader(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const FHudState& State, const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float PadX, float PadY, float ViewW, float ViewH, float S, float Now,
		bool bHasTrail, const FCalyxTrailView& Trail, bool bNearLoom, bool bInLoomRange,
		const FVector& LoomTargetWorld, bool bAnyPost, bool bProfileMode = false)
	{
		const FPalette& P = Colors();
		const FHudKeyLabels& Keys = State.Keys;
		const float X = PadX;
		const float Y = PadY;

		const float LoomDist2D = static_cast<float>(FVector::Dist2D(PlayerLoc, LoomTargetWorld));
		const int32 LoomMeters = FMath::Max(1, FMath::RoundToInt(LoomDist2D / 100.f));
		const FVector2D LoomBearing = HorizontalBearing2D(PlayerLoc, LoomTargetWorld, CamFwd);
		FVector2D LoomScr = FVector2D::ZeroVector;
		const bool bLoomOnScreen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, LoomTargetWorld, ViewW, ViewH, 36.f * S, LoomScr);

		// Fallback when no relay landmark is active in this world (e.g., baseline CalyxPilot map)
		if (!bHasTrail)
		{
			const bool bShowWorkshop = bNearLoom || bInLoomRange;
			const FString Title = bShowWorkshop ? TEXT("Weaver's workshop") : TEXT("Emerald clearing");
			const FStringView SwapKey = Keys.Get(ECalBind::Swap);
			const FString Sub = bInLoomRange
				? FString(TEXT("At the loom"))
				: (bShowWorkshop
					? FString::Printf(TEXT("Loom terrace  \u00B7  %d m"), LoomMeters)
					: (bAnyPost
						? FString::Printf(TEXT("Ready weapons  \u00B7  [%.*s] swap"), SwapKey.Len(), SwapKey.GetData())
						: FString(TEXT("Quiet wilds"))));

			const float TitlePt = 12.2f * S;
			const float SubPt = 10.2f * S;
			const FVector2D TitleSz = Text.Measure(Title, TitlePt, EWeight::Bold, 0.45f * S);
			const FVector2D SubSz = Text.Measure(Sub, SubPt, EWeight::Regular, 0.2f * S);
			const float ArrowSlot = (bShowWorkshop && !bInLoomRange) ? 20.f * S : 0.f;
			const float CardW = FMath::Min(ViewW * 0.44f, static_cast<float>(FMath::Max(TitleSz.X, SubSz.X + ArrowSlot)) + 48.f * S);
			const float CardH = 48.f * S;

			B.AddChamferPanel(X, Y, CardW, CardH, 3.f * S, 8.f * S, 8.f * S, 3.f * S,
				WithAlpha(P.ScrimDark, 0.84f), WithAlpha(P.ScrimVeil, 0.72f),
				WithAlpha(P.Hairline, 0.75f), FMath::Max(1.f, 1.0f * S));
			if (bShowWorkshop)
			{
				DrawLoomGlyph(B, FVector2D(X + 17.f * S, Y + CardH * 0.5f), 8.2f * S, P.IvorySoft, P.Amber);
				if (!bInLoomRange)
				{
					const FVector2D ArrowC(X + 34.f * S + static_cast<float>(SubSz.X) + 12.f * S, Y + 32.f * S);
					B.AddBearingDart(ArrowC, LoomBearing, 4.8f * S, bLoomOnScreen ? P.IvorySoft : P.AmberBright, P.Shadow);
				}
			}
			else
			{
				B.AddDiamondOutline(FVector2D(X + 16.f * S, Y + CardH * 0.5f), 5.2f * S, FMath::Max(1.f, 1.1f * S), P.IvorySoft);
			}
			B.Flush(Text.Canvas);

			Text.Draw(Title, X + 34.f * S, Y + 14.f * S, TitlePt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.45f * S, 0.78f);
			Text.Draw(Sub, X + 34.f * S, Y + 32.f * S, SubPt, P.IvorySoft, EWeight::Regular, 0.f, 0.5f, 0.2f * S, 0.78f);
			return Y + CardH;
		}

		// Relay trail active
		const int32 Awakened = FMath::Clamp(Trail.Awakened, 0, 3);
		const bool bTrailDone = (Awakened >= 3);
		const float Pulse = FMath::Clamp(Trail.Pulse, 0.f, 1.f);
		const float WakeAge = Now - State.TrailWakeTime;
		const float WakeFeedback = (WakeAge >= 0.f && WakeAge < 3.0f) ? FMath::Clamp(1.f - FMath::SmoothStep(1.8f, 3.0f, WakeAge), 0.f, 1.f) : 0.f;
		const float Glow = FMath::Max(Pulse, WakeFeedback * 0.85f);

		const bool bShowRingCelebration = bTrailDone && (Pulse > 0.03f || WakeAge < 3.4f);
		const bool bWorkshopPrimary = bTrailDone && !bShowRingCelebration;
		const bool bWorkshopSub = !bTrailDone && bNearLoom && !bInLoomRange;

		// Trail waypoint distance & bearing
		const float GoalDist2D = static_cast<float>(FVector::Dist2D(PlayerLoc, Trail.Goal));
		const int32 GoalMeters = FMath::Max(1, FMath::RoundToInt(GoalDist2D / 100.f));
		const FVector2D GoalBearing = HorizontalBearing2D(PlayerLoc, Trail.Goal, CamFwd);
		FVector2D GoalScr = FVector2D::ZeroVector;
		const bool bGoalOnScreen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Trail.Goal, ViewW, ViewH, 42.f * S, GoalScr);

		FString Title;
		FString CountTag;
		FString Sub;
		bool bDrawSubBearing = false;
		FVector2D SubBearingDir(0.0, -1.0);
		bool bSubOffscreen = false;

		if (bShowRingCelebration)
		{
			Title = TEXT("Relay awakened");
			CountTag = TEXT("3/3");
			Sub = TEXT("The ring comes alive");
		}
		else if (bWorkshopPrimary)
		{
			Title = TEXT("Weaver's workshop");
			CountTag.Reset();
			if (bInLoomRange)
			{
				const FStringView CharKey = Keys.Get(ECalBind::Character);
				Sub = bProfileMode
					? FString::Printf(TEXT("At the loom  \u00B7  [%.*s] style"), CharKey.Len(), CharKey.GetData())
					: FString::Printf(TEXT("At the loom  \u00B7  [%.*s] fit gear"), CharKey.Len(), CharKey.GetData());
			}
			else
			{
				Sub = FString::Printf(TEXT("Loom terrace  \u00B7  %d m"), LoomMeters);
				bDrawSubBearing = true;
				SubBearingDir = LoomBearing;
				bSubOffscreen = !bLoomOnScreen;
			}
		}
		else
		{
			Title = TEXT("Wake the relays");
			CountTag = FString::Printf(TEXT("%d/3"), Awakened);
			const FString BeaconLabel = Trail.GoalName.IsEmpty() ? FString(TEXT("Next beacon")) : Trail.GoalName;
			if (WakeFeedback > 0.25f && Awakened > 0)
			{
				Sub = FString::Printf(TEXT("Beacon lit  \u00B7  %s  \u00B7  %d m"), *BeaconLabel, GoalMeters);
			}
			else
			{
				Sub = FString::Printf(TEXT("%s  \u00B7  %d m"), *BeaconLabel, GoalMeters);
			}
			bDrawSubBearing = true;
			SubBearingDir = GoalBearing;
			bSubOffscreen = !bGoalOnScreen;
		}

		const float TitlePt = 12.6f * S;
		const float CountPt = 12.2f * S;
		const float SubPt = 10.4f * S;
		const float Sub2Pt = 9.4f * S;

		const FVector2D TitleSz = Text.Measure(Title, TitlePt, EWeight::Bold, 0.35f * S);
		const FVector2D CountSz = Text.Measure(CountTag, CountPt, EWeight::Bold, 0.5f * S);
		const FVector2D SubSz = Text.Measure(Sub, SubPt, EWeight::Regular, 0.2f * S);

		FString WorkshopSubLine;
		FVector2D WorkshopSubSz = FVector2D::ZeroVector;
		if (bWorkshopSub)
		{
			WorkshopSubLine = FString::Printf(TEXT("Weaver's workshop  \u00B7  %d m"), LoomMeters);
			WorkshopSubSz = Text.Measure(WorkshopSubLine, Sub2Pt, EWeight::Regular, 0.15f * S);
		}

		const float TopRowW = static_cast<float>(TitleSz.X)
			+ (CountTag.IsEmpty() ? 0.f : (12.f * S + static_cast<float>(CountSz.X)));
		const float MidRowW = static_cast<float>(SubSz.X) + (bDrawSubBearing ? 20.f * S : 0.f);
		const float BotRowW = bWorkshopSub ? (static_cast<float>(WorkshopSubSz.X) + 18.f * S) : 0.f;

		const float LeftIconW = 36.f * S;
		const float CardW = FMath::Min(ViewW * 0.45f, LeftIconW + FMath::Max3(TopRowW, MidRowW, BotRowW) + 18.f * S);
		const float CardH = (bWorkshopSub ? 74.f : 56.f) * S;

		const float PanelAlpha = bWorkshopPrimary ? 0.88f : 0.94f;
		const FLinearColor Accent = bTrailDone
			? (bShowRingCelebration ? P.TealBright : P.Amber)
			: FMath::Lerp(P.Amber, P.AmberBright, Glow);
		const FLinearColor BorderCol = Glow > 0.05f
			? FMath::Lerp(P.Hairline, bTrailDone ? P.TealBright : P.AmberBright, Glow * 0.80f)
			: P.Hairline;

		// Restrained slate-pine scrim fading gently toward the right so the sky/trees breathe
		B.AddChamferPanel(X, Y, CardW, CardH, 3.f * S, 9.f * S, 9.f * S, 3.f * S,
			WithAlpha(P.ScrimDark, PanelAlpha), WithAlpha(P.ScrimVeil, PanelAlpha),
			WithAlpha(BorderCol, PanelAlpha), FMath::Max(1.f, 1.05f * S));

		// Subtle vertical accent rule on left edge
		B.AddRect(X, Y + 5.f * S, 2.4f * S, CardH - 10.f * S, WithAlpha(Accent, PanelAlpha * (0.78f + 0.22f * Glow)));

		// Left emblem: loom when guiding to workshop after trail, beacon otherwise
		const FVector2D EmblemC(X + 19.f * S, Y + 22.f * S);
		if (bWorkshopPrimary)
		{
			DrawLoomGlyph(B, EmblemC, 8.2f * S, WithAlpha(P.IvorySoft, PanelAlpha), WithAlpha(P.Amber, PanelAlpha));
		}
		else
		{
			DrawBeaconGlyph(B, EmblemC, (8.4f + 1.0f * Glow) * S,
				WithAlpha(bTrailDone ? P.TealBright : P.IvorySoft, PanelAlpha),
				WithAlpha(bTrailDone ? P.TealBright : FMath::Lerp(P.Amber, P.AmberBright, Glow), PanelAlpha));
		}

		// Quiet 3-beacon pip strip tucked along lower left
		const float PipY = Y + 46.f * S;
		const float PipStartX = X + 12.f * S;
		const float PipStep = 7.0f * S;
		for (int32 I = 0; I < 3; ++I)
		{
			const FVector2D PipC(PipStartX + I * PipStep, PipY);
			const bool bLit = (I < Awakened);
			const bool bJustLit = (bLit && I == Awakened - 1 && Glow > 0.05f);
			if (bLit)
			{
				const FLinearColor PipCol = bTrailDone ? P.TealBright : P.AmberBright;
				B.AddDiamond(PipC, (bJustLit ? (2.6f + 0.9f * Glow) : 2.3f) * S, WithAlpha(PipCol, PanelAlpha));
			}
			else
			{
				B.AddDiamondOutline(PipC, 2.1f * S, FMath::Max(0.95f, 1.0f * S), WithAlpha(P.HairlineHi, PanelAlpha * 0.85f));
			}
		}

		// Directional bearing dart inline with distance (brightens when target is offscreen)
		const float TextX = X + LeftIconW;
		const float SubY = Y + 34.f * S;
		if (bDrawSubBearing)
		{
			const FVector2D DartC(TextX + static_cast<float>(SubSz.X) + 11.f * S, SubY);
			const FLinearColor DartCol = bSubOffscreen
				? (bWorkshopPrimary ? P.Amber : P.AmberBright)
				: WithAlpha(P.IvorySoft, 0.78f);
			if (bSubOffscreen)
			{
				B.AddArc(DartC, 6.4f * S, 0.f, 360.f, 14, FMath::Max(0.9f, 1.0f * S), WithAlpha(P.Amber, 0.42f * PanelAlpha));
			}
			B.AddBearingDart(DartC, SubBearingDir, (bSubOffscreen ? 4.8f : 4.2f) * S, WithAlpha(DartCol, PanelAlpha), WithAlpha(P.Shadow, PanelAlpha));
		}

		if (bWorkshopSub)
		{
			const float Sub2Y = Y + 56.f * S;
			const FVector2D LoomDartC(TextX + static_cast<float>(WorkshopSubSz.X) + 10.f * S, Sub2Y);
			B.AddBearingDart(LoomDartC, LoomBearing, 3.8f * S, WithAlpha(bLoomOnScreen ? P.IvoryMuted : P.Amber, 0.90f), WithAlpha(P.Shadow, 0.75f));
		}

		B.Flush(Text.Canvas);

		const float TitleY = Y + 15.f * S;
		Text.Draw(Title, TextX, TitleY, TitlePt,
			WithAlpha(bShowRingCelebration ? P.TealBright : P.Ivory, PanelAlpha),
			EWeight::Bold, 0.f, 0.5f, 0.35f * S, 0.80f);
		Text.Draw(CountTag, TextX + static_cast<float>(TitleSz.X) + 10.f * S, TitleY, CountPt,
			WithAlpha(bTrailDone ? P.TealBright : FMath::Lerp(P.Amber, P.AmberBright, Glow), PanelAlpha),
			EWeight::Bold, 0.f, 0.5f, 0.5f * S, 0.82f);
		Text.Draw(Sub, TextX, SubY, SubPt,
			WithAlpha(WakeFeedback > 0.25f ? P.AmberBright : P.IvorySoft, PanelAlpha),
			EWeight::Regular, 0.f, 0.5f, 0.2f * S, 0.82f);

		if (bWorkshopSub)
		{
			Text.Draw(WorkshopSubLine, TextX, Y + 56.f * S, Sub2Pt, WithAlpha(P.IvoryMuted, 0.92f),
				EWeight::Regular, 0.f, 0.5f, 0.15f * S, 0.75f);
		}

		return Y + CardH;
	}

	/**
	 * Restrained world-space & offscreen edge waypoint for the next sleeping relay beacon.
	 * Draws nothing once all 3 beacons are awakened (per RelayLandmark.h).
	 */
	static void DrawTrailWaypoint(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const FCalyxTrailView& Trail, const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float PadX, float PadY, float S, float Now, bool bProfileMode = false,
		bool bOnCompass = false)
	{
		if (Trail.Awakened >= 3)
		{
			return;
		}

		const FPalette& P = Colors();
		const float Dist2D = static_cast<float>(FVector::Dist2D(PlayerLoc, Trail.Goal));
		if (Dist2D < 260.f)
		{
			return; // Already standing beside the beacon
		}
		const int32 Meters = FMath::Max(1, FMath::RoundToInt(Dist2D / 100.f));

		const float InsetX = PadX + 26.f * S;
		const float InsetY = PadY + 26.f * S;
		FVector2D ScreenPos = FVector2D::ZeroVector;
		const bool bOnScreen = IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Trail.Goal, ViewW, ViewH, FMath::Min(InsetX, InsetY), ScreenPos);

		if (bOnScreen)
		{
			// Featherweight diamond over the distant sleeping beacon; fades gently as you walk right up to it
			const float NearFade = FMath::SmoothStep(320.f, 750.f, Dist2D);
			const float Pulse = 0.78f + 0.22f * FMath::Sin(Now * 2.4f);
			const float Alpha = NearFade * 0.86f;
			if (Alpha <= 0.03f)
			{
				return;
			}
			const float R = (5.4f + 0.8f * Trail.Pulse) * S;
			B.AddBackedDiamondOutline(ScreenPos, R, FMath::Max(1.1f, 1.25f * S), WithAlpha(P.AmberBright, Alpha * Pulse), WithAlpha(P.Shadow, Alpha * 0.80f));
			B.AddDiamond(ScreenPos, 1.9f * S, WithAlpha(P.Ivory, Alpha));
			B.Flush(Text.Canvas);

			if (Dist2D > 900.f)
			{
				const FString DistStr = FString::Printf(TEXT("%d m"), Meters);
				Text.Draw(DistStr, static_cast<float>(ScreenPos.X), static_cast<float>(ScreenPos.Y) + 12.f * S,
					9.0f * S, WithAlpha(P.IvorySoft, Alpha * 0.92f), EWeight::Bold, 0.5f, 0.f, 0.3f * S, 0.85f);
			}
			return;
		}

		if (bOnCompass) return;

		// Keep a bearing at the screen edge when the compass is disabled.
		const FVector2D Center(ViewW * 0.5, ViewH * 0.5);
		FVector2D Dir = HorizontalBearing2D(PlayerLoc, Trail.Goal, CamFwd);
		const FVector Delta = Trail.Goal - CamLoc;
		if (FVector::DotProduct(Delta, CamFwd) > 20.f)
		{
			const FVector Raw = Hud->Project(Trail.Goal, true);
			if (Raw.Z > 0.f && FMath::IsFinite(Raw.X) && FMath::IsFinite(Raw.Y))
			{
				const FVector2D ToRaw(Raw.X - Center.X, Raw.Y - Center.Y);
				if (ToRaw.SizeSquared() > 16.0)
				{
					Dir = ToRaw.GetSafeNormal();
				}
			}
		}

		const float HalfW = FMath::Max(80.f, ViewW * 0.5f - PadX - 42.f * S);
		const float HalfH = FMath::Max(60.f, ViewH * 0.5f - PadY - 48.f * S);
		// Intersect ray from center with rounded-box safe perimeter
		const float ScaleX = FMath::Abs(Dir.X) > 0.001 ? HalfW / FMath::Abs(static_cast<float>(Dir.X)) : BIG_NUMBER;
		const float ScaleY = FMath::Abs(Dir.Y) > 0.001 ? HalfH / FMath::Abs(static_cast<float>(Dir.Y)) : BIG_NUMBER;
		const float EdgeT = FMath::Min(ScaleX, ScaleY);
		FVector2D Anchor = Center + Dir * EdgeT;
		// Keep clear of top-left exploration card & optional hunt prompt
		const float TopLeftClearY = PadY + (bProfileMode ? 190.f : 114.f) * S;
		if (Anchor.X < ViewW * 0.36f && Anchor.Y < TopLeftClearY)
		{
			Anchor.Y = TopLeftClearY;
		}
		// Keep clear of lower-left passive/open chat feed (Padding 28,124; width 392) + vitals + mantle chip
		const float ChatClearRightX = PadX + 436.f * S;
		const float ChatClearTopY = FMath::Max(TopLeftClearY + 34.f * S, ViewH - 340.f * S);
		if (Anchor.X < ChatClearRightX && Anchor.Y > ChatClearTopY)
		{
			if (FMath::Abs(Dir.X) >= FMath::Abs(Dir.Y) * 0.45f)
			{
				Anchor.Y = ChatClearTopY;
			}
			else
			{
				Anchor.X = ChatClearRightX;
			}
		}
		// Keep clear of bottom-right combat dock
		const float DockClearLeftX = ViewW - PadX - (bProfileMode ? 452.f : 405.f) * S;
		const float DockClearTopY = ViewH - PadY - 96.f * S;
		if (Anchor.X > DockClearLeftX && Anchor.Y > DockClearTopY)
		{
			if (FMath::Abs(Dir.X) >= FMath::Abs(Dir.Y) * 0.45f)
			{
				Anchor.Y = DockClearTopY;
			}
			else
			{
				Anchor.X = DockClearLeftX;
			}
		}

		const FString DistStr = FString::Printf(TEXT("%d m"), Meters);
		const float Pt = 9.0f * S;
		const FVector2D DistSz = Text.Measure(DistStr, Pt, EWeight::Bold, 0.3f * S);
		const float PillW = static_cast<float>(DistSz.X) + 14.f * S;
		const float PillH = 18.f * S;

		float PillX = FMath::Clamp(static_cast<float>(Anchor.X) - PillW * 0.5f, PadX + 12.f * S, ViewW - PadX - 12.f * S - PillW);
		float PillY = FMath::Clamp(static_cast<float>(Anchor.Y) - PillH * 0.5f, PadY + 12.f * S, ViewH - PadY - 12.f * S - PillH);
		// Final guard ensuring neither the pill nor its directional dart enters the lower-left chat zone
		if (PillX < ChatClearRightX - 12.f * S && PillY + PillH + 10.f * S > ChatClearTopY)
		{
			if (FMath::Abs(Dir.X) >= FMath::Abs(Dir.Y) * 0.45f)
			{
				PillY = FMath::Max(TopLeftClearY, ChatClearTopY - PillH - 10.f * S);
			}
			else
			{
				PillX = FMath::Min(ViewW - PadX - 12.f * S - PillW, ChatClearRightX);
			}
		}
		const FVector2D PillCenter(PillX + PillW * 0.5f, PillY + PillH * 0.5f);
		// Attach directional dart cleanly to the outer rim of the distance pill
		const float RimX = PillW * 0.5f + 6.5f * S;
		const float RimY = PillH * 0.5f + 6.5f * S;
		const float DartDist = FMath::Min(
			FMath::Abs(Dir.X) > 0.01 ? RimX / FMath::Abs(static_cast<float>(Dir.X)) : BIG_NUMBER,
			FMath::Abs(Dir.Y) > 0.01 ? RimY / FMath::Abs(static_cast<float>(Dir.Y)) : BIG_NUMBER);
		const FVector2D DartPos = PillCenter + Dir * DartDist;

		B.AddChamferPanel(PillX, PillY, PillW, PillH, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
			WithAlpha(P.ScrimDark, 0.86f), WithAlpha(P.ScrimSoft, 0.86f),
			WithAlpha(P.Amber, 0.55f), FMath::Max(1.f, 1.0f * S));
		B.AddBearingDart(DartPos, Dir, 5.8f * S, P.AmberBright, P.Shadow);
		B.Flush(Text.Canvas);

		Text.Draw(DistStr, PillCenter.X, PillCenter.Y, Pt, P.Ivory, EWeight::Bold, 0.5f, 0.5f, 0.3f * S, 0.80f);
	}

	/**
	 * Separate compact hunt prompt shown ONLY when a Scrap-Hound is close/engaged/claimable
	 * (or when mantle was just acquired and not yet worn). Never overwhelms peaceful exploration.
	 */
	static void DrawSeparateHuntPrompt(FTriBatch& B, const FTextDrawer& Text, const FHudState& State,
		float PadX, float TopY, float ViewW, float S, float Now,
		int32 HuntStage, bool bDangerWindup, bool bProfileMode = false)
	{
		// HuntStage: -1=hidden, 0=Hunt(jaw intact), 1=Finish(jaw broken), 2=Claim, 3=Equip
		if (HuntStage < 0 || HuntStage > 3)
		{
			return;
		}

		const FPalette& P = Colors();
		const float Shimmer = FMath::Clamp(1.f - (Now - State.HuntStageTime) / 0.55f, 0.f, 1.f);
		const float DangerPulse = bDangerWindup ? (0.65f + 0.35f * FMath::Sin(Now * 12.f)) : 0.f;

		FString Title;
		FString Sub;
		FLinearColor Accent = P.Amber;

		if (bDangerWindup && (HuntStage == 0 || HuntStage == 1))
		{
			const FStringView DodgeKey = State.Keys.Get(ECalBind::Dodge);
			Title = TEXT("INCOMING LUNGE");
			Sub   = FString::Printf(TEXT("[%.*s] Dodge now"), DodgeKey.Len(), DodgeKey.GetData());
			Accent = P.EmberBright;
		}
		else
		{
			const FStringView DodgeKey = State.Keys.Get(ECalBind::Dodge);
			const FStringView ActKey = State.Keys.Get(ECalBind::Interact);
			switch (HuntStage)
			{
			case 0:
				Title = TEXT("SCRAP-HOUND");
				Sub   = FString::Printf(TEXT("Break jaw weakpoint  \u00B7  [%.*s] dodge"), DodgeKey.Len(), DodgeKey.GetData());
				Accent = P.Amber;
				break;
			case 1:
				Title = TEXT("JAW BROKEN");
				Sub   = TEXT("Press the strike");
				Accent = P.TealBright;
				break;
			case 2:
				Title = TEXT("SCRAP-HOUND DOWN");
				Sub   = bProfileMode
					? FString::Printf(TEXT("Approach  \u00B7  [%.*s] salvage"), ActKey.Len(), ActKey.GetData())
					: FString::Printf(TEXT("Approach  \u00B7  [%.*s] claim mantle"), ActKey.Len(), ActKey.GetData());
				Accent = P.AmberBright;
				break;
			default:
				Title = TEXT("SALVAGED MANTLE");
				Sub   = FString::Printf(TEXT("[%.*s] wear mantle"), ActKey.Len(), ActKey.GetData());
				Accent = P.TealBright;
				break;
			}
		}

		const float TitlePt = 10.6f * S;
		const float SubPt = 9.8f * S;
		const FVector2D TitleSz = Text.Measure(Title, TitlePt, EWeight::Bold, 1.0f * S);
		const FVector2D SubSz = Text.Measure(Sub, SubPt, EWeight::Regular, 0.2f * S);

		const float CardW = FMath::Min(ViewW * 0.44f, static_cast<float>(FMath::Max(TitleSz.X, SubSz.X)) + 38.f * S);
		const float CardH = 44.f * S;
		const float X = PadX;
		const float Y = TopY;

		const FLinearColor BorderCol = bDangerWindup
			? FMath::Lerp(P.Ember, P.EmberBright, DangerPulse)
			: FMath::Lerp(P.Hairline, Accent, 0.32f + 0.45f * Shimmer);

		B.AddChamferPanel(X, Y, CardW, CardH, 2.f * S, 7.f * S, 7.f * S, 2.f * S,
			WithAlpha(P.ScrimDark, 0.90f), WithAlpha(P.ScrimSoft, 0.84f),
			BorderCol, FMath::Max(1.f, (bDangerWindup ? 1.4f : 1.05f) * S));

		B.AddRect(X, Y + 4.f * S, 2.4f * S, CardH - 8.f * S, Accent);
		B.AddDiamond(FVector2D(X + 13.f * S, Y + 14.f * S), (3.4f + 0.8f * Shimmer) * S, Accent);
		B.Flush(Text.Canvas);

		const float TextX = X + 24.f * S;
		Text.Draw(Title, TextX, Y + 13.f * S, TitlePt,
			bDangerWindup ? P.EmberBright : (HuntStage == 2 ? P.AmberBright : P.Ivory),
			EWeight::Bold, 0.f, 0.5f, 1.0f * S, 0.82f);
		Text.Draw(Sub, TextX, Y + 30.f * S, SubPt,
			bDangerWindup ? P.Ivory : P.IvorySoft,
			EWeight::Regular, 0.f, 0.5f, 0.2f * S, 0.82f);
	}

	// ------------------------------------------------------------------ HUD sections: vitals, weapons, combat safety

	static void DrawPlayerVitals(FTriBatch& B, const FTextDrawer& Text, const FHudState& State,
		float PadX, float BottomAnchorY, float S, float Now,
		int32 Hp, bool bHasMantle, bool bEquipped, bool bDodging, bool bInvulnerable,
		float Stamina01, bool bExhausted, float StaminaAlpha, bool bGuarding, float ShieldLeft, bool bInDome,
		bool bDowned = false, bool bBeingRevived = false, bool bRescuing = false, float RescueTimeLeft = 0.f,
		const UCalyxSupportComponent* Support = nullptr)
	{
		const FPalette& P = Colors();
		const int32 SupportShield = Support ? FMath::Max(0, Support->Shield()) : 0;
		const float SupportShieldRem = Support ? FMath::Max(0.f, Support->ShieldRemaining()) : 0.f;
		const float BeaconRem = Support ? FMath::Max(0.f, Support->BeaconRemaining()) : 0.f;
		const bool bShowStamina = (StaminaAlpha > 0.03f);
		const bool bProtected = bInvulnerable || bInDome || (ShieldLeft > 0.05f) || (SupportShield > 0);
		const float BarW = 198.f * S;
		const float BarH = 7.2f * S;
		const float StamH = 3.6f * S;
		const float PanelW = BarW + 30.f * S;
		const float PanelH = (bShowStamina ? 52.f : 44.f) * S;
		const float X = PadX;
		const float Y = BottomAnchorY - PanelH;

		const float HpFrac = FMath::Clamp(State.PlayerShownHp / 100.f, 0.f, 1.f);
		const float GhostFrac = FMath::Clamp(State.PlayerGhostHp / 100.f, HpFrac, 1.f);
		const bool bLow = (Hp > 0 && Hp <= 30);
		const bool bDead = (Hp <= 0);
		const float HurtFlash = FMath::Clamp(1.f - (Now - State.PlayerHurtTime) / 0.42f, 0.f, 1.f);
		const float LowPulse = bLow ? (0.5f + 0.5f * FMath::Sin(Now * 5.2f)) : 0.f;
		const float ExhaustPulse = bExhausted ? (0.55f + 0.45f * FMath::Sin(Now * 7.0f)) : 0.f;

		// Optional Mantle Clasp chip perched cleanly above vitals once claimed (kept well below 124px chat line)
		float AilmentStartX = X;
		if (bHasMantle)
		{
			const float ChipH = 23.f * S;
			const float ChipY = Y - ChipH - 6.f * S;
			const FString Label = bEquipped ? TEXT("MANTLE ON") : TEXT("MANTLE OFF");
			const FStringView ActKey = State.Keys.Get(ECalBind::Interact);
			const float LabelPt = 9.4f * S;
			const FVector2D LabelSz = Text.Measure(Label, LabelPt, EWeight::Bold, 0.8f * S);
			const float KeyW = MeasureKeycapWidth(Text, ActKey, S * 0.90f);
			const float ChipW = KeyW + 30.f * S + static_cast<float>(LabelSz.X) + 12.f * S;
			const FLinearColor ChipBorder = bEquipped ? WithAlpha(P.TealBright, 0.68f) : WithAlpha(P.AmberBright, 0.65f);
			AilmentStartX = X + ChipW + 6.f * S;

			B.AddChamferPanel(X, ChipY, ChipW, ChipH, 5.f * S, 3.f * S, 5.f * S, 3.f * S,
				P.ScrimDark, WithAlpha(P.ScrimDark, 0.90f), ChipBorder, FMath::Max(1.f, 1.1f * S));
			DrawMantleGlyph(B, FVector2D(X + KeyW + 17.f * S, ChipY + ChipH * 0.5f), 6.6f * S,
				bEquipped ? P.Ivory : P.IvorySoft, bEquipped ? P.TealBright : P.AmberBright);
			B.Flush(Text.Canvas);

			DrawKeycap(B, Text, ActKey, X + 4.f * S, ChipY + ChipH * 0.5f, S * 0.90f,
				bEquipped ? WithAlpha(P.TealBright, 0.82f) : WithAlpha(P.AmberBright, 0.85f), P.Ivory);
			Text.Draw(Label, X + KeyW + 29.f * S, ChipY + ChipH * 0.5f, LabelPt,
				bEquipped ? P.TealBright : P.AmberBright, EWeight::Bold, 0.f, 0.5f, 0.8f * S, 0.82f);
		}

		// Main vitals + stamina chamfered frame
		FLinearColor BorderCol = P.Hairline;
		if (HurtFlash > 0.01f)
		{
			BorderCol = FMath::Lerp(BorderCol, P.EmberBright, HurtFlash * 0.85f);
		}
		else if (bProtected || bGuarding)
		{
			BorderCol = WithAlpha(P.TealBright, 0.78f);
		}
		else if (State.DodgeAlpha > 0.05f)
		{
			BorderCol = FMath::Lerp(BorderCol, P.TealBright, State.DodgeAlpha * 0.75f);
		}
		else if (bLow)
		{
			BorderCol = FMath::Lerp(P.Ember, P.EmberBright, LowPulse * 0.6f);
		}

		B.AddChamferPanel(X, Y, PanelW, PanelH, 8.f * S, 2.f * S, 8.f * S, 2.f * S,
			P.ScrimDark, WithAlpha(P.ScrimSoft, 0.85f), BorderCol, FMath::Max(1.f, 1.1f * S));

		B.AddRect(X + 9.f * S, Y, 22.f * S, FMath::Max(1.5f, 1.7f * S),
			bLow || bDead ? P.Ember : (bProtected || bGuarding || State.DodgeAlpha > 0.1f ? P.TealBright : P.Teal));

		const float BarX = X + 18.f * S;
		const float BarY = Y + 25.f * S;
		const FVector2D VesselC(X + 10.f * S, BarY + BarH * 0.5f);
		B.AddDiamond(VesselC, 3.3f * S, bDead ? P.IvoryMuted : (bLow ? P.EmberBright : P.TealBright));

		B.AddRect(BarX, BarY, BarW, BarH, P.Well);

		if (GhostFrac > HpFrac + 0.002f)
		{
			B.AddRect(BarX + BarW * HpFrac, BarY, BarW * (GhostFrac - HpFrac), BarH, WithAlpha(P.AmberBright, 0.68f));
		}

		if (HpFrac > 0.001f)
		{
			const FLinearColor FillL = bLow ? P.EmberDeep : P.TealDeep;
			const FLinearColor FillR = bLow ? FMath::Lerp(P.Ember, P.EmberBright, LowPulse) : FMath::Lerp(P.Teal, P.TealBright, 0.55f);
			B.AddRectGradH(BarX, BarY, BarW * HpFrac, BarH, FillL, FillR);
			B.AddRect(BarX + BarW * HpFrac - FMath::Max(1.4f, 1.6f * S), BarY, FMath::Max(1.4f, 1.6f * S), BarH,
				WithAlpha(P.Ivory, 0.78f));
		}

		// Timed absorb Shield overlay along upper half of HP track (Mender Revive Beacon shield)
		if (SupportShield > 0 && !bDead)
		{
			const float ShieldFrac = FMath::Clamp(static_cast<float>(SupportShield) / 100.f, 0.08f, 1.f);
			const float ShieldH = FMath::Max(2.2f, BarH * 0.44f);
			B.AddRectGradH(BarX, BarY, BarW * ShieldFrac, ShieldH, WithAlpha(P.Teal, 0.88f), WithAlpha(P.TealBright, 0.96f));
			B.AddRect(BarX + BarW * ShieldFrac - FMath::Max(1.2f, 1.4f * S), BarY, FMath::Max(1.2f, 1.4f * S), ShieldH, WithAlpha(P.Ivory, 0.90f));
		}

		for (int32 Q = 1; Q <= 3; ++Q)
		{
			const float NX = BarX + BarW * (Q * 0.25f);
			B.AddRect(NX, BarY, FMath::Max(1.f, 1.0f * S), BarH, WithAlpha(P.Well, 0.55f));
		}

		const FVector2D TrackBox[4] = {
			FVector2D(BarX, BarY), FVector2D(BarX + BarW, BarY),
			FVector2D(BarX + BarW, BarY + BarH), FVector2D(BarX, BarY + BarH)
		};
		B.AddPolyline(TrackBox, 4, true, FMath::Max(1.f, (bProtected ? 1.35f : 1.0f) * S),
			bProtected ? WithAlpha(P.TealBright, 0.85f) : P.Hairline);

		// Real server-synced Stamina strip (economizes smoothly when full & exploring)
		if (bShowStamina)
		{
			const float StamY = BarY + BarH + 5.5f * S;
			const float ClampedStam = FMath::Clamp(Stamina01, 0.f, 1.f);
			B.AddRect(BarX, StamY, BarW, StamH, WithAlpha(P.Well, StaminaAlpha * 0.92f));
			if (ClampedStam > 0.004f)
			{
				const FLinearColor SL = bExhausted ? P.EmberDeep : SRGB(148, 128, 78);
				const FLinearColor SR = bExhausted ? FMath::Lerp(P.Ember, P.EmberBright, ExhaustPulse) : SRGB(238, 224, 178);
				B.AddRectGradH(BarX, StamY, BarW * ClampedStam, StamH, WithAlpha(SL, StaminaAlpha), WithAlpha(SR, StaminaAlpha));
			}
			// 25% dodge cost / exhausted recovery threshold notch
			const float RollNotchX = BarX + BarW * (CalyxCombatConstants::RollStaminaCost / CalyxCombatConstants::MaxStamina);
			B.AddRect(RollNotchX, StamY, FMath::Max(1.f, 1.2f * S), StamH, WithAlpha(P.Ivory, StaminaAlpha * 0.55f));
		}

		B.Flush(Text.Canvas);

		const float TopRowY = Y + 13.f * S;
		FString StatusText;
		FLinearColor StatusCol = P.IvorySoft;
		if (bBeingRevived)
		{
			StatusText = FString::Printf(TEXT("REVIVING %.1fs"), RescueTimeLeft);
			StatusCol = P.TealBright;
		}
		else if (bDowned)
		{
			if (BeaconRem > 0.05f)
			{
				StatusText = FString::Printf(TEXT("BEACON %.1fs"), BeaconRem);
				StatusCol = P.TealBright;
			}
			else
			{
				StatusText = FString::Printf(TEXT("DOWNED %.0fs"), FMath::CeilToFloat(RescueTimeLeft));
				StatusCol = P.EmberBright;
			}
		}
		else if (bDead)
		{
			StatusText = TEXT("FALLEN");
			StatusCol = P.EmberBright;
		}
		else if (bRescuing)
		{
			StatusText = FString::Printf(TEXT("REVIVING %.1fs"), RescueTimeLeft);
			StatusCol = P.TealBright;
		}
		else if (bInvulnerable)
		{
			StatusText = TEXT("SHIELDED");
			StatusCol = P.TealBright;
		}
		else if (bDodging || State.DodgeAlpha > 0.25f)
		{
			StatusText = TEXT("EVADE");
			StatusCol = P.TealBright;
		}
		else if (bGuarding)
		{
			StatusText = TEXT("GUARDING");
			StatusCol = P.TealBright;
		}
		else if (bInDome)
		{
			StatusText = TEXT("AEGIS DOME");
			StatusCol = P.TealBright;
		}
		else if (SupportShield > 0 && SupportShieldRem > 0.05f)
		{
			StatusText = FString::Printf(TEXT("SHIELD %.1fs"), SupportShieldRem);
			StatusCol = P.TealBright;
		}
		else if (ShieldLeft > 0.05f)
		{
			StatusText = FString::Printf(TEXT("SHIELD %.1fs"), ShieldLeft);
			StatusCol = P.TealBright;
		}
		else if (bExhausted)
		{
			StatusText = TEXT("EXHAUSTED");
			StatusCol = FMath::Lerp(P.Ember, P.EmberBright, ExhaustPulse);
		}
		else
		{
			StatusText = TEXT("VITALITY");
		}
		Text.Draw(StatusText, BarX, TopRowY, 9.4f * S, StatusCol, EWeight::Bold, 0.f, 0.5f, 1.0f * S);

		const FString HpNum = FString::Printf(TEXT("%d"), FMath::Clamp(Hp, 0, 100));
		const FLinearColor NumCol = bDead ? P.Ember : (bLow ? P.EmberBright : P.Ivory);
		const FVector2D HpSz = Text.Draw(HpNum, BarX + BarW, TopRowY - 0.5f * S, 13.2f * S, NumCol, EWeight::Bold, 1.f, 0.5f, 0.4f * S);
		if (SupportShield > 0 && !bDead)
		{
			Text.Draw(FString::Printf(TEXT("+%d"), SupportShield), BarX + BarW - static_cast<float>(HpSz.X) - 5.f * S, TopRowY - 0.5f * S,
				9.8f * S, P.TealBright, EWeight::Bold, 1.f, 0.5f, 0.25f * S, 0.80f);
		}

		if (Support && Support->HasAnyAilment() && !bDead)
		{
			DrawPlayerAilmentStrip(B, Text, Support, AilmentStartX, Y - 6.f * S, S, Now);
		}
	}

	/** Directional incoming damage arc + offscreen threat arc (Hound lunge / Automaton pulse / Bull cast) around the reticle. */
	static void DrawBattleSafetyArcs(FTriBatch& B, const UHuntPlayerComponent* HuntComp,
		const FVector& CamFwd, const FVector& PlayerLoc,
		float CenterX, float CenterY, float S, float Now,
		bool bHasOffscreenWindup, const FVector& OffscreenThreatLoc, float OffscreenWindup, bool bOffscreenGold = false)
	{
		const FPalette& P = Colors();
		const FVector2D C(CenterX, CenterY);

		// 1) Recent incoming hit direction from authoritative MulticastDamaged
		if (HuntComp && HuntComp->LastHitTime > 0.f)
		{
			const float HurtAge = Now - HuntComp->LastHitTime;
			if (HurtAge >= 0.f && HurtAge < 0.65f && !HuntComp->LastDamageDir.IsNearlyZero())
			{
				const float Alpha = (1.f - HurtAge / 0.65f) * 0.88f;
				const FVector2D Dir = HorizontalBearing2D(FVector::ZeroVector, HuntComp->LastDamageDir, CamFwd);
				const float Deg = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Dir.Y), static_cast<float>(Dir.X)));
				B.AddArc(C, 54.f * S, Deg - 22.f, Deg + 22.f, 12, FMath::Max(2.2f, 3.0f * S), WithAlpha(P.EmberBright, Alpha));
				B.AddBearingDart(C + Dir * (62.f * S), Dir, 5.2f * S, WithAlpha(P.EmberBright, Alpha), WithAlpha(P.Shadow, Alpha * 0.75f));
			}
		}

		// 2) Offscreen telegraph warning (ember for danger, gold for Foundry stack/soak ring)
		if (bHasOffscreenWindup && OffscreenWindup > 0.12f)
		{
			const FVector2D Dir = HorizontalBearing2D(PlayerLoc, OffscreenThreatLoc, CamFwd);
			const float Deg = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Dir.Y), static_cast<float>(Dir.X)));
			const float Pulse = 0.65f + 0.35f * FMath::Sin(Now * 14.f);
			const float Alpha = FMath::Clamp(OffscreenWindup * 1.15f, 0.35f, 0.95f) * Pulse;
			const float R = (40.f + (1.f - OffscreenWindup) * 8.f) * S;
			const FLinearColor ArcCol = bOffscreenGold ? P.AmberBright : P.EmberBright;
			B.AddArc(C, R, Deg - 20.f, Deg + 20.f, 12, FMath::Max(2.0f, 2.6f * S), WithAlpha(ArcCol, Alpha));
			B.AddBearingDart(C + Dir * (R + 8.f * S), Dir, 5.4f * S, WithAlpha(ArcCol, Alpha), WithAlpha(P.Shadow, Alpha * 0.8f));
		}
	}

	static void DrawReticle(FTriBatch& B, const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat, const FHudState& State,
		float CenterX, float CenterY, float S, float Now,
		bool bOnEnemy, bool bOnWeakpoint, bool bPlayerDead,
		const UCalyxSupportComponent* Support = nullptr, bool bOnAlly = false, bool bTargetMarked = false)
	{
		if (bPlayerDead)
		{
			return;
		}

		const FPalette& P = Colors();
		const FVector2D C(CenterX, CenterY);
		const ECalyxWeapon Weapon = ResolveHeldWeapon(Me, Combat);
		const bool bSpear = (Weapon == ECalyxWeapon::Spear);
		const bool bBow = (Weapon == ECalyxWeapon::Bow);
		const bool bMaul = (Weapon == ECalyxWeapon::Maul);
		const bool bPulse = (Weapon == ECalyxWeapon::Pulse);
		const bool bMender = (Weapon == ECalyxWeapon::Mender);

		const float Aim = State.AimAlpha;
		const float DrawFrac = Combat ? Combat->Draw01() : (bBow ? FMath::Clamp(Me->PoseInput.Draw, 0.f, 1.f) : 0.f);
		const bool bZoomAim = Combat ? Combat->IsZoomAiming() : (bBow && Me->bAiming);
		const float GuardRaise = Combat ? Combat->GuardRaise01() : ((bSpear && Aim > 0.12f) ? Aim : 0.f);
		const bool bSecCharging = Combat ? Combat->IsSecondaryCharging() : false;
		const float SecCharge01 = Combat ? Combat->SecondaryCharge01() : 0.f;
		const bool bOverdrive = Combat ? Combat->IsOverdriveActive() : false;
		const ECalAction ActiveAct = Combat ? Combat->Action() : ECalAction::None;
		const bool bBeamConnected = Support && Support->IsBeamConnected();
		const bool bFullDraw = bBow && DrawFrac >= CalyxPacing::Get().FullDrawAt;
		const float Dodge = State.DodgeAlpha;
		const float Vis = FMath::Lerp(1.f, 0.45f, Dodge);

		const FLinearColor Back = SRGB(4, 9, 10, 0.82f * Vis);
		FLinearColor StrokeCol = P.Ivory;
		if (bOnWeakpoint)
		{
			StrokeCol = P.AmberBright;
		}
		else if (bOnEnemy)
		{
			StrokeCol = FMath::Lerp(P.Ivory, P.AmberBright, 0.55f);
		}
		else if (bMender && (bOnAlly || ActiveAct == ECalAction::HealBeam))
		{
			StrokeCol = P.TealBright;
		}
		else if (bFullDraw || GuardRaise > 0.25f || (bSecCharging && SecCharge01 >= 0.96f) || ActiveAct == ECalAction::Beam)
		{
			StrokeCol = P.TealBright;
		}
		StrokeCol = WithAlpha(StrokeCol, FMath::Lerp(0.68f, 0.98f, FMath::Max(Aim, (bOnEnemy || bOnAlly) ? 1.f : 0.f)) * Vis);

		float BaseGap = FMath::Lerp(7.2f, 5.8f, Aim);
		if (bBow)
		{
			BaseGap = bFullDraw ? 3.6f : FMath::Lerp(8.5f, 5.8f, Aim) - DrawFrac * 1.2f; // it snaps tight the moment the arrow is worth loosing
		}
		else if (bMaul)
		{
			BaseGap = FMath::Lerp(8.6f, 6.0f, SecCharge01);
		}
		else if (bPulse)
		{
			BaseGap = FMath::Lerp(7.8f, 5.2f, FMath::Max(SecCharge01, Aim * 0.5f));
		}
		else if (bMender)
		{
			BaseGap = bOnAlly ? 5.6f : 7.0f;
		}

		const float Gap = FMath::Max(3.6f, (BaseGap - (bOnEnemy ? 1.1f : 0.f)) * S);
		const float Len = FMath::Lerp(3.0f, (bBow || bPulse) ? 5.6f : 4.2f, FMath::Max(Aim, SecCharge01)) * S;
		const float Thick = FMath::Max(1.25f, 1.45f * S);

		B.AddBackedStroke(C + FVector2D(0.0, -Gap - Len), C + FVector2D(0.0, -Gap), Thick, StrokeCol, Back);
		B.AddBackedStroke(C + FVector2D(0.0,  Gap),       C + FVector2D(0.0,  Gap + Len), Thick, StrokeCol, Back);
		B.AddBackedStroke(C + FVector2D(-Gap - Len, 0.0), C + FVector2D(-Gap, 0.0), Thick, StrokeCol, Back);
		B.AddBackedStroke(C + FVector2D( Gap, 0.0),       C + FVector2D( Gap + Len, 0.0), Thick, StrokeCol, Back);

		// Bow draw tension arcs + subtle zoom corner brackets (2.0x zoom weakpoint cue)
		if (bBow && (DrawFrac > 0.04f || Aim > 0.15f))
		{
			const float ArcR = FMath::Lerp(16.8f, 11.8f, DrawFrac) * S;
			const float HalfSpan = FMath::Lerp(14.f, 48.f, FMath::Max(DrawFrac, Aim * 0.35f));
			const FLinearColor ArcCol = WithAlpha(bFullDraw ? P.TealBright : P.AmberBright, FMath::Clamp(FMath::Max(DrawFrac, Aim * 0.55f), 0.f, 0.94f) * Vis);
			B.AddArc(C, ArcR, -HalfSpan, HalfSpan, 10, FMath::Max(1.4f, 1.6f * S), ArcCol);
			B.AddArc(C, ArcR, 180.f - HalfSpan, 180.f + HalfSpan, 10, FMath::Max(1.4f, 1.6f * S), ArcCol);
			if (bFullDraw)
			{
				// The arcs close into a ring, which falls into place as the last of the draw comes in.
				const float In = FMath::SmoothStep(CalyxPacing::Get().FullDrawAt, 1.f, DrawFrac);
				const bool bSteady = Combat && Combat->IsSteadyDraw();
				B.AddArc(C, FMath::Lerp(19.f, ArcR / S, In) * S, 0.f, 360.f, 24, FMath::Max(1.6f, (bSteady ? 2.5f : 1.9f) * S), WithAlpha(bSteady ? P.Ivory : P.TealBright, FMath::Lerp(0.5f, 0.96f, In) * Vis));
			}
			if (bZoomAim)
			{
				const float ZR = 21.f * S;
				const FLinearColor ZoomCol = WithAlpha(P.IvorySoft, Aim * 0.55f * Vis);
				B.AddArc(C, ZR, -138.f, -122.f, 4, FMath::Max(1.0f, 1.15f * S), ZoomCol);
				B.AddArc(C, ZR, -58.f, -42.f, 4, FMath::Max(1.0f, 1.15f * S), ZoomCol);
				B.AddArc(C, ZR, 42.f, 58.f, 4, FMath::Max(1.0f, 1.15f * S), ZoomCol);
				B.AddArc(C, ZR, 122.f, 138.f, 4, FMath::Max(1.0f, 1.15f * S), ZoomCol);
			}
		}

		// Spear Kinetic Guard twin shield arcs + lower guard chevron
		if (bSpear && GuardRaise > 0.06f)
		{
			const float GuardR = FMath::Lerp(20.f, 14.5f, GuardRaise) * S;
			const float GuardSpan = FMath::Lerp(20.f, 54.f, GuardRaise);
			const FLinearColor GuardCol = WithAlpha(P.TealBright, GuardRaise * 0.90f * Vis);
			B.AddArc(C, GuardR, -GuardSpan, GuardSpan, 10, FMath::Max(1.5f, 1.85f * S), GuardCol);
			B.AddArc(C, GuardR, 180.f - GuardSpan, 180.f + GuardSpan, 10, FMath::Max(1.5f, 1.85f * S), GuardCol);
			const float CW = 7.5f * S;
			const float CY = 12.f * S;
			const float CD = 3.2f * S;
			B.AddBackedStroke(C + FVector2D(-CW, CY), C + FVector2D(0.0, CY + CD), Thick, GuardCol, WithAlpha(Back, GuardRaise));
			B.AddBackedStroke(C + FVector2D( CW, CY), C + FVector2D(0.0, CY + CD), Thick, GuardCol, WithAlpha(Back, GuardRaise));
		}

		// Shock-Maul charged Smash arcs, Whirlwind spin arcs, and subtle Overdrive ticks
		if (bMaul)
		{
			if (bSecCharging && SecCharge01 > 0.02f)
			{
				const float ChargeR = FMath::Lerp(18.f, 12.5f, SecCharge01) * S;
				const float Span = FMath::Lerp(18.f, 68.f, SecCharge01);
				const FLinearColor ChargeCol = WithAlpha(SecCharge01 >= 0.96f ? P.TealBright : P.AmberBright, 0.92f * Vis);
				B.AddArc(C, ChargeR, -90.f - Span, -90.f + Span, 12, FMath::Max(1.5f, 1.8f * S), ChargeCol);
				B.AddArc(C, ChargeR,  90.f - Span,  90.f + Span, 12, FMath::Max(1.5f, 1.8f * S), ChargeCol);
			}
			else if (ActiveAct == ECalAction::Whirlwind)
			{
				const float SpinDeg = FMath::Fmod(Now * 320.f, 360.f);
				const FLinearColor SpinCol = WithAlpha(P.AmberBright, 0.85f * Vis);
				B.AddArc(C, 14.5f * S, SpinDeg, SpinDeg + 75.f, 8, FMath::Max(1.4f, 1.7f * S), SpinCol);
				B.AddArc(C, 14.5f * S, SpinDeg + 180.f, SpinDeg + 255.f, 8, FMath::Max(1.4f, 1.7f * S), SpinCol);
			}
			if (bOverdrive)
			{
				const float Pulse = 0.65f + 0.35f * FMath::Sin(Now * 9.f);
				const float OR = 16.f * S;
				const FLinearColor OdCol = WithAlpha(P.TealBright, 0.72f * Pulse * Vis);
				B.AddArc(C, OR, -142.f, -128.f, 4, FMath::Max(1.1f, 1.3f * S), OdCol);
				B.AddArc(C, OR,  -52.f,  -38.f, 4, FMath::Max(1.1f, 1.3f * S), OdCol);
				B.AddArc(C, OR,   38.f,   52.f, 4, FMath::Max(1.1f, 1.3f * S), OdCol);
				B.AddArc(C, OR,  128.f,  142.f, 4, FMath::Max(1.1f, 1.3f * S), OdCol);
			}
		}

		// Pulse Staff charged Lob arcs & Overload Beam focus ring
		if (bPulse)
		{
			if (bSecCharging && SecCharge01 > 0.02f)
			{
				const float LobR = FMath::Lerp(17.5f, 11.5f, SecCharge01) * S;
				const float Span = FMath::Lerp(16.f, 54.f, SecCharge01);
				const FLinearColor LobCol = WithAlpha(SecCharge01 >= 0.96f ? P.AmberBright : P.EmberBright, 0.92f * Vis);
				B.AddArc(C, LobR, -Span, Span, 10, FMath::Max(1.4f, 1.65f * S), LobCol);
				B.AddArc(C, LobR, 180.f - Span, 180.f + Span, 10, FMath::Max(1.4f, 1.65f * S), LobCol);
			}
			else if (ActiveAct == ECalAction::Beam)
			{
				B.AddArc(C, 12.5f * S, 0.f, 360.f, 20, FMath::Max(1.4f, 1.65f * S), WithAlpha(P.TealBright, 0.88f * Vis));
			}
		}

		// Mender's Staff Heal Beam ring (brightens when locked onto an ally)
		if (bMender && ActiveAct == ECalAction::HealBeam)
		{
			const float RingAlpha = (bBeamConnected ? 0.94f : 0.56f) * Vis;
			B.AddArc(C, 13.f * S, 0.f, 360.f, 20, FMath::Max(1.3f, 1.55f * S), WithAlpha(P.TealBright, RingAlpha));
		}

		if (bOnWeakpoint)
		{
			const float DR = 9.5f * S;
			B.AddBackedDiamondOutline(C, DR, FMath::Max(1.2f, 1.35f * S), WithAlpha(P.AmberBright, 0.95f * Vis), Back);
			if (bTargetMarked)
			{
				B.AddDiamondOutline(C, DR + 3.2f * S, FMath::Max(1.0f, 1.15f * S), WithAlpha(P.AmberBright, 0.78f * Vis));
			}
		}

		if (Dodge > 0.04f)
		{
			const float ER = FMath::Lerp(10.f, 15.f, Dodge) * S;
			B.AddDiamondOutline(C, ER, FMath::Max(1.2f, 1.4f * S), WithAlpha(P.TealBright, Dodge * 0.78f));
		}

		const float HitAge = Now - State.HitConfirmTime;
		if (HitAge >= 0.f && HitAge < 0.24f)
		{
			const float T = HitAge / 0.24f;
			const float Alpha = (1.f - T) * (1.f - T);
			const float InR = (4.0f + T * 2.5f) * S;
			const float OutR = (State.bHitConfirmWeak ? 10.5f : 8.2f) * S + T * 3.0f * S;
			const FLinearColor HitCol = WithAlpha(State.bHitConfirmWeak ? P.AmberBright : P.Ivory, Alpha);
			const FLinearColor HitBack = WithAlpha(P.Shadow, Alpha * 0.85f);
			const float HT = FMath::Max(1.4f, (State.bHitConfirmWeak ? 2.0f : 1.55f) * S);
			const FVector2D Dirs[4] = {
				FVector2D( 0.7071, -0.7071), FVector2D( 0.7071,  0.7071),
				FVector2D(-0.7071,  0.7071), FVector2D(-0.7071, -0.7071)
			};
			for (const FVector2D& D : Dirs)
			{
				B.AddBackedStroke(C + D * InR, C + D * OutR, HT, HitCol, HitBack);
			}
		}

		const float DotR = (bOnWeakpoint ? 2.2f : 1.75f) * S;
		B.AddDiamond(C, DotR + 1.15f * S, Back);
		B.AddDiamond(C, DotR, bOnWeakpoint ? P.AmberBright : WithAlpha(P.Ivory, 0.96f * Vis));
	}

	template <typename AllocatorType>
	static void DrawDamagePopups(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const FVector& CamLoc, const FVector& CamFwd, float ViewW, float ViewH, float S, float Now,
		TArray<FDamagePop, AllocatorType>& Pops)
	{
		const FPalette& P = Colors();
		const bool bShowNumbers = (!Hud || !Hud->GetWorld()) ? true : CalyxPrefs::Get(Hud->GetWorld()).bNumbers;
		for (int32 I = Pops.Num() - 1; I >= 0; --I)
		{
			const FDamagePop& Pop = Pops[I];
			const float Age = Now - Pop.SpawnTime;
			const float Life = (Pop.bJawBreak || Pop.bEventBanner) ? 1.25f : (Pop.bWeak ? 1.05f : (Pop.bDot ? 0.72f : 0.85f));
			if (Age < 0.f || Age > Life)
			{
				Pops.RemoveAtSwap(I);
				continue;
			}
			if (!bShowNumbers && !Pop.bJawBreak && !Pop.bEventBanner)
			{
				continue;
			}

			const FProjPoint Pr = ProjectSafe(Hud, CamLoc, CamFwd, Pop.WorldAnchor, ViewW, ViewH, 60.f * S);
			if (!Pr.bValid)
			{
				continue;
			}

			const float T = Age / Life;
			const float EaseUp = 1.f - FMath::Pow(1.f - FMath::Clamp(T * 1.15f, 0.f, 1.f), 2.5f);
			const float BaseFade = (T < 0.58f) ? 1.f : FMath::Clamp(1.f - (T - 0.58f) / 0.42f, 0.f, 1.f);
			const float Fade = Pop.bSecondary ? (BaseFade * 0.84f) : BaseFade;
			const float SecScale = Pop.bSecondary ? 0.86f : 1.0f;
			const float PopPunch = ((Age < 0.11f) ? FMath::Lerp(Pop.bDot ? 1.14f : 1.28f, 1.0f, Age / 0.11f) : 1.0f) * SecScale;

			const float PX = static_cast<float>(Pr.Pos.X) + Pop.DriftX * S;
			const float PY = static_cast<float>(Pr.Pos.Y) - (14.f + EaseUp * (Pop.bWeak ? 44.f : (Pop.bDot ? 26.f : 34.f))) * S;

			if (Pop.bJawBreak || Pop.bEventBanner)
			{
				const FString& Label = Pop.bEventBanner && !Pop.EventLabel.IsEmpty() ? Pop.EventLabel : FString(TEXT("JAW BROKEN"));
				const FLinearColor BaseCol = Pop.bEventBanner ? Pop.EventColor : P.TealBright;
				const FLinearColor Col = WithAlpha(BaseCol, Fade);
				const float Pt = 11.2f * S * PopPunch;
				const FVector2D Sz = Text.Measure(Label, Pt, EWeight::Bold, 1.25f * S);
				const FVector2D DC(PX - static_cast<float>(Sz.X) * 0.5f - 8.f * S, PY);
				B.AddDiamond(DC, 3.3f * S, Col);
				B.Flush(Text.Canvas);
				Text.Draw(Label, PX + 3.f * S, PY, Pt, Col, EWeight::Bold, 0.5f, 0.5f, 1.25f * S, 0.86f);
			}
			else if (Pop.bWeak)
			{
				const FString Num = FString::Printf(TEXT("%d"), Pop.Amount);
				const float Pt = 18.5f * S * PopPunch;
				const FVector2D Sz = Text.Measure(Num, Pt, EWeight::Bold, 0.4f * S);
				const FLinearColor Gold = WithAlpha(P.AmberBright, Fade);
				const FVector2D StarC(PX - static_cast<float>(Sz.X) * 0.5f - 8.f * S, PY);
				B.AddDiamond(StarC, 3.6f * S, WithAlpha(P.Shadow, Fade * 0.85f));
				B.AddDiamond(StarC, 2.5f * S, Gold);
				B.Flush(Text.Canvas);

				Text.Draw(Num, PX, PY, Pt, Gold, EWeight::Bold, 0.5f, 0.5f, 0.4f * S, 0.88f);
				Text.Draw(Pop.bExposed ? TEXT("WEAK \u00B7 EXPOSED") : TEXT("WEAK"), PX, PY + 13.f * S, 8.2f * S,
					WithAlpha(Pop.bExposed ? P.Frost : P.Amber, Fade * 0.95f), EWeight::Bold, 0.5f, 0.5f, 1.2f * S, 0.82f);
			}
			else if (Pop.bHeal)
			{
				const FString Num = FString::Printf(TEXT("+%d"), Pop.Amount);
				const float Pt = 13.8f * S * PopPunch;
				const FLinearColor HealCol = WithAlpha(P.TealBright, Fade);
				const FVector2D Sz = Text.Measure(Num, Pt, EWeight::Bold, 0.25f * S);
				const FVector2D CrossC(PX - static_cast<float>(Sz.X) * 0.5f - 6.5f * S, PY);
				B.AddStroke(CrossC + FVector2D(-2.6f * S, 0.0), CrossC + FVector2D(2.6f * S, 0.0), FMath::Max(1.2f, 1.4f * S), HealCol);
				B.AddStroke(CrossC + FVector2D(0.0, -2.6f * S), CrossC + FVector2D(0.0, 2.6f * S), FMath::Max(1.2f, 1.4f * S), HealCol);
				B.Flush(Text.Canvas);
				Text.Draw(Num, PX + 2.f * S, PY, Pt, HealCol, EWeight::Bold, 0.5f, 0.5f, 0.25f * S, 0.84f);
			}
			else if (Pop.bDot)
			{
				const FString Num = FString::Printf(TEXT("%d"), Pop.Amount);
				Text.Draw(Num, PX, PY, 12.2f * S * PopPunch, WithAlpha(P.EmberBright, Fade * 0.95f), EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.84f);
			}
			else if (Pop.bEmpowered)
			{
				const FString Num = FString::Printf(TEXT("%d"), Pop.Amount);
				const float Pt = 16.5f * S * PopPunch;
				const FVector2D Sz = Text.Measure(Num, Pt, EWeight::Bold, 0.3f * S);
				const FLinearColor EmpCol = WithAlpha(P.AmberBright, Fade);
				B.AddDiamond(FVector2D(PX - static_cast<float>(Sz.X) * 0.5f - 7.f * S, PY), 2.4f * S, EmpCol);
				B.Flush(Text.Canvas);
				Text.Draw(Num, PX, PY, Pt, EmpCol, EWeight::Bold, 0.5f, 0.5f, 0.3f * S, 0.86f);
			}
			else
			{
				const FString Num = FString::Printf(TEXT("%d"), Pop.Amount);
				const float Pt = (Pop.bExposed ? 15.5f : 14.5f) * S * PopPunch;
				Text.Draw(Num, PX, PY, Pt, WithAlpha(Pop.bExposed ? P.Frost : (Pop.bGlancing ? P.IvoryMuted : P.Ivory), Fade), EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.82f);
			}

			if (Pop.bGlancing && !Pop.bDot)
			{
				Text.Draw(TEXT("GLANCING"), PX, PY + (Pop.bWeak ? 23.f : 12.f) * S, 7.8f * S,
					WithAlpha(P.IvoryMuted, Fade), EWeight::Bold, 0.5f, 0.5f, 1.0f * S, 0.82f);
			}
		}
	}

	/** A machine above this Seeker shows its plate this far out, so the colour warns before the machine wakes. */
	static constexpr float DangerPlateCm = 2600.f;

	static float QuietPlateCm(const AActor* Machine, const ACalyxCharacter* Me, float Usual)
	{
		return CalyxMachines::GapBetween(Machine, Me).Gap > 0 ? DangerPlateCm : Usual;
	}

	/** "LV 7" in the colour of the gap as this Seeker sees it, with a skull at the last step. Returns its width. */
	static float DrawLevelTag(FTriBatch& B, const FTextDrawer& Text, const AActor* Machine, const ACalyxCharacter* Me,
		float X, float Y, float Pt, float S, float Alpha)
	{
		static const FLinearColor Warning[] = { Colors().Amber, SRGB(250, 222, 92), SRGB(244, 146, 54), SRGB(232, 72, 56) };
		const int32 Gap = CalyxMachines::GapBetween(Machine, Me).Gap;
		CalyxPopulationCheck::NotePlate(Machine, Gap);
		const FLinearColor Col = WithAlpha(Warning[FMath::Clamp(Gap, 0, 3)], Alpha * (Gap > 0 ? 1.f : 0.94f));
		float Width = 0.f;
		if (Gap >= 4)
		{
			const FLinearColor Hole = WithAlpha(Colors().Shadow, Alpha);
			const float U = S * 1.05f;
			const float CX = X + 4.5f * U;
			const FVector2D Head[] = { { CX - 2.6f * U, Y - 5.f * U }, { CX + 2.6f * U, Y - 5.f * U }, { CX + 4.5f * U, Y - 3.f * U },
				{ CX + 4.5f * U, Y + 0.6f * U }, { CX + 2.4f * U, Y + 2.2f * U }, { CX - 2.4f * U, Y + 2.2f * U }, { CX - 4.5f * U, Y + 0.6f * U }, { CX - 4.5f * U, Y - 3.f * U } };
			B.AddConvexPoly(Head, UE_ARRAY_COUNT(Head), Col);
			B.AddRect(CX - 2.4f * U, Y + 2.f * U, 4.8f * U, 2.8f * U, Col);
			B.AddDiamond(FVector2D(CX - 2.f * U, Y - 1.2f * U), 1.5f * U, Hole);
			B.AddDiamond(FVector2D(CX + 2.f * U, Y - 1.2f * U), 1.5f * U, Hole);
			B.AddRect(CX - 1.2f * U, Y + 2.8f * U, 0.7f * U, 2.f * U, Hole);
			B.AddRect(CX + 0.5f * U, Y + 2.8f * U, 0.7f * U, 2.f * U, Hole);
			B.Flush(Text.Canvas);
			Width = 12.f * U;
		}
		const FString Level = FString::Printf(TEXT("LV %d"), CalyxMachines::LevelOf(Machine));
		return Width + static_cast<float>(Text.Draw(Level, X + Width, Y, Pt, Col, EWeight::Bold, 0.f, 0.5f, 0.35f * S, 0.80f).X);
	}

	/** "ALPHA SCRAP-HOUND": the tier's name before the species, and nothing before an ordinary one. */
	static FString BreedName(ECalTier Tier, const TCHAR* Species)
	{
		const FString Name = Tier == ECalTier::Ordinary ? FString(Species) : FString::Printf(TEXT("%s %s"), CalyxMachines::Tier(Tier).Name, Species);
		return Name.ToUpper();
	}

#include "HuntCombatHUD.inl"
#include "HuntFoundryHUD.inl"
	// Quest clues can also appear as two lines of field feedback.
	static TArray<FString, TInlineAllocator<8>> WrapJobText(const FTextDrawer& Text, const FString& Input, float Pt, EWeight Weight, float MaxW);
#include "HuntProfileHUD.inl"
#include "HuntWayfinding.inl"
#include "HuntJobsHUD.inl"
#include "HuntBearing.inl"

	static void DrawScrapHoundOverlay(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me,
		const AScrapHound* Hound, FHoundTrack& Track,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float S, float Now,
		bool bFocused, bool bOnWeakpoint, bool bHasMantle, bool bOtherTargetFocused,
		bool bSuppressGuestLootTag = false, FStringView InteractKey = TEXT("F"))
	{
		const FPalette& P = Colors();
		const bool bDead = Hound->IsDead() || Hound->Hp <= 0;
		const float Windup = bDead ? 0.f : FMath::Clamp(Hound->Windup01(), 0.f, 1.f);
		const int32 MaxHp = FMath::Max(1, Hound->MaxHp);
		const bool bHasJaw = (Hound->MaxJawHp > 0);
		const bool bJawIntact = (!bDead && bHasJaw && Hound->JawHp > 0);
		const bool bExposed = (!bDead && Hound->IsExposed());
		const double ServerNow = (World && World->GetGameState())
			? World->GetGameState()->GetServerWorldTimeSeconds()
			: static_cast<double>(Now);
		const FCalElements& HoundElem = Hound->Status();
		const bool bHoundShocked = !bDead && HoundElem.IsShocked(ServerNow);
		const bool bHoundBrittle = !bDead && HoundElem.IsBrittle(ServerNow);
		const bool bHoundBurning = !bDead && HoundElem.IsBurning(ServerNow);
		const bool bHoundMarked = !bDead && Me && Hound->MarkedFor(Me);
		const bool bHoundAggro = !bDead && Me && Hound->HasAggroOn(Me);
		const float HoundThreat = (!bDead && Me) ? FMath::Clamp(Hound->ThreatRatio(Me), 0.f, 1.f) : 0.f;
		const bool bEngaged = (!bDead && Hound->GetPhase() != EScrapHoundPhase::Patrol);
		const bool bDamaged = (!bDead && Hound->Hp < MaxHp);
		const bool bRecentlyHit = (Now - Track.LastSeenHitTime) <= 5.0f;

		const FVector TorsoW = HoundTorsoWorld(Hound);
		const FVector JawW = HoundJawWorld(Hound);
		const float PlayerDist = static_cast<float>(FVector::Dist(PlayerLoc, TorsoW));

		// Stay quiet on peaceful distant spawn; reveal cleanly when close, aimed at, damaged, marked, aggroed, or engaged
		const bool bCombatRelevant = bFocused || bEngaged || bDamaged || bRecentlyHit || bHoundMarked || bHoundAggro || Windup > 0.05f || PlayerDist < QuietPlateCm(Hound, Me, 1050.f);
		const float DistAlpha = 1.f - FMath::SmoothStep(3200.f, 4200.f, PlayerDist);
		const bool bOccluded = (bCombatRelevant || bDead) && DistAlpha > 0.02f
			&& IsTargetOccluded(World, PC, Me, Hound, CamLoc, JawW, TorsoW);

		// 1) World-space Jaw Weakpoint Diamond Marker (only while alive, intact, unobstructed & combat-relevant)
		if (bJawIntact && !bOccluded && bCombatRelevant && DistAlpha > 0.02f)
		{
			const FProjPoint JawPr = ProjectSafe(Hud, CamLoc, CamFwd, JawW, ViewW, ViewH, 24.f * S);
			if (JawPr.bValid && JawPr.Dist < 3400.f)
			{
				const float PriorityScale = (bOtherTargetFocused && !bFocused && !bEngaged) ? 0.55f : 1.0f;
				const float JawFade = DistAlpha * (1.f - FMath::SmoothStep(2400.f, 3400.f, JawPr.Dist)) * PriorityScale;
				const float JawFrac = FMath::Clamp(static_cast<float>(Hound->JawHp) / static_cast<float>(Hound->MaxJawHp), 0.f, 1.f);
				const float DistScale = FMath::Clamp(950.f / FMath::Max(JawPr.Dist, 320.f), 0.78f, 1.25f);
				const float R = (bOnWeakpoint ? 7.8f : (bFocused ? 8.6f : 7.0f)) * S * DistScale;

				const FLinearColor JawCol = (Windup > 0.10f)
					? FMath::Lerp(P.AmberBright, P.EmberBright, Windup)
					: (bExposed ? P.Frost : (bOnWeakpoint ? P.AmberBright : WithAlpha(P.Amber, 0.88f)));
				const FLinearColor JawBack = SRGB(4, 9, 10, 0.78f * JawFade);

				B.AddBackedDiamondOutline(JawPr.Pos, R, FMath::Max(1.1f, 1.35f * S), WithAlpha(JawCol, JawFade), JawBack);
				B.AddDiamond(JawPr.Pos, 1.9f * S, WithAlpha(bOnWeakpoint ? P.Ivory : JawCol, JawFade));
				if (bHoundMarked)
				{
					B.AddDiamondOutline(JawPr.Pos, R + 3.4f * S, FMath::Max(1.0f, 1.15f * S), WithAlpha(P.AmberBright, JawFade * 0.80f));
				}

				if (JawFrac < 0.99f)
				{
					const float Span = 360.f * JawFrac;
					B.AddArc(JawPr.Pos, R + 3.4f * S, -90.f, -90.f + Span, 16, FMath::Max(1.2f, 1.5f * S), WithAlpha(P.AmberBright, JawFade * 0.92f));
				}

				if (Windup > 0.08f)
				{
					const float PulseR = R + (3.f + (1.f - Windup) * 8.f) * S;
					B.AddDiamondOutline(JawPr.Pos, PulseR, FMath::Max(1.1f, 1.3f * S), WithAlpha(P.EmberBright, Windup * JawFade * 0.85f));
				}
			}
		}

		// 2) Miniature Enemy HP Plate + Windup Telegraph above hound torso
		float PlateAlpha = bOccluded ? 0.f : DistAlpha;
		if (bDead)
		{
			const float DeadAge = Now - Track.DeathTime;
			PlateAlpha *= FMath::Clamp(1.f - (DeadAge - 0.35f) / 1.05f, 0.f, 1.f);
		}
		else if (!bCombatRelevant)
		{
			PlateAlpha = 0.f;
		}
		else if (bOtherTargetFocused && !bFocused && !bEngaged && !bRecentlyHit)
		{
			PlateAlpha *= 0.35f;
		}

		if (PlateAlpha > 0.02f)
		{
			const FProjPoint TopPr = ProjectSafe(Hud, CamLoc, CamFwd, TorsoW + FVector(0.f, 0.f, 78.f), ViewW, ViewH, 48.f * S);
			if (TopPr.bValid)
			{
				const float BW = (Hound->Tier() != ECalTier::Ordinary ? 182.f : 144.f) * S;
				const float BH = 5.5f * S;
				const float SafeMarginX = BW * 0.5f + 22.f * S;
				const float PX = FMath::Clamp(static_cast<float>(TopPr.Pos.X), SafeMarginX, ViewW - SafeMarginX);
				const float PY = FMath::Clamp(static_cast<float>(TopPr.Pos.Y), 74.f * S, ViewH - 122.f * S);
				const float LeftX = PX - BW * 0.5f;

				const float HpFrac = FMath::Clamp(Track.ShownHp / static_cast<float>(MaxHp), 0.f, 1.f);
				const float GhostFrac = FMath::Clamp(Track.GhostHp / static_cast<float>(MaxHp), HpFrac, 1.f);

				const float FramePadX = 5.0f * S;
				const float LabelBandH = 15.f * S;
				const float FramePadB = 3.5f * S;
				const FLinearColor FrameBorder = (Windup > 0.12f)
					? FMath::Lerp(P.Amber, P.EmberBright, Windup)
					: (bHoundShocked ? P.AmberBright : ((bExposed || bHoundBrittle) ? P.Frost : (bOnWeakpoint ? P.AmberBright : P.Hairline)));
				const float FrameTopY = PY - LabelBandH - 2.f * S;
				const float FrameH = LabelBandH + BH + FramePadB + 2.f * S;
				B.AddChamferPanel(LeftX - FramePadX, FrameTopY, BW + FramePadX * 2.f, FrameH,
					4.f * S, 4.f * S, 3.f * S, 3.f * S,
					WithAlpha(P.ScrimDark, PlateAlpha * 0.92f), WithAlpha(P.ScrimSoft, PlateAlpha * 0.92f),
					WithAlpha(FrameBorder, PlateAlpha * (Windup > 0.12f || bExposed || bHoundBrittle || bHoundShocked || bHoundMarked ? 0.92f : 0.65f)), FMath::Max(1.f, 1.0f * S));
				if (bHoundAggro)
				{
					B.AddRect(LeftX - FramePadX, FrameTopY + 3.f * S, 2.4f * S, FrameH - 6.f * S, WithAlpha(P.EmberBright, PlateAlpha));
				}
				else if (HoundThreat >= 0.65f)
				{
					const float RailH = (FrameH - 6.f * S) * HoundThreat;
					B.AddRect(LeftX - FramePadX, FrameTopY + FrameH - 3.f * S - RailH, 2.0f * S, RailH, WithAlpha(P.AmberBright, PlateAlpha * 0.88f));
				}

				B.AddRect(LeftX, PY, BW, BH, WithAlpha(P.Well, PlateAlpha * 0.95f));

				if (GhostFrac > HpFrac + 0.002f)
				{
					B.AddRect(LeftX + BW * HpFrac, PY, BW * (GhostFrac - HpFrac), BH, WithAlpha(P.Ivory, PlateAlpha * 0.72f));
				}

				if (HpFrac > 0.001f)
				{
					const FLinearColor BarL = (bExposed || bHoundBrittle) ? SRGB(52, 146, 198)
						: (bHoundShocked ? P.TealDeep : ((Windup > 0.15f) ? P.EmberDeep : P.Copper));
					const FLinearColor BarR = (bExposed || bHoundBrittle) ? P.Frost
						: (bHoundShocked ? P.TealBright : ((Windup > 0.15f) ? P.EmberBright : P.AmberBright));
					B.AddRectGradH(LeftX, PY, BW * HpFrac, BH, WithAlpha(BarL, PlateAlpha), WithAlpha(BarR, PlateAlpha));
				}

				if (Windup > 0.02f)
				{
					const float TW = BW * Windup;
					const float TH = 3.0f * S;
					const float TY = PY + BH + 5.5f * S;
					B.AddRect(LeftX, TY, BW, TH, WithAlpha(P.Well, PlateAlpha * 0.88f));
					B.AddRectGradH(PX - TW * 0.5f, TY, TW, TH,
						WithAlpha(P.Ember, PlateAlpha), WithAlpha(P.EmberBright, PlateAlpha));

					const float ChevD = 4.2f * S;
					const FLinearColor ChevCol = WithAlpha(P.EmberBright, PlateAlpha * FMath::Clamp(Windup * 1.4f, 0.35f, 1.f));
					B.AddStroke(FVector2D(LeftX - 11.f * S, PY + BH * 0.5f - ChevD), FVector2D(LeftX - 7.f * S, PY + BH * 0.5f), FMath::Max(1.3f, 1.5f * S), ChevCol);
					B.AddStroke(FVector2D(LeftX - 7.f * S, PY + BH * 0.5f), FVector2D(LeftX - 11.f * S, PY + BH * 0.5f + ChevD), FMath::Max(1.3f, 1.5f * S), ChevCol);
					B.AddStroke(FVector2D(LeftX + BW + 11.f * S, PY + BH * 0.5f - ChevD), FVector2D(LeftX + BW + 7.f * S, PY + BH * 0.5f), FMath::Max(1.3f, 1.5f * S), ChevCol);
					B.AddStroke(FVector2D(LeftX + BW + 7.f * S, PY + BH * 0.5f), FVector2D(LeftX + BW + 11.f * S, PY + BH * 0.5f + ChevD), FMath::Max(1.3f, 1.5f * S), ChevCol);
				}

				B.Flush(Text.Canvas);

				const float NameY = PY - 9.0f * S;
				const float LevelW = DrawLevelTag(B, Text, Hound, Me, LeftX, NameY, 8.0f * S, S, PlateAlpha);
				Text.Draw(BreedName(Hound->Tier(), TEXT("Scrap-Hound")), LeftX + LevelW + 5.5f * S, NameY, 9.2f * S, WithAlpha(P.Ivory, PlateAlpha * 0.96f),
					EWeight::Bold, 0.f, 0.5f, 0.9f * S, 0.85f);

				// Shared elemental, Mark, and Threat chips above Scrap-Hound plate
				if (!bDead && (bHoundMarked || bHoundAggro || (bFocused && HoundThreat >= 0.75f)
					|| bExposed || bHoundShocked || bHoundBrittle || bHoundBurning
					|| HoundElem.ShockBuildup01(ServerNow) > 0.04f
					|| HoundElem.FrostBuildup01(ServerNow) > 0.04f
					|| HoundElem.FireBuildup01(ServerNow) > 0.04f))
				{
					DrawElementalStatusChips(B, Text, HoundElem, ServerNow, bExposed, Hound->RemainingExposedSec(),
						PX, FrameTopY - 3.5f * S, BW + 44.f * S, S, PlateAlpha, Now,
						bHoundMarked, bHoundAggro, bFocused ? HoundThreat : 0.f, true);
				}
			}
		}

		// 3) Subtle world waypoint diamond + tag over unclaimed dead hound (only when unobstructed and outside prompt range)
		if (bDead && !bOccluded && !bSuppressGuestLootTag && !bHasMantle && PlayerDist > AScrapHound::LootClaimRadius && PlayerDist < 3600.f)
		{
			const FProjPoint LootPr = ProjectSafe(Hud, CamLoc, CamFwd, TorsoW + FVector(0.f, 0.f, 20.f), ViewW, ViewH, 24.f * S);
			if (LootPr.bValid)
			{
				const float Pulse = 0.72f + 0.28f * FMath::Sin(Now * 3.4f);
				const FString Tag = FString::Printf(TEXT("[%.*s] MANTLE"), InteractKey.Len(), InteractKey.GetData());
				const float TagPt = 9.4f * S;
				const FVector2D TagSz = Text.Measure(Tag, TagPt, EWeight::Bold, 0.9f * S);
				const float PillW = static_cast<float>(TagSz.X) + 14.f * S;
				const float PillH = 19.f * S;
				const float TagY = static_cast<float>(LootPr.Pos.Y) - 18.f * S;

				B.AddBackedDiamondOutline(LootPr.Pos, 6.2f * S, FMath::Max(1.1f, 1.3f * S), WithAlpha(P.AmberBright, 0.94f * Pulse), P.Shadow);
				B.AddDiamond(LootPr.Pos, 2.2f * S, WithAlpha(P.Ivory, 0.98f));
				B.AddChamferPanel(static_cast<float>(LootPr.Pos.X) - PillW * 0.5f, TagY - PillH * 0.5f, PillW, PillH,
					4.f * S, 4.f * S, 4.f * S, 4.f * S,
					P.ScrimDark, P.ScrimDark, WithAlpha(P.AmberBright, 0.65f * Pulse), FMath::Max(1.f, 1.05f * S));
				B.Flush(Text.Canvas);
				Text.Draw(Tag, static_cast<float>(LootPr.Pos.X), TagY,
					TagPt, P.AmberBright, EWeight::Bold, 0.5f, 0.5f, 0.9f * S, 0.85f);
			}
		}

		// 4) Encounter transition callouts (e.g. JAW BROKEN)
		if (!bOccluded)
		{
			DrawDamagePopups(B, Text, Hud, CamLoc, CamFwd, ViewW, ViewH, S, Now, Track.EventPops);
		}
	}

	/**
	 * Quiet teammate nameplates (toggled via ACalyxController::bShowNames [H]):
	 * - Clean diamond + name pill matching friend.png, retaining SeatName fallback.
	 * - Smoothly fades out at viewport edges (no offscreen edge-clamped ghosts).
	 * - Line-of-sight occlusion check hides nameplates behind hills/ruins/walls smoothly.
	 * - Distance-sorted & de-overlapped for 20-player readability; prunes destroyed/hidden actors immediately.
	 */
	static void DrawTeammateMarkers(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		UWorld* World, const APlayerController* PC, const ACalyxCharacter* Me, FHudState& State,
		TConstArrayView<const ACalyxCharacter*> LiveChars,
		const FVector& CamLoc, const FVector& CamFwd, float ViewW, float ViewH, float S, float Dt, bool bShowNames)
	{
		if (!bShowNames)
		{
			State.AllyAlphas.Reset();
			return;
		}

		struct FAllyCandidate
		{
			const ACalyxCharacter* Ally = nullptr;
			FVector2D ScreenPos = FVector2D::ZeroVector;
			float Dist = 0.f;
			float Alpha = 0.f;
			int32 Hp = 100;
			FString Label;
		};

		TArray<FAllyCandidate, TInlineAllocator<20>> Candidates;
		TArray<TWeakObjectPtr<const ACalyxCharacter>, TInlineAllocator<24>> SeenLive;

		const AActor* ViewTarget = PC ? PC->GetViewTarget() : nullptr;

		for (const ACalyxCharacter* Ally : LiveChars)
		{
			if (!IsValid(Ally) || Ally == Me || Ally->IsActorBeingDestroyed() || Ally->IsHidden())
			{
				continue;
			}
			const USkeletalMeshComponent* AllyMesh = Ally->GetMesh();
			if (!AllyMesh || !AllyMesh->IsVisible())
			{
				continue;
			}

			const FVector AllyLoc = Ally->GetActorLocation();
			if (AllyLoc.ContainsNaN())
			{
				continue;
			}

			const TWeakObjectPtr<const ACalyxCharacter> AllyKey(Ally);
			SeenLive.Add(AllyKey);

			const FVector HeadAnchor = AllyLoc + FVector(0.f, 0.f, 118.f);
			const FVector ChestAnchor = AllyLoc + FVector(0.f, 0.f, 64.f);
			const FVector Delta = HeadAnchor - CamLoc;
			const float Dist = static_cast<float>(Delta.Size());
			const float Forward = static_cast<float>(FVector::DotProduct(Delta, CamFwd));

			// Strict onscreen projection: never clamp offscreen teammates onto the screen border
			float TargetAlpha = 0.f;
			FVector2D ScreenPos = FVector2D::ZeroVector;
			if (Forward > 35.f && Dist < 3600.f)
			{
				const FVector Proj = Hud->Project(HeadAnchor, true);
				if (Proj.Z > 0.f && FMath::IsFinite(Proj.X) && FMath::IsFinite(Proj.Y))
				{
					const float EdgeMarginX = 14.f * S;
					const float EdgeMarginY = 16.f * S;
					if (Proj.X >= EdgeMarginX && Proj.X <= ViewW - EdgeMarginX
						&& Proj.Y >= EdgeMarginY && Proj.Y <= ViewH - EdgeMarginY)
					{
						ScreenPos = FVector2D(Proj.X, Proj.Y);

						// Smooth fade near viewport borders so offscreen transition feels quiet, never snappy
						const float DistEdgeX = FMath::Min(static_cast<float>(Proj.X), ViewW - static_cast<float>(Proj.X));
						const float DistEdgeY = FMath::Min(static_cast<float>(Proj.Y), ViewH - static_cast<float>(Proj.Y));
						const float EdgeFade = FMath::SmoothStep(16.f * S, 64.f * S, FMath::Min(DistEdgeX, DistEdgeY));
						const float NearFade = FMath::SmoothStep(115.f, 200.f, Dist);
						const float FarFade = 1.f - FMath::SmoothStep(2400.f, 3400.f, Dist);
						TargetAlpha = EdgeFade * NearFade * FarFade;

						// World geometry occlusion check (head, falling back to chest so small twigs don't flicker)
						if (TargetAlpha > 0.03f)
						{
							FCollisionQueryParams OccParams(SCENE_QUERY_STAT(CalyxHudAllyLOS), false, Me);
							OccParams.AddIgnoredActor(Ally);
							if (ViewTarget && ViewTarget != Me && ViewTarget != Ally)
							{
								OccParams.AddIgnoredActor(ViewTarget);
							}

							FHitResult OccHit;
							const bool bHeadBlocked = World->LineTraceSingleByChannel(OccHit, CamLoc, HeadAnchor, ECC_Visibility, OccParams)
								&& OccHit.Distance < Dist - 55.f;
							bool bOccluded = bHeadBlocked;
							if (bHeadBlocked)
							{
								const float ChestDist = static_cast<float>(FVector::Dist(CamLoc, ChestAnchor));
								FHitResult ChestHit;
								const bool bChestBlocked = World->LineTraceSingleByChannel(ChestHit, CamLoc, ChestAnchor, ECC_Visibility, OccParams)
									&& ChestHit.Distance < ChestDist - 55.f;
								bOccluded = bChestBlocked;
							}

							if (bOccluded)
							{
								TargetAlpha = 0.f;
							}
						}
					}
				}
			}

			float& SmoothAlpha = State.AllyAlphas.FindOrAdd(AllyKey);
			SmoothAlpha = FMath::FInterpTo(SmoothAlpha, TargetAlpha, Dt, TargetAlpha > SmoothAlpha ? 10.f : 14.f);
			if (SmoothAlpha <= 0.03f || ScreenPos.IsZero())
			{
				continue;
			}

			const UHuntPlayerComponent* AllyHunt = Ally->FindComponentByClass<UHuntPlayerComponent>();
			if (AllyHunt && AllyHunt->IsDowned() && AllyHunt->IsInFoundry())
			{
				// Rendered by DrawFoundryDownedAllies with dedicated revive/bleedout ring.
				continue;
			}
			const int32 AllyHp = AllyHunt ? FMath::Clamp(AllyHunt->Hp, 0, 100) : 100;
			const FString Name = TeammateDisplayName(Ally);
			if (Name.IsEmpty())
			{
				continue;
			}

			FAllyCandidate& Cand = Candidates.AddDefaulted_GetRef();
			Cand.Ally = Ally;
			Cand.ScreenPos = ScreenPos;
			Cand.Dist = Dist;
			Cand.Alpha = SmoothAlpha;
			Cand.Hp = AllyHp;
			Cand.Label = (AllyHp <= 0) ? FString::Printf(TEXT("%s \u00B7 Down"), *Name) : Name;
		}

		// Immediately discard any non-live / destroyed / hidden entries to avoid stale labels
		for (auto It = State.AllyAlphas.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid() || !SeenLive.Contains(It.Key()))
			{
				It.RemoveCurrent();
			}
		}

		if (Candidates.Num() == 0)
		{
			return;
		}

		// Closest teammates take visual priority when 20 friends gather
		Candidates.Sort([](const FAllyCandidate& A, const FAllyCandidate& B) { return A.Dist < B.Dist; });

		const FPalette& P = Colors();
		const float Pt = 10.0f * S;
		const int32 MaxShown = FMath::Min(Candidates.Num(), 14);
		struct FScreenRect
		{
			float MinX, MinY, MaxX, MaxY;
			bool Overlaps(const FScreenRect& O) const
			{
				return MinX < O.MaxX && MaxX > O.MinX && MinY < O.MaxY && MaxY > O.MinY;
			}
		};
		TArray<FScreenRect, TInlineAllocator<14>> PlacedRects;

		for (int32 I = 0; I < MaxShown; ++I)
		{
			const FAllyCandidate& C = Candidates[I];
			const bool bDown = (C.Hp <= 0);
			const bool bHurt = (!bDown && C.Hp < 100);

			const FVector2D Sz = Text.Measure(C.Label, Pt, EWeight::Bold, 0.35f * S);
			const float PillW = static_cast<float>(Sz.X) + 24.f * S;
			const float PillH = (bHurt ? 24.f : 19.5f) * S;

			float PX = static_cast<float>(C.ScreenPos.X);
			float PY = static_cast<float>(C.ScreenPos.Y) - 10.f * S;

			// Gently separate overlapping pills vertically so adjacent friends stay legible
			auto MakeRect = [&](float InX, float InY) -> FScreenRect
			{
				return {
					InX - PillW * 0.5f - 2.f * S,
					InY - PillH * 0.5f - 2.f * S,
					InX + PillW * 0.5f + 2.f * S,
					InY + PillH * 0.5f + 2.f * S
				};
			};

			bool bOverlapped = false;
			for (int32 Try = 0; Try < 3; ++Try)
			{
				const FScreenRect Rect = MakeRect(PX, PY);
				bOverlapped = false;
				for (const FScreenRect& Existing : PlacedRects)
				{
					if (Rect.Overlaps(Existing))
					{
						bOverlapped = true;
						PY = Existing.MinY - PillH * 0.5f - 3.f * S;
						break;
					}
				}
				if (!bOverlapped)
				{
					break;
				}
			}

			const float X = PX - PillW * 0.5f;
			const float Y = PY - PillH * 0.5f;
			if (X < 10.f * S || X + PillW > ViewW - 10.f * S || Y < 14.f * S || Y + PillH > ViewH - 64.f * S)
			{
				continue;
			}
			PlacedRects.Add(MakeRect(PX, PY));

			const float Alpha = bOverlapped ? (C.Alpha * 0.65f) : C.Alpha;
			const FLinearColor CrestCol = bDown ? P.EmberBright : P.AllyCrest;

			B.AddChamferPanel(X, Y, PillW, PillH, 4.f * S, 4.f * S, 4.f * S, 4.f * S,
				WithAlpha(P.ScrimDark, Alpha * 0.86f), WithAlpha(P.ScrimSoft, Alpha * 0.84f),
				WithAlpha(bDown ? P.EmberBright : P.Hairline, Alpha * (bDown ? 0.68f : 0.72f)), FMath::Max(1.f, 1.0f * S));

			const float TextCenterY = bHurt ? (Y + 9.4f * S) : PY;
			B.AddDiamond(FVector2D(X + 9.5f * S, TextCenterY), 2.9f * S, WithAlpha(CrestCol, Alpha));

			if (bHurt)
			{
				const float BW = PillW - 12.f * S;
				const float BH = 2.5f * S;
				const float BX = X + 6.f * S;
				const float BY = Y + PillH - 5.0f * S;
				const float Frac = static_cast<float>(C.Hp) / 100.f;
				B.AddRect(BX, BY, BW, BH, WithAlpha(P.Well, Alpha * 0.90f));
				B.AddRectGradH(BX, BY, BW * Frac, BH,
					WithAlpha(C.Hp <= 30 ? P.Ember : P.TealDeep, Alpha),
					WithAlpha(C.Hp <= 30 ? P.EmberBright : P.TealBright, Alpha));
			}

			B.Flush(Text.Canvas);
			Text.Draw(C.Label, X + 16.5f * S, TextCenterY, Pt, WithAlpha(bDown ? P.EmberBright : P.Ivory, Alpha),
				EWeight::Bold, 0.f, 0.5f, 0.35f * S, 0.80f);
		}
	}

	/** Unified contextual interaction prompt pill (e.g. [C] Fit woven gear or [F] Claim Scrap-Hound mantle). */
	static void DrawInteractPrompt(FTriBatch& B, const FTextDrawer& Text,
		FStringView KeyLabel, FStringView ActionLabel, float CenterX, float CenterY, float S, float Now,
		const FLinearColor& Accent)
	{
		const FPalette& P = Colors();
		const float Pt = 10.8f * S;
		const FVector2D Sz = Text.Measure(ActionLabel, Pt, EWeight::Bold, 0.65f * S);
		const float KeyW = MeasureKeycapWidth(Text, KeyLabel, S * 1.0f);
		const float PillW = KeyW + static_cast<float>(Sz.X) + 34.f * S;
		const float PillH = 32.f * S;
		const float X = CenterX - PillW * 0.5f;
		const float Y = CenterY - PillH * 0.5f;
		const float Pulse = 0.78f + 0.22f * FMath::Sin(Now * 3.2f);

		B.AddChamferPanel(X, Y, PillW, PillH, 6.f * S, 6.f * S, 6.f * S, 6.f * S,
			SRGB(8, 15, 16, 0.88f), SRGB(8, 15, 16, 0.88f), WithAlpha(Accent, 0.76f * Pulse), FMath::Max(1.1f, 1.25f * S));
		B.AddDiamond(FVector2D(X - 5.5f * S, CenterY), 2.3f * S, WithAlpha(Accent, Pulse));
		B.AddDiamond(FVector2D(X + PillW + 5.5f * S, CenterY), 2.3f * S, WithAlpha(Accent, Pulse));
		B.Flush(Text.Canvas);

		const float DrawnKeyW = DrawKeycap(B, Text, KeyLabel, X + 10.f * S, CenterY, S * 1.0f, Accent, P.Ivory);
		Text.Draw(ActionLabel, X + 19.f * S + DrawnKeyW, CenterY, Pt, P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.65f * S, 0.85f);
	}

#include "HuntCraftHUD.inl"

	/**
	 * Compact left-aligned Weaver's Workshop fitting controls shown during UCalyxFittingComponent::IsPreviewing().
	 * Replaces combat HUD so the camera frames the centered character model unobstructed.
	 */
	static void DrawWorkshopFittingPanel(FTriBatch& B, const FTextDrawer& Text, const UCalyxFittingComponent* Fitting,
		float PadX, float PadY, float ViewW, float ViewH, float S, float Now)
	{
		if (!Fitting)
		{
			return;
		}

		// Boost minimum scale at 960x540 so fitting controls stay crisp and legible while leaving >64% open for the model
		const float FS = FMath::Max(S, 0.78f);
		const FPalette& P = Colors();
		const bool bCrown = Fitting->ShowsCrown();
		const bool bGuards = Fitting->ShowsGuards();
		const int32 ViewIdx = FMath::Clamp(Fitting->ViewIndex(), 0, 2);
		const bool bPending = Fitting->IsPending();
		const float PendingPulse = bPending ? (0.55f + 0.45f * FMath::Sin(Now * 7.5f)) : 0.f;

		const float RowPt = FMath::Max(8.6f, 10.6f * FS);
		const float StatePt = FMath::Max(7.8f, 8.8f * FS);
		const float PieceKeyW = MeasureKeycapWidth(Text, TEXT("1"), FS * 0.96f);
		const FVector2D GuardSz = Text.Measure(TEXT("Copper spool guards"), RowPt, EWeight::Bold, 0.2f * FS);
		const FVector2D StateSz = Text.Measure(TEXT("OFF"), StatePt, EWeight::Bold, 0.55f * FS);
		const float MinPieceRowW = PieceKeyW + static_cast<float>(GuardSz.X) + static_cast<float>(StateSz.X) + 46.f * FS;

		const float EnterKeyW = MeasureKeycapWidth(Text, TEXT("Enter"), FS * 0.90f);
		const float EscKeyW = MeasureKeycapWidth(Text, TEXT("Esc"), FS * 0.90f);
		const FVector2D WearLabelSz = Text.Measure(bPending ? TEXT("Applying...") : TEXT("Wear"), FMath::Max(8.2f, 9.8f * FS), EWeight::Bold, 0.3f * FS);
		const FVector2D CancelLabelSz = Text.Measure(TEXT("Cancel"), FMath::Max(8.0f, 9.6f * FS), EWeight::Regular, 0.2f * FS);
		const float MinFooterW = EnterKeyW + static_cast<float>(WearLabelSz.X) + EscKeyW + static_cast<float>(CancelLabelSz.X) + 46.f * FS;

		const float Pad = 13.f * FS;
		const float DesiredW = FMath::Max3(272.f * FS, MinPieceRowW + Pad * 2.f, MinFooterW + Pad * 2.f);
		const float PanelW = FMath::Clamp(DesiredW, 214.f, ViewW * 0.36f);
		const float InnerW = PanelW - Pad * 2.f;

		const float HeaderH = 30.f * FS;
		const float PieceRowH = 33.f * FS;
		const float ViewBlockH = 52.f * FS;
		const float TurnRowH = 22.f * FS;
		const float FooterH = 33.f * FS;
		const float PanelH = Pad + HeaderH + 6.f * FS + PieceRowH + 6.f * FS + PieceRowH
			+ 10.f * FS + ViewBlockH + 7.f * FS + TurnRowH + 9.f * FS + FooterH + Pad;

		const float X = PadX;
		const float Y = FMath::Clamp(ViewH * 0.50f - PanelH * 0.5f, PadY, FMath::Max(PadY, ViewH - PadY - PanelH));
		const float InnerX = X + Pad;

		// Outer chamfered slate-pine card (slightly higher opacity for crisp legibility at 960x540)
		B.AddChamferPanel(X, Y, PanelW, PanelH, 4.f * FS, 10.f * FS, 10.f * FS, 4.f * FS,
			WithAlpha(P.ScrimDark, 0.96f), WithAlpha(P.ScrimSoft, 0.94f),
			bPending ? FMath::Lerp(P.HairlineHi, P.AmberBright, PendingPulse) : P.HairlineHi,
			FMath::Max(1.f, 1.15f * FS));

		B.AddRect(X, Y + 6.f * FS, 2.6f * FS, PanelH - 12.f * FS, bPending ? P.AmberBright : P.Amber);

		const float HeaderMidY = Y + Pad + HeaderH * 0.5f;
		DrawLoomGlyph(B, FVector2D(InnerX + 9.f * FS, HeaderMidY), 8.2f * FS, P.Ivory, P.AmberBright);

		const float Row1Y = Y + Pad + HeaderH + 6.f * FS;
		const float Row2Y = Row1Y + PieceRowH + 6.f * FS;

		auto DrawPieceRowBg = [&](float RY, bool bSelected)
		{
			const FLinearColor FillL = bSelected ? P.TealTint : WithAlpha(P.Well, 0.78f);
			const FLinearColor FillR = bSelected ? WithAlpha(P.ScrimDark, 0.92f) : WithAlpha(P.Well, 0.68f);
			const FLinearColor Border = bSelected ? WithAlpha(P.TealBright, 0.78f) : P.Hairline;
			B.AddChamferPanel(InnerX, RY, InnerW, PieceRowH, 4.f * FS, 4.f * FS, 4.f * FS, 4.f * FS,
				FillL, FillR, Border, FMath::Max(1.f, 1.1f * FS));
			if (bSelected)
			{
				B.AddRect(InnerX, RY + 4.f * FS, 2.2f * FS, PieceRowH - 8.f * FS, P.TealBright);
			}
			const float StateRightX = InnerX + InnerW - 7.f * FS;
			const FVector2D PipC(StateRightX - static_cast<float>(StateSz.X) - 7.5f * FS, RY + PieceRowH * 0.5f);
			if (bSelected)
			{
				B.AddDiamond(PipC, 3.1f * FS, P.TealBright);
			}
			else
			{
				B.AddDiamondOutline(PipC, 2.9f * FS, FMath::Max(1.f, 1.0f * FS), P.HairlineHi);
			}
		};

		DrawPieceRowBg(Row1Y, bCrown);
		DrawPieceRowBg(Row2Y, bGuards);

		const float ViewY = Row2Y + PieceRowH + 10.f * FS;
		const float SegY = ViewY + 27.f * FS;
		const float SegH = 23.f * FS;
		const float SegGap = 4.f * FS;
		const float SegW = (InnerW - SegGap * 2.f) / 3.f;
		for (int32 I = 0; I < 3; ++I)
		{
			const float SX = InnerX + I * (SegW + SegGap);
			const bool bActive = (I == ViewIdx);
			B.AddChamferPanel(SX, SegY, SegW, SegH, 3.f * FS, 3.f * FS, 3.f * FS, 3.f * FS,
				bActive ? P.AmberTint : WithAlpha(P.Well, 0.78f),
				bActive ? WithAlpha(P.ScrimDark, 0.90f) : WithAlpha(P.Well, 0.68f),
				bActive ? WithAlpha(P.AmberBright, 0.86f) : P.Hairline,
				FMath::Max(1.f, 1.05f * FS));
		}

		const float TurnY = ViewY + ViewBlockH + 7.f * FS;
		const float DivY = TurnY + TurnRowH + 4.f * FS;
		B.AddRect(InnerX, DivY, InnerW, FMath::Max(1.f, 1.0f * FS), P.Hairline);

		const float FooterY = DivY + 5.f * FS;
		const float BtnGap = 6.f * FS;
		const float WearW = InnerW * 0.56f;
		const float CancelW = InnerW - WearW - BtnGap;
		const FLinearColor WearBorder = bPending
			? FMath::Lerp(P.Amber, P.AmberBright, PendingPulse)
			: WithAlpha(P.TealBright, 0.84f);
		B.AddChamferPanel(InnerX, FooterY, WearW, FooterH, 5.f * FS, 5.f * FS, 5.f * FS, 5.f * FS,
			bPending ? P.AmberTint : P.TealTint, WithAlpha(P.ScrimDark, 0.92f),
			WearBorder, FMath::Max(1.f, 1.15f * FS));
		B.AddChamferPanel(InnerX + WearW + BtnGap, FooterY, CancelW, FooterH, 5.f * FS, 5.f * FS, 5.f * FS, 5.f * FS,
			WithAlpha(P.Well, 0.86f), WithAlpha(P.ScrimDark, 0.88f),
			P.HairlineHi, FMath::Max(1.f, 1.05f * FS));

		B.Flush(Text.Canvas);

		Text.Draw(TEXT("WEAVER'S LOOM"), InnerX + 24.f * FS, HeaderMidY, FMath::Max(9.4f, 11.4f * FS), P.Ivory, EWeight::Bold, 0.f, 0.5f, 1.05f * FS, 0.84f);
		Text.Draw(bPending ? TEXT("WEAVING...") : TEXT("FITTING"),
			InnerX + InnerW, HeaderMidY, FMath::Max(7.8f, 8.8f * FS),
			bPending ? FMath::Lerp(P.Amber, P.AmberBright, PendingPulse) : P.IvorySoft,
			EWeight::Bold, 1.f, 0.5f, 0.85f * FS, 0.75f);

		auto DrawPieceRowText = [&](float RY, const TCHAR* KeyStr, const TCHAR* Label, bool bSelected)
		{
			const float MidY = RY + PieceRowH * 0.5f;
			const float KW = DrawKeycap(B, Text, KeyStr, InnerX + 7.f * FS, MidY, FS * 0.96f,
				bSelected ? WithAlpha(P.TealBright, 0.88f) : P.HairlineHi, P.Ivory);
			Text.Draw(Label, InnerX + 13.f * FS + KW, MidY, RowPt,
				bSelected ? P.Ivory : P.IvorySoft, bSelected ? EWeight::Bold : EWeight::Regular, 0.f, 0.5f, 0.2f * FS, 0.80f);
			Text.Draw(bSelected ? TEXT("ON") : TEXT("OFF"), InnerX + InnerW - 7.f * FS, MidY, StatePt,
				bSelected ? P.TealBright : P.IvoryMuted, EWeight::Bold, 1.f, 0.5f, 0.55f * FS, 0.75f);
		};

		DrawPieceRowText(Row1Y, TEXT("1"), TEXT("Reed crown"), bCrown);
		DrawPieceRowText(Row2Y, TEXT("2"), TEXT("Copper spool guards"), bGuards);

		const float ViewTopY = ViewY + 11.5f * FS;
		const float VKeyW = DrawKeycap(B, Text, TEXT("V"), InnerX, ViewTopY, FS * 0.94f, WithAlpha(P.Amber, 0.84f), P.Ivory);
		Text.Draw(TEXT("View"), InnerX + VKeyW + 7.f * FS, ViewTopY, FMath::Max(8.4f, 10.0f * FS), P.IvorySoft, EWeight::Regular, 0.f, 0.5f, 0.25f * FS, 0.78f);
		static const TCHAR* ViewFullNames[3] = { TEXT("Complete outfit"), TEXT("Crown"), TEXT("Bracers") };
		static const TCHAR* ViewShortNames[3] = { TEXT("Outfit"), TEXT("Crown"), TEXT("Bracers") };
		Text.Draw(ViewFullNames[ViewIdx], InnerX + InnerW, ViewTopY, FMath::Max(8.2f, 9.6f * FS), P.AmberBright, EWeight::Bold, 1.f, 0.5f, 0.2f * FS, 0.80f);

		for (int32 I = 0; I < 3; ++I)
		{
			const float SX = InnerX + I * (SegW + SegGap);
			const bool bActive = (I == ViewIdx);
			Text.Draw(ViewShortNames[I], SX + SegW * 0.5f, SegY + SegH * 0.5f, FMath::Max(8.0f, 9.2f * FS),
				bActive ? P.Ivory : P.IvorySoft, bActive ? EWeight::Bold : EWeight::Regular, 0.5f, 0.5f, 0.2f * FS, 0.74f);
		}

		const float TurnMidY = TurnY + TurnRowH * 0.5f;
		Text.Draw(TEXT("Mouse / A\u00B7D"), InnerX, TurnMidY, FMath::Max(8.0f, 9.4f * FS), P.Ivory, EWeight::Bold, 0.f, 0.5f, 0.25f * FS, 0.75f);
		Text.Draw(TEXT("Turn"), InnerX + InnerW, TurnMidY, FMath::Max(8.0f, 9.4f * FS), P.IvorySoft, EWeight::Regular, 1.f, 0.5f, 0.15f * FS, 0.72f);

		const float FootMidY = FooterY + FooterH * 0.5f;
		const float DrawnEnterW = DrawKeycap(B, Text, TEXT("Enter"), InnerX + 6.f * FS, FootMidY, FS * 0.90f, WearBorder, P.Ivory);
		Text.Draw(bPending ? TEXT("Applying...") : TEXT("Wear"),
			InnerX + 11.f * FS + DrawnEnterW, FootMidY, FMath::Max(8.2f, 9.8f * FS),
			bPending ? P.AmberBright : P.TealBright, EWeight::Bold, 0.f, 0.5f, 0.3f * FS, 0.82f);

		const float CancelX = InnerX + WearW + BtnGap;
		const float DrawnEscW = DrawKeycap(B, Text, TEXT("Esc"), CancelX + 6.f * FS, FootMidY, FS * 0.90f, P.HairlineHi, P.Ivory);
		Text.Draw(TEXT("Cancel"), CancelX + 10.f * FS + DrawnEscW, FootMidY, FMath::Max(8.0f, 9.6f * FS), P.IvorySoft, EWeight::Regular, 0.f, 0.5f, 0.2f * FS, 0.78f);
	}

	static void DrawPracticePostFallback(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const ACalyxPost* Post, FPostTrack& Track,
		const FVector& CamLoc, const FVector& CamFwd, const FVector& PlayerLoc,
		float ViewW, float ViewH, float S, float Now, bool bOnPost, bool bShowNumbers = true)
	{
		const float Dist = static_cast<float>(FVector::Dist(PlayerLoc, Post->GetActorLocation()));
		const float HitAge = Now - Post->LastHit;
		if (!bOnPost && HitAge > 4.0f && Dist > 1800.f)
		{
			return;
		}
		const float Alpha = 1.f - FMath::SmoothStep(2400.f, 3400.f, Dist);
		if (Alpha <= 0.02f)
		{
			return;
		}

		const FProjPoint Pr = ProjectSafe(Hud, CamLoc, CamFwd, Post->GetActorLocation() + FVector(0.f, 0.f, 148.f), ViewW, ViewH, 40.f * S);
		if (!Pr.bValid)
		{
			return;
		}

		const FPalette& P = Colors();
		const float BW = 108.f * S;
		const float BH = 4.8f * S;
		const float PX = FMath::Clamp(static_cast<float>(Pr.Pos.X), BW * 0.5f + 20.f * S, ViewW - BW * 0.5f - 20.f * S);
		const float PY = FMath::Clamp(static_cast<float>(Pr.Pos.Y), 74.f * S, ViewH - 120.f * S);
		const float LeftX = PX - BW * 0.5f;
		const float HpFrac = FMath::Clamp(Post->ShownHp / 100.f, 0.f, 1.f);
		const float GhostFrac = FMath::Clamp(Track.GhostHp / 100.f, HpFrac, 1.f);

		B.AddChamferPanel(LeftX - 2.f * S, PY - 2.f * S, BW + 4.f * S, BH + 4.f * S, 2.f * S, 2.f * S, 2.f * S, 2.f * S,
			WithAlpha(P.Well, Alpha * 0.88f), WithAlpha(P.Well, Alpha * 0.88f), WithAlpha(P.Hairline, Alpha * 0.6f), 1.f);
		if (GhostFrac > HpFrac + 0.002f)
		{
			B.AddRect(LeftX + BW * HpFrac, PY, BW * (GhostFrac - HpFrac), BH, WithAlpha(P.Ivory, Alpha * 0.65f));
		}
		if (HpFrac > 0.001f)
		{
			B.AddRectGradH(LeftX, PY, BW * HpFrac, BH, WithAlpha(P.Copper, Alpha), WithAlpha(P.Amber, Alpha));
		}
		B.Flush(Text.Canvas);

		Text.Draw(Post->Hp > 0 ? TEXT("PRACTICE POST") : TEXT("POST RESETTING"), LeftX, PY - 11.f * S, 8.8f * S,
			WithAlpha(P.IvorySoft, Alpha * 0.9f), EWeight::Bold, 0.f, 0.5f, 0.9f * S, 0.8f);

		if (bShowNumbers && HitAge >= 0.f && HitAge < 0.85f && Post->LastDamage > 0)
		{
			const float T = HitAge / 0.85f;
			const float Fade = 1.f - FMath::SmoothStep(0.55f, 1.f, T);
			Text.Draw(FString::FromInt(Post->LastDamage), PX + 44.f * S, PY + (18.f - 32.f * T) * S,
				14.f * S, WithAlpha(P.Ivory, Fade * Alpha), EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.82f);
		}
	}

	// ------------------------------------------------------------------ HUD sections: restrained bottom help & hold F1 full controls

	/**
	 * Quiet bottom-center help strip:
	 * - Briefly shows a concise orientation strip on initial entry (fading smoothly out over 5.5s..7.5s).
	 * - Settles into a minimal low-profile "[F1] Controls" chip so the landscape stays uncluttered.
	 */
	static void DrawBottomControlsHint(FTriBatch& B, const FTextDrawer& Text, const FHudKeyLabels& Keys,
		float ViewW, float BottomAnchorY, float S, float FooterAlpha, float InitialHelpAlpha, bool bShowFullHelp)
	{
		if (bShowFullHelp || FooterAlpha <= 0.05f)
		{
			return;
		}

		const FPalette& P = Colors();

		// Brief initial orientation strip (compact, uncluttered, scales cleanly down to 960x540)
		if (InitialHelpAlpha > 0.04f)
		{
			struct FBind { FStringView Key; const TCHAR* Act; };
			const FBind QuickBinds[] = {
				{ Keys.Move,                     TEXT("Move")       },
				{ Keys.Get(ECalBind::Sprint),    TEXT("Sprint")     },
				{ Keys.Get(ECalBind::Dodge),     TEXT("Dodge")      },
				{ Keys.AttackAim,                TEXT("Attack/Aim") },
				{ Keys.Get(ECalBind::Interact),  TEXT("Interact")   },
				{ TEXT("F1"),                    TEXT("Controls")   }
			};

			const float AvailableW = FMath::Max(220.f, ViewW - 770.f * S);
			float FS = S;

			auto MeasureRow = [&](float Scale, float* OutKeyW, float* OutActW, float& OutPairGap, float& OutItemGap) -> float
			{
				const float KPt = 9.2f * Scale;
				const float APt = 9.0f * Scale;
				OutPairGap = 4.2f * Scale;
				OutItemGap = 12.5f * Scale;
				float WSum = 0.f;
				for (int32 I = 0; I < UE_ARRAY_COUNT(QuickBinds); ++I)
				{
					OutKeyW[I] = static_cast<float>(Text.Measure(QuickBinds[I].Key, KPt, EWeight::Bold, 0.3f * Scale).X);
					OutActW[I] = static_cast<float>(Text.Measure(QuickBinds[I].Act, APt, EWeight::Regular, 0.1f * Scale).X);
					WSum += OutKeyW[I] + OutPairGap + OutActW[I];
					if (I + 1 < UE_ARRAY_COUNT(QuickBinds))
					{
						WSum += OutItemGap;
					}
				}
				return WSum;
			};

			float KeyWidths[UE_ARRAY_COUNT(QuickBinds)];
			float ActWidths[UE_ARRAY_COUNT(QuickBinds)];
			float PairGap = 0.f, ItemGap = 0.f;
			float TotalW = MeasureRow(FS, KeyWidths, ActWidths, PairGap, ItemGap);
			const float PadHBase = 13.f * FS;
			if (TotalW + PadHBase * 2.f > AvailableW)
			{
				FS = S * FMath::Clamp(AvailableW / (TotalW + PadHBase * 2.f), 0.78f, 1.f);
				TotalW = MeasureRow(FS, KeyWidths, ActWidths, PairGap, ItemGap);
			}

			const float Alpha = FooterAlpha * InitialHelpAlpha;
			const float KeyPt = 9.2f * FS;
			const float ActPt = 9.0f * FS;
			const float PadH = 13.f * FS;
			const float PillW = TotalW + PadH * 2.f;
			const float PillH = 24.f * FS;
			const float PillX = (ViewW - PillW) * 0.5f;
			const float PillY = BottomAnchorY - PillH;
			const float CenterY = PillY + PillH * 0.5f;

			B.AddChamferPanel(PillX, PillY, PillW, PillH, 5.f * FS, 5.f * FS, 5.f * FS, 5.f * FS,
				WithAlpha(P.ScrimDark, Alpha * 0.88f), WithAlpha(P.ScrimSoft, Alpha * 0.88f),
				WithAlpha(P.Hairline, Alpha * 0.85f), FMath::Max(1.f, 1.0f * FS));

			float CurX = PillX + PadH;
			for (int32 I = 0; I < UE_ARRAY_COUNT(QuickBinds) - 1; ++I)
			{
				CurX += KeyWidths[I] + PairGap + ActWidths[I];
				B.AddDiamond(FVector2D(CurX + ItemGap * 0.5f, CenterY), 1.4f * FS, WithAlpha(P.Amber, Alpha * 0.60f));
				CurX += ItemGap;
			}
			B.Flush(Text.Canvas);

			CurX = PillX + PadH;
			for (int32 I = 0; I < UE_ARRAY_COUNT(QuickBinds); ++I)
			{
				const bool bIsF1 = (I == UE_ARRAY_COUNT(QuickBinds) - 1);
				Text.Draw(QuickBinds[I].Key, CurX, CenterY, KeyPt,
					WithAlpha(bIsF1 ? P.AmberBright : P.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f, 0.3f * FS, 0.78f);
				CurX += KeyWidths[I] + PairGap;
				Text.Draw(QuickBinds[I].Act, CurX, CenterY, ActPt,
					WithAlpha(P.IvorySoft, Alpha * 0.94f), EWeight::Regular, 0.f, 0.5f, 0.1f * FS, 0.75f);
				CurX += ActWidths[I] + ItemGap;
			}
			return;
		}

		// Resting minimal chip: "[F1] Controls"
		const float RestAlpha = FooterAlpha * 0.70f;
		const FString Label = TEXT("Controls");
		const float Pt = 9.0f * S;
		const FVector2D LabelSz = Text.Measure(Label, Pt, EWeight::Regular, 0.2f * S);
		const float KeyW = MeasureKeycapWidth(Text, TEXT("F1"), S * 0.86f);
		const float PillW = KeyW + static_cast<float>(LabelSz.X) + 20.f * S;
		const float PillH = 22.f * S;
		const float PillX = (ViewW - PillW) * 0.5f;
		const float PillY = BottomAnchorY - PillH;
		const float CenterY = PillY + PillH * 0.5f;

		B.AddChamferPanel(PillX, PillY, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(P.ScrimDark, RestAlpha * 0.84f), WithAlpha(P.ScrimSoft, RestAlpha * 0.80f),
			WithAlpha(P.Hairline, RestAlpha * 0.80f), FMath::Max(1.f, 0.95f * S));
		B.Flush(Text.Canvas);

		const float DrawnKeyW = DrawKeycap(B, Text, TEXT("F1"), PillX + 6.f * S, CenterY, S * 0.86f,
			WithAlpha(P.HairlineHi, RestAlpha), P.Ivory, RestAlpha);
		Text.Draw(Label, PillX + 12.f * S + DrawnKeyW, CenterY, Pt, WithAlpha(P.IvorySoft, RestAlpha),
			EWeight::Regular, 0.f, 0.5f, 0.2f * S, 0.70f);
	}

	/** Full desktop controls & active weapon skill reference shown while holding F1. Fits cleanly within 960x540 through 1440p. */
	static void DrawFullControlsOverlay(FTriBatch& B, const FTextDrawer& Text,
		const ACalyxCharacter* Me, const UCalyxCombatComponent* Combat, const FHudKeyLabels& Keys,
		float ViewW, float ViewH, float PadX, float PadY, float BottomAnchorY, float S, float Alpha, bool bShowNames)
	{
		if (Alpha <= 0.03f)
		{
			return;
		}

		const ECalyxWeapon ActiveW = ResolveHeldWeapon(Me, Combat);
		struct FRow { FStringView Key; const TCHAR* Action; };
		const FRow MoveRows[] = {
			{ Keys.Move,                    TEXT("Move")   },
			{ TEXT("Mouse"),                TEXT("Look")   },
			{ Keys.Get(ECalBind::Walk),     TEXT("Walk")   },
			{ Keys.Get(ECalBind::Sprint),   TEXT("Sprint") },
			{ Keys.Get(ECalBind::Jump),     TEXT("Jump")   },
			{ Keys.Get(ECalBind::Dodge),    TEXT("Dodge")  },
			{ Keys.Get(ECalBind::Slide),    TEXT("Slide (sprinting)") }
		};
		const FRow CombatRows[] = {
			{ Keys.Get(ECalBind::Primary),  WeaponPrimaryHelpText(ActiveW)   },
			{ Keys.Get(ECalBind::Aim),      WeaponSecondaryHelpText(ActiveW) },
			{ Keys.Get(ECalBind::Swap),     TEXT("Swap weapon")              },
			{ Keys.SkillsRange,             TEXT("Weapon skills")            },
			{ Keys.Get(ECalBind::Interact), TEXT("Interact / Revive")        },
			{ Keys.Get(ECalBind::Character), TEXT("Loom (at workshop)")      }
		};
		const FRow WorldRows[] = {
			{ TEXT("Enter"),                TEXT("Chat")           },
			{ TEXT("P"),                    TEXT("Roster")         },
			{ Keys.Get(ECalBind::Names),    bShowNames ? TEXT("Names (On)") : TEXT("Names (Off)") },
			{ TEXT("Tab"),                  TEXT("Cursor")         },
			{ TEXT("Home"),                 TEXT("Reset trail")    },
			{ TEXT("Esc"),                  TEXT("Menu / Settings") }
		};

		const FPalette& P = Colors();
		const float MaxCardW = ViewW - PadX * 2.f;
		const float MaxCardH = ViewH - PadY * 2.f - 28.f * S;

		float FS = S;
		const float BaseCardW = 664.f * S;
		const float BaseCardH = 328.f * S;
		if (BaseCardW > MaxCardW)
		{
			FS = FMath::Min(FS, S * (MaxCardW / BaseCardW));
		}
		if (BaseCardH > MaxCardH)
		{
			FS = FMath::Min(FS, S * (MaxCardH / BaseCardH));
		}
		FS = FMath::Max(FS, 0.56f);

		const float CardW = 664.f * FS;
		const float Pad = 15.f * FS;
		const float HeaderH = 26.f * FS;
		const float ColHeadH = 17.f * FS;
		const float RowH = 21.f * FS;
		const float KeySectionH = ColHeadH + 5.f * FS + RowH * 7.f;
		const float SkillSectionH = 18.f * FS + 5.f * FS + 38.f * FS * 2.f + 6.f * FS;
		const float CardH = Pad + HeaderH + 6.f * FS + KeySectionH + 10.f * FS + SkillSectionH + Pad;

		const float X = (ViewW - CardW) * 0.5f;
		const float Y = FMath::Clamp(ViewH * 0.50f - CardH * 0.5f, PadY, FMath::Max(PadY, BottomAnchorY - CardH - 8.f * FS));

		B.AddChamferPanel(X, Y, CardW, CardH, 6.f * FS, 10.f * FS, 10.f * FS, 6.f * FS,
			WithAlpha(P.ScrimDark, Alpha * 0.96f), WithAlpha(P.ScrimDark, Alpha * 0.95f),
			WithAlpha(P.HairlineHi, Alpha * 0.92f), FMath::Max(1.f, 1.15f * FS));
		B.AddRect(X + 10.f * FS, Y, 36.f * FS, FMath::Max(1.5f, 2.0f * FS), WithAlpha(P.Amber, Alpha));
		B.AddRect(X + Pad, Y + Pad + HeaderH, CardW - Pad * 2.f, FMath::Max(1.f, 1.0f * FS), WithAlpha(P.Hairline, Alpha));

		const float ColGap = 16.f * FS;
		const float ColW = (CardW - Pad * 2.f - ColGap * 2.f) / 3.f;
		const float ColTopY = Y + Pad + HeaderH + 6.f * FS;

		for (int32 C = 1; C <= 2; ++C)
		{
			const float DivX = X + Pad + C * ColW + (C - 0.5f) * ColGap;
			B.AddRect(DivX, ColTopY + 2.f * FS, FMath::Max(1.f, 1.0f * FS), KeySectionH - 4.f * FS, WithAlpha(P.Hairline, Alpha * 0.65f));
		}

		const float SkillDivY = ColTopY + KeySectionH + 4.f * FS;
		B.AddRect(X + Pad, SkillDivY, CardW - Pad * 2.f, FMath::Max(1.f, 1.0f * FS), WithAlpha(P.Hairline, Alpha));

		B.Flush(Text.Canvas);

		const float HeaderMidY = Y + Pad + HeaderH * 0.46f;
		Text.Draw(TEXT("CONTROLS & ABILITIES"), X + Pad, HeaderMidY, 11.0f * FS, WithAlpha(P.Ivory, Alpha), EWeight::Bold, 0.f, 0.5f, 1.2f * FS, 0.80f);
		Text.Draw(TEXT("Hold F1"), X + CardW - Pad, HeaderMidY, 9.0f * FS, WithAlpha(P.AmberBright, Alpha * 0.95f), EWeight::Bold, 1.f, 0.5f, 0.5f * FS, 0.72f);

		auto DrawColumn = [&](int32 ColIdx, const TCHAR* Heading, const FRow* Rows, int32 Count)
		{
			const float CX = X + Pad + ColIdx * (ColW + ColGap);
			Text.Draw(Heading, CX, ColTopY + ColHeadH * 0.5f, 8.5f * FS, WithAlpha(P.Amber, Alpha * 0.95f), EWeight::Bold, 0.f, 0.5f, 1.05f * FS, 0.70f);
			const float StartY = ColTopY + ColHeadH + 5.f * FS;
			for (int32 I = 0; I < Count; ++I)
			{
				const float MidY = StartY + (I + 0.5f) * RowH;
				DrawKeycap(B, Text, Rows[I].Key, CX, MidY, FS * 0.82f, WithAlpha(P.HairlineHi, Alpha), P.Ivory, Alpha);
				Text.Draw(Rows[I].Action, CX + ColW, MidY, 9.0f * FS, WithAlpha(P.IvorySoft, Alpha), EWeight::Regular, 1.f, 0.5f, 0.1f * FS, 0.75f);
			}
		};

		DrawColumn(0, TEXT("MOVEMENT"), MoveRows, UE_ARRAY_COUNT(MoveRows));
		DrawColumn(1, TEXT("COMBAT"), CombatRows, UE_ARRAY_COUNT(CombatRows));
		DrawColumn(2, TEXT("WORLD & SOCIAL"), WorldRows, UE_ARRAY_COUNT(WorldRows));

		DrawF1SkillReference(B, Text, Me, Combat, Keys, X + Pad, SkillDivY + 6.f * FS, CardW - Pad * 2.f, FS, Alpha);
	}

	/** Quiet brief whisper above bottom controls when toggling [H] nameplates. */
	static void DrawNamesToggleWhisper(FTriBatch& B, const FTextDrawer& Text,
		float ViewW, float BottomAnchorY, float S, float Now, float ToggleTime, bool bShowNames)
	{
		const float Age = Now - ToggleTime;
		if (Age < 0.f || Age > 1.75f)
		{
			return;
		}
		const float Alpha = (Age < 0.12f)
			? FMath::Clamp(Age / 0.12f, 0.f, 1.f)
			: (1.f - FMath::SmoothStep(1.15f, 1.75f, Age));
		if (Alpha <= 0.02f)
		{
			return;
		}

		const FPalette& P = Colors();
		const FString Msg = bShowNames ? TEXT("Nameplates shown") : TEXT("Nameplates hidden");
		const float Pt = 9.4f * S;
		const FVector2D Sz = Text.Measure(Msg, Pt, EWeight::Regular, 0.25f * S);
		const float PillW = static_cast<float>(Sz.X) + 28.f * S;
		const float PillH = 22.f * S;
		const float X = (ViewW - PillW) * 0.5f;
		const float Y = BottomAnchorY - 30.f * S - PillH;

		B.AddChamferPanel(X, Y, PillW, PillH, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(P.ScrimDark, Alpha * 0.88f), WithAlpha(P.ScrimSoft, Alpha * 0.84f),
			WithAlpha(bShowNames ? P.AllyCrest : P.HairlineHi, Alpha * 0.65f), FMath::Max(1.f, 1.0f * S));
		B.AddDiamond(FVector2D(X + 10.f * S, Y + PillH * 0.5f), 2.5f * S, WithAlpha(bShowNames ? P.AllyCrest : P.IvoryMuted, Alpha));
		B.Flush(Text.Canvas);

		Text.Draw(Msg, X + 18.f * S, Y + PillH * 0.5f, Pt, WithAlpha(P.IvorySoft, Alpha), EWeight::Regular, 0.f, 0.5f, 0.25f * S, 0.72f);
	}

	/** Compact teal Beacon badge tucked cleanly below Foundry downed-ally rings when Mender Revive Beacon is active. */
	static void DrawSupportBeaconWorldTags(FTriBatch& B, const FTextDrawer& Text, const ACalyxHUD* Hud,
		const ACalyxCharacter* Me, TConstArrayView<const ACalyxCharacter*> LiveChars,
		const FVector& CamLoc, const FVector& CamFwd, float ViewW, float ViewH, float S)
	{
		const FPalette& P = Colors();
		for (const ACalyxCharacter* Ally : LiveChars)
		{
			if (!IsValid(Ally) || Ally == Me || Ally->IsActorBeingDestroyed() || Ally->IsHidden())
			{
				continue;
			}
			const UHuntPlayerComponent* AllyHunt = Ally->Hunt.Get();
			const UCalyxSupportComponent* AllySup = Ally->Support.Get();
			if (!AllyHunt || !AllySup || !AllyHunt->IsDowned() || !AllyHunt->IsInFoundry())
			{
				continue;
			}
			const float BeaconRem = AllySup->BeaconRemaining();
			if (BeaconRem <= 0.05f)
			{
				continue;
			}
			FVector2D ScreenPos = FVector2D::ZeroVector;
			if (!IsWorldPointOnScreen(Hud, CamLoc, CamFwd, Ally->GetActorLocation() + FVector(0.f, 0.f, 96.f), ViewW, ViewH, 28.f * S, ScreenPos))
			{
				continue;
			}
			const float PX = FMath::Clamp(static_cast<float>(ScreenPos.X), 70.f * S, ViewW - 70.f * S);
			const float PY = FMath::Clamp(static_cast<float>(ScreenPos.Y), 104.f * S, ViewH - 118.f * S) + 22.f * S;
			TCHAR LabelBuf[24];
			FCString::Snprintf(LabelBuf, UE_ARRAY_COUNT(LabelBuf), TEXT("BEACON %.1fs"), BeaconRem);
			const float Pt = FMath::Max(7.4f, 8.2f * S);
			const FVector2D Sz = Text.Measure(FStringView(LabelBuf), Pt, EWeight::Bold, 0.35f * S);
			const float PillW = static_cast<float>(Sz.X) + 14.f * S;
			const float PillH = 15.5f * S;

			B.AddChamferPanel(PX - PillW * 0.5f, PY - PillH * 0.5f, PillW, PillH, 3.f * S, 3.f * S, 3.f * S, 3.f * S,
				WithAlpha(P.TealTint, 0.94f), WithAlpha(P.ScrimDark, 0.90f), WithAlpha(P.TealBright, 0.88f), FMath::Max(1.f, 1.0f * S));
			B.Flush(Text.Canvas);
			Text.Draw(FStringView(LabelBuf), PX, PY, Pt, P.TealBright, EWeight::Bold, 0.5f, 0.5f, 0.35f * S, 0.82f);
		}
	}
}

void ACalyxHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas || Canvas->SizeX <= 0 || Canvas->SizeY <= 0)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World || IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	APlayerController* PC = GetOwningPlayerController();
	const ACalyxCharacter* Me = Cast<ACalyxCharacter>(GetOwningPawn());
	if (!PC) return;
	using namespace CalyxHuntHUD;

	const float W = static_cast<float>(Canvas->SizeX);
	const float H = static_cast<float>(Canvas->SizeY);
	const FCalPreferences& Prefs = CalyxPrefs::Get(World);
	// Sub-linear desktop scaling across 960x540 (0.64) -> 720p (0.76) -> 1080p (1.00) -> 1440p (1.24), scaled by user preference
	const float RefScale = FMath::Min(W / 1920.f, H / 1080.f);
	const float BaseS = FMath::Clamp(FMath::Lerp(RefScale, 1.f, 0.28f), 0.64f, 1.85f);
	const float UserScale = FMath::Clamp(Prefs.Scale, 0.75f, 1.50f);
	const float MaxSafeScale = FMath::Clamp(FMath::Min(W / 1040.f, H / 585.f), 0.78f, 2.0f);
	const float S = FMath::Clamp(BaseS * UserScale, 0.56f, MaxSafeScale);
	const float Now = World->GetTimeSeconds();

	const UCalyxGuestSession* Session = PC->GetGameInstance<UCalyxGuestSession>();
	const ACalyxController* Guest = Cast<ACalyxController>(PC);
	const bool bRetry = Session && Session->CanRetry();
	const bool bWaiting = Session && Session->IsWaiting();
	const bool bSocialOpen = Guest && Guest->IsSocialOpen();
	const bool bDesktopOpen = (Guest && Guest->IsDesktopOpen()) || CalyxPrefs::Suspended(World);
	const UCalyxProfileComponent* Profile = nullptr;
	if (Me)
	{
		Profile = Me->Profile;
	}
	const bool bProfileMode = (Profile != nullptr && Profile->Enabled());
	const bool bProfileSetup = bProfileMode && !Profile->Playing();
	const bool bProfileSheetOpen = bProfileMode && Guest && Guest->IsProfileOpen();
	const bool bGamePaused = PC->IsPaused();

	const UHuntPlayerComponent* HuntComp = Me ? Me->FindComponentByClass<UHuntPlayerComponent>() : nullptr;
	const bool bInFoundry = Me && (HuntComp ? HuntComp->IsInFoundry() : BellowBullRules::IsInFoundryYard(Me->GetActorLocation()));
	const UCalyxFittingComponent* Fitting = (!bInFoundry && Me && !bProfileMode) ? Me->FindComponentByClass<UCalyxFittingComponent>() : nullptr;
	const bool bInLoomRange = !bInFoundry && (bProfileMode ? Profile->AtCamp() : (Fitting ? Fitting->InRange() : false));
	const bool bFittingPreview = !bInFoundry && !bProfileMode && Fitting ? Fitting->IsPreviewing() : false;
	// Avoid cursor prompt collision with ESC/desktop menus, profile setup/sheet, pause, social panel, or workshop fitting view
	const bool bJobsOpen = bProfileMode && !bProfileSetup && Guest && Guest->IsJobsOpen();
	const bool bCursor = Guest && Guest->IsCursorFree() && !bSocialOpen && !bFittingPreview && !bJobsOpen
		&& !bProfileSetup && !bProfileSheetOpen && !bDesktopOpen && !bGamePaused && !(Guest && CalyxDebug::IsMenuOpen(*Guest));
	if (bWaiting || bRetry || !Me || bCursor)
	{
		const FString Status = bWaiting ? TEXT("Rejoining the Reach…")
			: bRetry ? TEXT("Connection lost     •     F5  Rejoin     •     Esc  Quit")
			: !Me ? TEXT("Joining the Reach…") : TEXT("Click or press Tab to return to play");
		const FPalette& Ink = Colors();
		const FTextDrawer Label(Canvas);
		const float Strip = (bRetry ? 480.f : bCursor ? 356.f : 270.f) * S;
		FTriBatch Backdrop;
		Backdrop.AddChamferPanel((W - Strip) * 0.5f, 34.f * S, Strip, 42.f * S, 5.f * S, 5.f * S, 5.f * S, 5.f * S,
			WithAlpha(Ink.ScrimDark, 0.94f), WithAlpha(Ink.ScrimSoft, 0.92f), WithAlpha(Ink.Amber, 0.6f), 1.f);
		Backdrop.Flush(Canvas);
		Label.Draw(Status, W * 0.5f, 55.f * S, 13.5f * S, Ink.Ivory, EWeight::Bold, 0.5f, 0.5f, 0.2f * S, 0.80f);
		if (!Me || bWaiting || bRetry) return;
	}

	float Dt = 0.016f;
	FHudState& State = AcquireState(this, World, Now, Dt);
	State.Keys.Sync(Prefs);
	FProfileHudState& ProfileState = AcquireProfileState(this, World, Now);
	if (bProfileMode)
	{
		if (bProfileSetup) MapSurvey();
		UpdateProfileHudState(ProfileState, Profile, Now, Dt, bProfileSetup || bProfileSheetOpen || bDesktopOpen);
	}

	// Hide game HUD cleanly during ESC/desktop menu, focus suspend, profile setup/sheet, or pause overlay
	if (bProfileSetup || bProfileSheetOpen || bDesktopOpen || bGamePaused || bJobsOpen)
	{
		if (Me && !bProfileSetup)
		{
			const double SyncedNow = World->GetGameState()
				? World->GetGameState()->GetServerWorldTimeSeconds()
				: static_cast<double>(Now);
			ConsumeLocalImpacts(Me, State, Now, SyncedNow, /*bSuppressPopups=*/true);
			ConsumeSupportReceipts(Me, State, Now, /*bSuppressPopups=*/true);
		}
		// The job panel stays in view behind the click-to-resume notice, like every other panel.
		if (bJobsOpen && !(Guest->Desktop && Guest->Desktop->IsOpen()))
		{
			FTriBatch Batch(0);
			Batch.SwapWith(State.ReusableTris);
			const FTextDrawer Text(Canvas);
			DrawJobPanel(Batch, Text, *Guest, *Me, State, W, H, UserScale, Now);
			// The map, journal and workshop own the footer. Only show the actual job payout at a giver.
			if (Guest->Jobs->Current() == ECalJobView::Giver && ProfileState.RewardXP > 0)
				DrawProfileRewardToast(Batch, Text, ProfileState, W, H - 20.f * S, S, Now);
			Batch.Flush(Canvas);
			Batch.SwapWith(State.ReusableTris);
		}
		return;
	}

	const float PadX = 26.f * S;
	const float PadY = 20.f * S;
	const float BottomBaselineY = H - 20.f * S;

	// ------------------------------------------------------------------ check workshop fitting mode first

	if (bFittingPreview)
	{
		// Replace combat HUD with polished left-aligned workshop controls so centered character model shines
		FTriBatch Batch(0);
		Batch.SwapWith(State.ReusableTris);
		const FTextDrawer Text(Canvas);
		DrawWorkshopFittingPanel(Batch, Text, Fitting, PadX, PadY, W, H, S, Now);
		Batch.Flush(Canvas);
		Batch.SwapWith(State.ReusableTris);
		return;
	}

	// ------------------------------------------------------------------ gather local player, combat, controller & trail state

	const UCalyxCombatComponent* Combat = Me->Combat.Get();
	const UCalyxSupportComponent* Support = Me->Support.Get();
	const bool bShowNames = Prefs.bNameplates && (Guest ? Guest->bShowNames : true);
	if (!State.bShowNamesInit)
	{
		State.bShowNamesInit = true;
		State.bPrevShowNames = bShowNames;
	}
	else if (bShowNames != State.bPrevShowNames)
	{
		State.bPrevShowNames = bShowNames;
		State.NamesToggleTime = Now;
	}

	const bool bHoldF1 = !bSocialOpen && PC->IsInputKeyDown(EKeys::F1);
	State.HelpOverlayAlpha = FMath::FInterpTo(State.HelpOverlayAlpha, bHoldF1 ? 1.f : 0.f, Dt, bHoldF1 ? 18.f : 14.f);

	const ECalyxWeapon ActiveWeapon = ResolveHeldWeapon(Me, Combat);
	const FCalGearStats ProfileStats = bProfileMode ? Profile->Stats(ActiveWeapon) : FCalGearStats();
	const int32 PlayerMaxHp = bProfileMode ? ResolveProfileMaxHp(HuntComp, ProfileStats) : UHuntPlayerComponent::MaxHp;
	const int32 PlayerHp = HuntComp ? FMath::Clamp(HuntComp->Hp, 0, PlayerMaxHp) : PlayerMaxHp;
	const bool bHasMantle = HuntComp ? HuntComp->bHasMantle : false;
	const bool bEquipped = HuntComp ? HuntComp->bEquipped : false;
	const bool bInvulnerable = HuntComp ? HuntComp->IsInvulnerable() : false;
	const bool bDodging = Me->IsDodging();
	const bool bPlayerDead = (PlayerHp <= 0);
	const bool bPlayerDowned = HuntComp && HuntComp->IsDowned();
	const bool bPlayerBeingRevived = bPlayerDowned && HuntComp->IsBeingRevived();
	const bool bPlayerRescuing = !bPlayerDead && HuntComp && HuntComp->IsRescuing();
	const float PlayerRescueTimeLeft = (bPlayerBeingRevived || bPlayerRescuing)
		? HuntComp->ReviveSecondsLeft()
		: (bPlayerDowned ? HuntComp->DownSecondsLeft() : 0.f);
	const ACalyxCharacter* RevivePromptTarget = (bInFoundry && !bPlayerDead && !bPlayerRescuing && HuntComp)
		? HuntComp->FindRevivePromptTarget()
		: nullptr;
	const bool bCanLeaveFoundry = (!bPlayerDead && !bPlayerRescuing && HuntComp && HuntComp->CanLeaveFoundry());
	const bool bCanEnterFoundry = (!bInFoundry && !bPlayerDead && !bPlayerRescuing && HuntComp && HuntComp->CanEnterFoundry());

	const float Stamina01 = Combat ? Combat->Stamina01() : 1.f;
	const bool bExhausted = Combat ? Combat->IsExhausted() : false;
	const bool bGuarding = Combat ? Combat->IsGuarding() : false;
	const bool bCombatAiming = Combat ? Combat->IsAiming() : Me->bAiming;
	const float ShieldLeft = Combat ? Combat->ShieldTimeLeft() : 0.f;
	const bool bInDome = Combat ? Combat->IsInsideAnyDome() : false;
	const bool bAnySkillCooldown = Combat && (
		Combat->CooldownLeftForSlot(0) > 0.05f || Combat->CooldownLeftForSlot(1) > 0.05f
		|| Combat->CooldownLeftForSlot(2) > 0.05f || Combat->CooldownLeftForSlot(3) > 0.05f);
	const bool bCombatKitBusy = (Combat && (
		Combat->Action() != ECalAction::None || Combat->IsDrawing() || bGuarding || Combat->IsSwapping()
		|| Combat->IsSecondaryCharging() || Combat->IsChanneling() || Combat->IsOverdriveActive()
		|| Combat->Charge() > 0 || bAnySkillCooldown || ShieldLeft > 0.05f || Combat->DomeTimeLeft() > 0.05f))
		|| (Support && (Support->HasActiveCircle() || Support->HasActiveBeam()));

	if (!State.bPlayerInit)
	{
		State.bPlayerInit = true;
		State.PrevPlayerHp = PlayerHp;
		State.PlayerShownHp = static_cast<float>(PlayerHp);
		State.PlayerGhostHp = static_cast<float>(PlayerHp);
		State.bPrevPlayerDowned = bPlayerDowned;
		State.bPrevPlayerDead = bPlayerDead;
		State.LastLoggedPlayerHitTime = HuntComp ? HuntComp->LastHitTime : -1000.f;
		ProfileState.PrevPlayerMaxHp = PlayerMaxHp;
	}
	else if (bProfileMode && PlayerMaxHp != ProfileState.PrevPlayerMaxHp)
	{
		// Re-anchor smoothly after gear changes without flashing a false damage alert
		ProfileState.PrevPlayerMaxHp = PlayerMaxHp;
		State.PrevPlayerHp = PlayerHp;
		State.PlayerShownHp = static_cast<float>(PlayerHp);
		State.PlayerGhostHp = static_cast<float>(PlayerHp);
		State.PlayerGhostHold = 0.f;
	}
	else
	{
		if (PlayerHp < State.PrevPlayerHp)
		{
			State.PlayerHurtTime = Now;
			State.PlayerGhostHold = 0.26f;
		}
		else if (PlayerHp > State.PrevPlayerHp && !State.bPrevPlayerDead && !State.bPrevPlayerDowned)
		{
			const int32 HealDelta = PlayerHp - State.PrevPlayerHp;
			const bool bFromSupport = (Now - State.LastSupportHealTime) >= 0.f && (Now - State.LastSupportHealTime) < 0.45f;
			if (HealDelta >= 5 && !bFromSupport)
			{
				TCHAR ValBuf[20];
				FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("+%d"), HealDelta);
				const bool bFromSalve = bProfileMode && (Now - ProfileState.SalveUseTime) >= 0.f && (Now - ProfileState.SalveUseTime) < 0.85f;
				State.PushCombatLog(ECombatLogKind::HealOrRevive, Now,
					bFromSalve ? TEXT("Healing Salve") : TEXT("Recovered HP"), ValBuf);
			}
		}

		if (HuntComp && HuntComp->LastHitTime > State.LastLoggedPlayerHitTime + KINDA_SMALL_NUMBER
			&& HuntComp->LastDamage > 0 && (Now - HuntComp->LastHitTime) < 1.5f)
		{
			State.LastLoggedPlayerHitTime = HuntComp->LastHitTime;
			TCHAR ValBuf[20];
			FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("-%d"), HuntComp->LastDamage);
			const TCHAR* HitLabel = bGuarding ? TEXT("Guarded hit")
				: ((bInDome || ShieldLeft > 0.05f) ? TEXT("Shielded hit") : TEXT("Damage taken"));
			State.PushCombatLog(ECombatLogKind::DamageTaken, Now, HitLabel, ValBuf);
		}

		if (!State.bPrevPlayerDowned && bPlayerDowned)
		{
			State.PushCombatLog(ECombatLogKind::DamageTaken, Now, TEXT("Downed \u00B7 awaiting revive"), TEXT("DOWN"));
		}
		else if (State.bPrevPlayerDowned && !bPlayerDowned && !bPlayerDead)
		{
			TCHAR ValBuf[20];
			FCString::Snprintf(ValBuf, UE_ARRAY_COUNT(ValBuf), TEXT("+%d"), PlayerHp);
			State.PushCombatLog(ECombatLogKind::HealOrRevive, Now, TEXT("Revived"), ValBuf);
		}
		else if (!State.bPrevPlayerDead && bPlayerDead && !bPlayerDowned)
		{
			State.PushCombatLog(ECombatLogKind::DamageTaken, Now, TEXT("Defeated"), TEXT("FALLEN"));
		}
	}
	State.PrevPlayerHp = PlayerHp;
	State.bPrevPlayerDowned = bPlayerDowned;
	State.bPrevPlayerDead = bPlayerDead;

	State.PlayerShownHp = FMath::FInterpTo(State.PlayerShownHp, static_cast<float>(PlayerHp), Dt, 14.f);
	if (State.PlayerGhostHp < State.PlayerShownHp)
	{
		State.PlayerGhostHp = State.PlayerShownHp;
	}
	else if (State.PlayerGhostHold > 0.f)
	{
		State.PlayerGhostHold -= Dt;
	}
	else
	{
		State.PlayerGhostHp = FMath::FInterpTo(State.PlayerGhostHp, State.PlayerShownHp, Dt, 4.5f);
	}

	State.AimAlpha = FMath::FInterpTo(State.AimAlpha, bCombatAiming ? 1.f : 0.f, Dt, 15.f);
	State.DodgeAlpha = FMath::FInterpTo(State.DodgeAlpha, bDodging ? 1.f : 0.f, Dt, bDodging ? 22.f : 9.f);

	// Consume exact owner hit receipts once per Serial (one local damage number per hit, zero duplicates)
	const double SyncedServerNow = World->GetGameState()
		? World->GetGameState()->GetServerWorldTimeSeconds()
		: static_cast<double>(Now);
	ConsumeLocalImpacts(Me, State, Now, SyncedServerNow);
	ConsumeSupportReceipts(Me, State, Now);

	// The pinned job takes the place of the practice circuit's guide. Its beacons still light when they are walked over.
	const FCalJobLead JobLead = bProfileMode ? CalyxJobUI::Lead(*Me) : FCalJobLead();
	const bool bJobTracked = JobLead.Job != nullptr;

	// Query relay trail state (suppressed inside Redrock Foundry yard)
	FCalyxTrailView TrailView;
	const bool bHasTrail = !bInFoundry && GetCalyxTrailView(PC, TrailView);
	if (bHasTrail)
	{
		if (!State.bTrailInit)
		{
			State.bTrailInit = true;
			State.PrevTrailAwakened = TrailView.Awakened;
		}
		else if (TrailView.Awakened > State.PrevTrailAwakened)
		{
			State.PrevTrailAwakened = TrailView.Awakened;
			State.TrailWakeTime = Now;
		}
		else if (TrailView.Awakened < State.PrevTrailAwakened)
		{
			State.PrevTrailAwakened = TrailView.Awakened;
		}
	}

	// ------------------------------------------------------------------ camera viewpoint & center ray trace

	FVector CamLoc = Me->GetActorLocation() + FVector(0.f, 0.f, 60.f);
	FRotator CamRot = Me->GetControlRotation();
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector CamFwd = CamRot.Vector();
	const FVector PlayerLoc = Me->GetActorLocation();

	const FVector LoomTargetWorld = WeaverLoomPosition() + FVector(0.f, 0.f, 115.f);
	const float DistToLoom = bInFoundry ? BIG_NUMBER : static_cast<float>(FVector::Dist2D(PlayerLoc, LoomTargetWorld));
	const bool bNearLoom = !bInFoundry && (bInLoomRange || (DistToLoom <= WorkshopGuideNearDistCm));

	const float CenterX = W * 0.5f;
	const float CenterY = H * 0.5f;
	FVector RayOrigin = CamLoc;
	FVector RayDir = CamFwd;
	Deproject(CenterX, CenterY, RayOrigin, RayDir);
	if (RayDir.IsNearlyZero())
	{
		RayOrigin = CamLoc;
		RayDir = CamFwd;
	}
	else
	{
		RayDir.Normalize();
	}

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CalyxHudReticle), false, Me);
	if (AActor* ViewTarget = PC->GetViewTarget())
	{
		if (ViewTarget != Me)
		{
			TraceParams.AddIgnoredActor(ViewTarget);
		}
	}
	FHitResult CenterHit;
	bool bHitWorld = false;
	for (int32 Retry = 0; Retry < 4; ++Retry)
	{
		CenterHit.Reset();
		bHitWorld = World->LineTraceSingleByChannel(CenterHit, RayOrigin, RayOrigin + RayDir * 6000.f, ECC_Visibility, TraceParams);
		if (!bHitWorld)
		{
			break;
		}
		if (const AReachMachine* HitMachine = Cast<AReachMachine>(CenterHit.GetActor()))
		{
			if (const UReachMachineRig* Rig = HitMachine->FindComponentByClass<UReachMachineRig>())
			{
				if (Rig->SkipEmpty(CenterHit, TraceParams))
				{
					continue;
				}
			}
		}
		break;
	}
	const AActor* HitActor = bHitWorld ? CenterHit.GetActor() : nullptr;

	// ------------------------------------------------------------------ scan hounds, valley machines & training automatons (unified focus priority)

	TArray<const AScrapHound*, TInlineAllocator<4>> Hounds;
	TArray<const AReachMachine*, TInlineAllocator<12>> Machines;
	TArray<const ACalyxTrainingDummy*, TInlineAllocator<4>> Dummies;
	TArray<const ACalyxPost*, TInlineAllocator<2>> Posts;
	bool bAnyAliveHound = false;
	bool bAnyJawIntact = false;
	bool bAnyWindup = false;
	bool bCloseDangerWindup = false;
	bool bNearOrEngagedHound = false;
	bool bNearOrEngagedMachine = false;
	bool bNearOrEngagedDummy = false;
	bool bNearClaimableHound = false;
	float ClosestClaimableHoundDistSq = BIG_NUMBER;
	FVector ClosestClaimableHoundLoc = FVector::ZeroVector;
	bool bDeadHoundNearby = false;
	bool bDeadHoundPersonalSalvage = false;
	const AReachMachine* SalvagePromptMachine = nullptr;
	float BestSalvageDistSq = BIG_NUMBER;

	bool bHasOffscreenWindup = false;
	bool bOffscreenWindupGold = false;
	FVector OffscreenThreatLoc = FVector::ZeroVector;
	float BestOffscreenWindup = 0.f;

	const AActor* PrimaryFocusActor = nullptr;
	float BestPrimaryScore = BIG_NUMBER;
	const AScrapHound* ReticleHound = nullptr;
	const AReachMachine* ReticleMachine = nullptr;
	int32 ReticleMachinePart = INDEX_NONE;
	const ACalyxTrainingDummy* ReticleDummy = nullptr;
	const ABellowBull* PrimaryBull = nullptr;
	const ABellowBull* ReticleBull = nullptr;
	int32 ReticleBullPart = INDEX_NONE;
	bool bNearOrEngagedBull = false;
	bool bBullSalvageWaiting = false;
	bool bCanSalvageBull = false;
	int32 GoldRingSoakers = 0;
	bool bMeInGoldRing = false;
	bool bReticleOnEnemy = false;
	bool bReticleOnWeak = false;

	// Prune stale local bull hit deduplication records
	for (int32 I = State.RecentLocalBullHits.Num() - 1; I >= 0; --I)
	{
		if (!State.RecentLocalBullHits[I].Bull.IsValid() || (Now - State.RecentLocalBullHits[I].When) > 0.35f)
		{
			State.RecentLocalBullHits.RemoveAtSwap(I);
		}
	}

	if (bInFoundry)
	{
		// Scan Redrock Foundry Alpha Bellow-Bull (suppressing distant Emerald Reach scans)
		float BestBullDistSq = BIG_NUMBER;
		for (TActorIterator<ABellowBull> It(World); It; ++It)
		{
			const ABellowBull* Bull = *It;
			if (!IsValid(Bull) || Bull->IsActorBeingDestroyed() || Bull->IsHidden())
			{
				continue;
			}
			const float DistSq = static_cast<float>(FVector::DistSquared2D(PlayerLoc, Bull->GetActorLocation()));
			if (DistSq < BestBullDistSq)
			{
				BestBullDistSq = DistSq;
				PrimaryBull = Bull;
			}
		}

		if (PrimaryBull)
		{
			FBullTrack& Track = State.Bulls.FindOrAdd(TWeakObjectPtr<const ABellowBull>(PrimaryBull));
			const int32 CurHp = FMath::Max(0, PrimaryBull->Hp());
			const uint32 CurEpoch = PrimaryBull->Epoch();
			const uint32 CurHitSerial = PrimaryBull->LastHitSerial();
			const uint8 CurBrokenMask = PrimaryBull->BrokenMask();
			const bool bDead = PrimaryBull->IsDead();

			if (!Track.bInit || Track.LastEpoch != CurEpoch)
			{
				Track.bInit = true;
				Track.LastEpoch = CurEpoch;
				Track.LastHitSerial = CurHitSerial;
				Track.PrevBrokenMask = CurBrokenMask;
				Track.ShownHp = static_cast<float>(CurHp);
				Track.GhostHp = static_cast<float>(CurHp);
				Track.GhostHold = 0.f;
				Track.bWasDead = bDead;
				Track.EventPops.Reset();
				if (bDead)
				{
					Track.DeathTime = Now - 2.f;
				}
			}
			else
			{
				if (CurHitSerial != Track.LastHitSerial)
				{
					Track.LastHitSerial = CurHitSerial;
					const float HitAge = PrimaryBull->LastHitAge();
					const int32 HitDmg = PrimaryBull->LastHitDamage();
					if (HitAge >= 0.f && HitAge < 1.0f && HitDmg > 0)
					{
						Track.LastSeenHitTime = Now;
						Track.GhostHold = 0.24f;

						// Deduplicate against exact owner local impact popups so local hits never double-draw
						bool bMatchedLocal = false;
						for (int32 I = 0; I < State.RecentLocalBullHits.Num(); ++I)
						{
							const FRecentLocalBullHit& LocHit = State.RecentLocalBullHits[I];
							if (LocHit.Bull.Get() == PrimaryBull && LocHit.Amount == HitDmg && (Now - LocHit.When) <= 0.25f)
							{
								State.RecentLocalBullHits.RemoveAt(I);
								bMatchedLocal = true;
								break;
							}
						}

						if (!bMatchedLocal)
						{
							static const float SharedScatter[6] = { -22.f, 24.f, -34.f, 32.f, -12.f, 16.f };
							++Track.SharedPopSeq;
							const FBellowBullHitRep& Rep = PrimaryBull->LastHitInfo();
							FVector HitAnchor = PrimaryBull->LastHitLocation();
							if (HitAnchor.IsNearlyZero())
							{
								HitAnchor = PrimaryBull->TargetCenter();
							}

							FDamagePop Pop;
							Pop.Amount = HitDmg;
							Pop.bWeak = Rep.IsWeak();
							Pop.bExposed = Rep.WasExposed();
							Pop.bEmpowered = Rep.WasEmpowered();
							Pop.bSecondary = true;
							Pop.SpawnTime = Now;
							Pop.WorldAnchor = HitAnchor + FVector(0.f, 0.f, Pop.bWeak ? 18.f : 26.f);
							Pop.DriftX = SharedScatter[Track.SharedPopSeq % UE_ARRAY_COUNT(SharedScatter)];

							if (Track.EventPops.Num() >= 8)
							{
								Track.EventPops.RemoveAt(0);
							}
							Track.EventPops.Add(Pop);
						}
					}
				}

				const uint8 NewlyBroken = static_cast<uint8>(CurBrokenMask & ~Track.PrevBrokenMask);
				if ((NewlyBroken & BellowBullRules::BothValvesMask) != 0)
				{
					const bool bLeftNew = (NewlyBroken & BellowBullRules::LeftValveBit) != 0;
					const bool bRightNew = (NewlyBroken & BellowBullRules::RightValveBit) != 0;
					const int32 PartForAnchor = bLeftNew ? BellowBullRules::LeftValvePart : BellowBullRules::RightValvePart;

					FDamagePop BreakPop;
					BreakPop.bEventBanner = true;
					BreakPop.bWeak = true;
					BreakPop.EventColor = Colors().TealBright;
					BreakPop.SpawnTime = Now;
					BreakPop.WorldAnchor = PrimaryBull->PartCenter(PartForAnchor) + FVector(0.f, 0.f, 42.f);
					if (PrimaryBull->AreBothValvesBroken())
					{
						BreakPop.EventLabel = TEXT("BOTH VALVES BROKEN \u00B7 SWEEP OFF");
						State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, TEXT("Bellow-Bull: Both Valves"), TEXT("BREAK"));
					}
					else if (bLeftNew && !bRightNew)
					{
						BreakPop.EventLabel = TEXT("LEFT VALVE BROKEN \u00B7 SAFE LEFT");
						State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, TEXT("Bellow-Bull: Left Valve"), TEXT("BREAK"));
					}
					else
					{
						BreakPop.EventLabel = TEXT("RIGHT VALVE BROKEN \u00B7 SAFE RIGHT");
						State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, TEXT("Bellow-Bull: Right Valve"), TEXT("BREAK"));
					}

					if (Track.EventPops.Num() >= 8)
					{
						Track.EventPops.RemoveAt(0);
					}
					Track.EventPops.Add(BreakPop);
				}
				Track.PrevBrokenMask = CurBrokenMask;
			}

			if (bDead && !Track.bWasDead)
			{
				Track.DeathTime = Now;
				State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, TEXT("Alpha Bellow-Bull"), TEXT("DOWN"));
			}
			Track.bWasDead = bDead;

			Track.ShownHp = FMath::FInterpTo(Track.ShownHp, static_cast<float>(CurHp), Dt, 13.f);
			if (Track.GhostHp < Track.ShownHp)
			{
				Track.GhostHp = Track.ShownHp;
			}
			else if (Track.GhostHold > 0.f)
			{
				Track.GhostHold -= Dt;
			}
			else
			{
				Track.GhostHp = FMath::FInterpTo(Track.GhostHp, Track.ShownHp, Dt, 4.2f);
			}

			if (!bDead)
			{
				const bool bBullUnderReticle = (bHitWorld && HitActor == PrimaryBull);
				if (bBullUnderReticle)
				{
					bReticleOnEnemy = true;
					ReticleBull = PrimaryBull;
					ReticleBullPart = PrimaryBull->HitPart(CenterHit);
					if (ReticleBullPart != INDEX_NONE && PrimaryBull->IsPartExposed(ReticleBullPart))
					{
						bReticleOnWeak = true;
					}
				}

				const float DistToBull = static_cast<float>(FVector::Dist2D(PlayerLoc, PrimaryBull->GetActorLocation()));
				if (PrimaryBull->IsEngaged() || DistToBull < 2200.f || (bBullUnderReticle && bCombatAiming))
				{
					bNearOrEngagedBull = true;
				}

				const EBellowBullTelegraph BullTell = PrimaryBull->ActiveTelegraph();
				if (BullTell != EBellowBullTelegraph::None)
				{
					bAnyWindup = true;
					if (BullTell == EBellowBullTelegraph::GoldRing)
					{
						GoldRingSoakers = CountGoldRingSoakers(World, PrimaryBull, Me, bMeInGoldRing);
					}

					const FVector TellLoc = (BullTell == EBellowBullTelegraph::GoldRing || BullTell == EBellowBullTelegraph::Circle)
						? PrimaryBull->CastOrigin()
						: PrimaryBull->TargetCenter();
					FVector2D TellScr = FVector2D::ZeroVector;
					if (!IsWorldPointOnScreen(this, CamLoc, CamFwd, TellLoc, W, H, 28.f * S, TellScr))
					{
						const float W01 = FMath::Clamp(PrimaryBull->CastProgress01(), 0.25f, 1.f);
						bHasOffscreenWindup = true;
						bOffscreenWindupGold = (BullTell == EBellowBullTelegraph::GoldRing);
						OffscreenThreatLoc = TellLoc;
						BestOffscreenWindup = W01;
					}
				}
			}
			else
			{
				bBullSalvageWaiting = HuntComp && HuntComp->HasUnclaimedSalvage(PrimaryBull);
				bCanSalvageBull = HuntComp && HuntComp->CanSalvage(PrimaryBull);
			}
		}
	}
	else
	{
	for (TActorIterator<AScrapHound> It(World); It; ++It)
	{
		const AScrapHound* Hound = *It;
		if (!IsValid(Hound) || Hound->IsActorBeingDestroyed() || Hound->IsHidden())
		{
			continue;
		}
		Hounds.Add(Hound);

		FHoundTrack& Track = State.Hounds.FindOrAdd(TWeakObjectPtr<const AScrapHound>(Hound));
		const int32 CurHp = FMath::Max(0, Hound->Hp);
		const int32 CurJawHp = FMath::Max(0, Hound->JawHp);
		const bool bDead = Hound->IsDead() || CurHp <= 0;

		if (Track.ShownHp < 0.f)
		{
			Track.ShownHp = static_cast<float>(CurHp);
			Track.GhostHp = static_cast<float>(CurHp);
			Track.PrevJawHp = CurJawHp;
			Track.LastSeenHitTime = Hound->LastHitTime;
			Track.bWasDead = bDead;
			if (bDead)
			{
				Track.DeathTime = Now - 2.f;
			}
		}

		// Preserve public health ghost & HitFX timing without duplicating local damage numbers
		if (Hound->LastHitTime > 0.f
			&& Hound->LastHitTime > Track.LastSeenHitTime + KINDA_SMALL_NUMBER
			&& Hound->LastDamage > 0
			&& (Now - Hound->LastHitTime) < 0.8f)
		{
			Track.LastSeenHitTime = Hound->LastHitTime;
			Track.GhostHold = 0.24f;
		}

		if (Hound->MaxJawHp > 0 && Track.PrevJawHp > 0 && CurJawHp <= 0)
		{
			Track.JawBreakTime = Now;
			State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, TEXT("Scrap-Hound: Jaw"), TEXT("BREAK"));
			FDamagePop BreakPop;
			BreakPop.bJawBreak = true;
			BreakPop.bWeak = true;
			BreakPop.SpawnTime = Now;
			BreakPop.WorldAnchor = HoundJawWorld(Hound) + FVector(0.f, 0.f, 34.f);
			BreakPop.DriftX = 0.f;
			if (Track.EventPops.Num() >= 4)
			{
				Track.EventPops.RemoveAt(0);
			}
			Track.EventPops.Add(BreakPop);
		}
		Track.PrevJawHp = CurJawHp;

		if (bDead && !Track.bWasDead)
		{
			Track.DeathTime = Now;
			State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, TEXT("Scrap-Hound"), TEXT("DOWN"));
		}
		Track.bWasDead = bDead;

		Track.ShownHp = FMath::FInterpTo(Track.ShownHp, static_cast<float>(CurHp), Dt, 13.f);
		if (Track.GhostHp < Track.ShownHp)
		{
			Track.GhostHp = Track.ShownHp;
		}
		else if (Track.GhostHold > 0.f)
		{
			Track.GhostHold -= Dt;
		}
		else
		{
			Track.GhostHp = FMath::FInterpTo(Track.GhostHp, Track.ShownHp, Dt, 4.2f);
		}

		const FVector TorsoW = HoundTorsoWorld(Hound);
		const float DistToPlayer = static_cast<float>(FVector::Dist(PlayerLoc, TorsoW));

		if (bDead)
		{
			const bool bCanClaimHound = HuntComp
				? HuntComp->CanSalvage(Hound)
				: (!bHasMantle && DistToPlayer <= AScrapHound::LootClaimRadius);
			if (bCanClaimHound)
			{
				bNearClaimableHound = true;
				if (DistToPlayer * DistToPlayer < ClosestClaimableHoundDistSq)
				{
					ClosestClaimableHoundDistSq = DistToPlayer * DistToPlayer;
					ClosestClaimableHoundLoc = Hound->GetActorLocation();
				}
				bDeadHoundNearby = true;
				if (bProfileMode)
				{
					bDeadHoundPersonalSalvage = true;
				}
			}
			else if (bProfileMode && DistToPlayer <= 1650.f && HuntComp && HuntComp->HasUnclaimedSalvage(Hound))
			{
				bDeadHoundPersonalSalvage = true;
				if (ClosestClaimableHoundLoc.IsNearlyZero())
				{
					ClosestClaimableHoundLoc = Hound->GetActorLocation();
				}
			}
			else if (!bHasMantle && DistToPlayer > AScrapHound::LootClaimRadius && DistToPlayer <= 1650.f)
			{
				bDeadHoundNearby = true;
				if (ClosestClaimableHoundLoc.IsNearlyZero())
				{
					ClosestClaimableHoundLoc = Hound->GetActorLocation();
				}
			}
			continue;
		}

		bAnyAliveHound = true;
		if (Hound->MaxJawHp > 0 && CurJawHp > 0)
		{
			bAnyJawIntact = true;
		}

		const float Windup = FMath::Clamp(Hound->Windup01(), 0.f, 1.f);
		const bool bHoundEngaged = (Hound->GetPhase() != EScrapHoundPhase::Patrol) || (CurHp < Hound->MaxHp);
		if (Windup > 0.10f)
		{
			bAnyWindup = true;
			if (DistToPlayer < 950.f)
			{
				bCloseDangerWindup = true;
				FVector2D ThreatScr = FVector2D::ZeroVector;
				if (!IsWorldPointOnScreen(this, CamLoc, CamFwd, TorsoW, W, H, 24.f * S, ThreatScr) && Windup > BestOffscreenWindup)
				{
					bHasOffscreenWindup = true;
					OffscreenThreatLoc = TorsoW;
					BestOffscreenWindup = Windup;
				}
			}
		}

		// Reticle trace alignment check against torso and exact 34 cm jaw weakpoint sphere
		bool bHoundUnderReticle = (HitActor == Hound);
		bool bJawUnderReticle = false;

		if (Hound->MaxJawHp > 0 && CurJawHp > 0)
		{
			if (bHitWorld && HitActor == Hound && Hound->IsJawHit(CenterHit))
			{
				bJawUnderReticle = true;
				bHoundUnderReticle = true;
			}
			else if (!bHitWorld || HitActor != Hound)
			{
				float AlongJaw = 0.f;
				const float PerpJaw = RayToPointDistance(RayOrigin, RayDir, HoundJawWorld(Hound), AlongJaw);
				const bool bJawClear = !bHitWorld || CenterHit.Distance >= AlongJaw - JawWeakpointRadiusCm;
				if (AlongJaw > 25.f && AlongJaw < 4200.f && PerpJaw <= JawWeakpointRadiusCm && bJawClear)
				{
					bJawUnderReticle = true;
					bHoundUnderReticle = true;
				}
			}
		}

		if (!bHoundUnderReticle)
		{
			float AlongTorso = 0.f;
			const float PerpTorso = RayToPointDistance(RayOrigin, RayDir, TorsoW, AlongTorso);
			const bool bTorsoClear = !bHitWorld || HitActor == Hound || CenterHit.Distance >= AlongTorso - 75.f;
			if (AlongTorso > 25.f && AlongTorso < 4200.f && PerpTorso <= 68.f && bTorsoClear)
			{
				bHoundUnderReticle = true;
			}
		}

		if (bHoundUnderReticle)
		{
			bReticleOnEnemy = true;
			ReticleHound = Hound;
		}
		if (bJawUnderReticle)
		{
			bReticleOnWeak = true;
		}

		if (DistToPlayer < 1050.f || (bHoundEngaged && DistToPlayer < 2200.f) || (bHoundUnderReticle && bCombatAiming))
		{
			bNearOrEngagedHound = true;
		}

		const FProjPoint TorsoPr = ProjectSafe(this, CamLoc, CamFwd, TorsoW, W, H, 120.f * S);
		if (TorsoPr.bValid && DistToPlayer < 4200.f)
		{
			const float ScreenDist = static_cast<float>(FVector2D::Distance(TorsoPr.Pos, FVector2D(CenterX, CenterY)));
			const float EngageBonus = (bHoundEngaged || (Now - Track.LastSeenHitTime) < 4.f) ? -320.f : 0.f;
			const float Score = (bHoundUnderReticle ? 0.f : 1000.f) + EngageBonus + ScreenDist + DistToPlayer * 0.15f;
			if (Score < BestPrimaryScore)
			{
				BestPrimaryScore = Score;
				PrimaryFocusActor = Hound;
			}
		}
	}

	// Scan valley Reach Machines (Fanear & Sower)
	for (TActorIterator<AReachMachine> It(World); It; ++It)
	{
		const AReachMachine* Machine = *It;
		if (!IsValid(Machine) || Machine->IsActorBeingDestroyed() || Machine->IsHidden())
		{
			continue;
		}

		const FVector BodyW = Machine->TargetCenter();
		const float DistToPlayer = static_cast<float>(FVector::Dist(PlayerLoc, BodyW));
		if (DistToPlayer > 4800.f)
		{
			continue;
		}
		Machines.Add(Machine);

		FMachineTrack& Track = State.Machines.FindOrAdd(TWeakObjectPtr<const AReachMachine>(Machine));
		const int32 CurHp = FMath::Max(0, Machine->Hp());
		const uint32 CurEpoch = Machine->Epoch();
		const uint32 CurHitSerial = Machine->LastHitSerial();
		const uint32 CurFuelSerial = Machine->FuelBurstSerial();
		const uint8 CurBrokenMask = Machine->BrokenMask();
		const bool bDead = Machine->IsDead() || CurHp <= 0;

		if (!Track.bInit || Track.LastEpoch != CurEpoch)
		{
			Track.bInit = true;
			Track.LastEpoch = CurEpoch;
			Track.LastHitSerial = CurHitSerial;
			Track.LastFuelBurstSerial = CurFuelSerial;
			Track.PrevBrokenMask = CurBrokenMask;
			Track.ShownHp = static_cast<float>(CurHp);
			Track.GhostHp = static_cast<float>(CurHp);
			Track.GhostHold = 0.f;
			Track.bWasDead = bDead;
			if (bDead)
			{
				Track.DeathTime = Now - 2.f;
			}
		}
		else
		{
			if (CurHitSerial != Track.LastHitSerial)
			{
				Track.LastHitSerial = CurHitSerial;
				const float HitAge = Machine->LastHitAge();
				if (HitAge >= 0.f && HitAge < 1.0f)
				{
					Track.LastSeenHitTime = Now;
					Track.GhostHold = 0.24f;
				}
			}

			// Emit quiet one-shot event callouts on newly broken parts (Fans / Plow) or Fuel Rupture
			const uint8 NewlyBroken = static_cast<uint8>(CurBrokenMask & ~Track.PrevBrokenMask);
			if (NewlyBroken != 0)
			{
				const bool bFuelDetonated = (CurFuelSerial != Track.LastFuelBurstSerial);
				for (uint8 Bit = 0; Bit < FCalMachine::MaxParts; ++Bit)
				{
					if ((NewlyBroken & static_cast<uint8>(1u << Bit)) == 0)
					{
						continue;
					}
					if (const FCalMachinePart* Part = CalyxMachines::FindPartByBit(Machine->Kind(), Bit))
					{
						if (Part->bFuel && bFuelDetonated)
						{
							continue; // Covered by FUEL RUPTURE banner below
						}
						TCHAR BreakBuf[80];
						FCString::Snprintf(BreakBuf, UE_ARRAY_COUNT(BreakBuf), TEXT("%s: %s"), Machine->DisplayName(), Part->Name);
						State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, BreakBuf, TEXT("BREAK"));

						FDamagePop Pop;
						Pop.bEventBanner = true;
						Pop.bWeak = true;
						Pop.EventLabel = FString::Printf(TEXT("%s BROKEN"), *FString(Part->Name).ToUpper());
						Pop.EventColor = Colors().TealBright;
						Pop.SpawnTime = Now;
						Pop.WorldAnchor = Machine->PartCenter(static_cast<int32>(Bit)) + FVector(0.f, 0.f, 34.f);
						if (Track.EventPops.Num() >= 4)
						{
							Track.EventPops.RemoveAt(0);
						}
						Track.EventPops.Add(Pop);
					}
				}
			}
			Track.PrevBrokenMask = CurBrokenMask;

			if (CurFuelSerial != Track.LastFuelBurstSerial)
			{
				Track.LastFuelBurstSerial = CurFuelSerial;
				const float BurstAge = Machine->FuelBurstAge();
				if (BurstAge >= 0.f && BurstAge < 1.2f)
				{
					TCHAR FuelBuf[80];
					FCString::Snprintf(FuelBuf, UE_ARRAY_COUNT(FuelBuf), TEXT("%s: Fuel"), Machine->DisplayName());
					State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, FuelBuf, TEXT("BLAST"));

					FDamagePop Pop;
					Pop.bEventBanner = true;
					Pop.bWeak = true;
					Pop.EventLabel = TEXT("FUEL RUPTURE");
					Pop.EventColor = Colors().EmberBright;
					Pop.SpawnTime = Now;
					Pop.WorldAnchor = BodyW + FVector(0.f, 0.f, 52.f);
					if (Track.EventPops.Num() >= 4)
					{
						Track.EventPops.RemoveAt(0);
					}
					Track.EventPops.Add(Pop);
				}
			}
		}

		if (bDead && !Track.bWasDead)
		{
			Track.DeathTime = Now;
			State.PushCombatLog(ECombatLogKind::BreakOrDefeat, Now, Machine->DisplayName(), TEXT("DOWN"));
		}
		Track.bWasDead = bDead;

		Track.ShownHp = FMath::FInterpTo(Track.ShownHp, static_cast<float>(CurHp), Dt, 13.f);
		if (Track.GhostHp < Track.ShownHp)
		{
			Track.GhostHp = Track.ShownHp;
		}
		else if (Track.GhostHold > 0.f)
		{
			Track.GhostHold -= Dt;
		}
		else
		{
			Track.GhostHp = FMath::FInterpTo(Track.GhostHp, Track.ShownHp, Dt, 4.2f);
		}

		if (bDead)
		{
			if (HuntComp && HuntComp->CanSalvage(Machine))
			{
				const float Dist2DSq = static_cast<float>(FVector::DistSquared2D(PlayerLoc, Machine->GetActorLocation()));
				if (Dist2DSq <= FMath::Square(AReachMachine::LootClaimRadius) && Dist2DSq < BestSalvageDistSq)
				{
					BestSalvageDistSq = Dist2DSq;
					SalvagePromptMachine = Machine;
				}
			}
			continue;
		}

		const bool bMachineWinding = Machine->IsWindingUp();
		const bool bMachineAttacking = Machine->IsAttacking();
		const bool bMachineEngaged = Machine->IsEngaged() || (CurHp < Machine->MaxHp()) || (Now - Track.LastSeenHitTime) < 5.f;
		const float W01 = bMachineAttacking ? 1.f : FMath::Clamp(Machine->Windup01(), 0.f, 1.f);

		if (W01 > 0.10f)
		{
			bAnyWindup = true;
			FVector UnusedFwd;
			float UnusedLen = 0.f;
			float UnusedTrack = 0.f;
			const bool bInLane = IsPlayerInReachAttackLane(Machine, PlayerLoc, UnusedFwd, UnusedLen, UnusedTrack);
			if (bInLane || DistToPlayer < 850.f)
			{
				FVector2D ThreatScr = FVector2D::ZeroVector;
				if (!IsWorldPointOnScreen(this, CamLoc, CamFwd, BodyW, W, H, 24.f * S, ThreatScr) && W01 > BestOffscreenWindup)
				{
					bHasOffscreenWindup = true;
					OffscreenThreatLoc = BodyW;
					BestOffscreenWindup = W01;
				}
			}
		}

		const bool bMachineUnderReticle = (bHitWorld && HitActor == Machine);
		if (bMachineUnderReticle)
		{
			bReticleOnEnemy = true;
			ReticleMachine = Machine;
			ReticleMachinePart = Machine->HitPart(CenterHit);
			if (ReticleMachinePart != INDEX_NONE && Machine->IsPartExposed(ReticleMachinePart))
			{
				bReticleOnWeak = true;
			}
		}

		if (DistToPlayer < 1050.f || (bMachineEngaged && DistToPlayer < 2400.f) || (bMachineUnderReticle && bCombatAiming))
		{
			bNearOrEngagedMachine = true;
		}

		const FProjPoint BodyPr = ProjectSafe(this, CamLoc, CamFwd, BodyW, W, H, 120.f * S);
		if (BodyPr.bValid && DistToPlayer < 4200.f)
		{
			const float ScreenDist = static_cast<float>(FVector2D::Distance(BodyPr.Pos, FVector2D(CenterX, CenterY)));
			const float EngageBonus = (bMachineEngaged || W01 > 0.1f || Machine->IsFuelFuseLit()) ? -320.f : 0.f;
			const float Score = (bMachineUnderReticle ? 0.f : 1000.f) + EngageBonus + ScreenDist + DistToPlayer * 0.15f;
			if (Score < BestPrimaryScore)
			{
				BestPrimaryScore = Score;
				PrimaryFocusActor = Machine;
			}
		}
	}

	// Scan real Training Automaton actors (ground pivot around (-1110, 930, 0) near spawn)
	const FVector PlayerFeetLoc = PlayerLoc - FVector(0.f, 0.f, 92.f);
	for (TActorIterator<ACalyxTrainingDummy> It(World); It; ++It)
	{
		const ACalyxTrainingDummy* Dummy = *It;
		if (!IsValid(Dummy) || Dummy->IsActorBeingDestroyed() || Dummy->IsHidden())
		{
			continue;
		}
		Dummies.Add(Dummy);

		FDummyTrack& Track = State.Dummies.FindOrAdd(TWeakObjectPtr<const ACalyxTrainingDummy>(Dummy));
		const int32 CurHp = FMath::Max(0, Dummy->GetHp());
		const uint32 CurEpoch = Dummy->Epoch();
		const uint32 CurHitId = Dummy->GetLastHitId();

		if (!Track.bInit || Track.LastEpoch != CurEpoch)
		{
			Track.bInit = true;
			Track.LastEpoch = CurEpoch;
			Track.LastSeenHitId = CurHitId;
			Track.ShownHp = static_cast<float>(CurHp);
			Track.GhostHp = static_cast<float>(CurHp);
			Track.GhostHold = 0.f;
		}
		else if (CurHitId > Track.LastSeenHitId)
		{
			Track.LastSeenHitId = CurHitId;
			Track.LastSeenHitTime = Now;
			Track.GhostHold = 0.24f;
		}

		Track.ShownHp = FMath::FInterpTo(Track.ShownHp, static_cast<float>(CurHp), Dt, 13.f);
		if (Track.GhostHp < Track.ShownHp)
		{
			Track.GhostHp = Track.ShownHp;
		}
		else if (Track.GhostHold > 0.f)
		{
			Track.GhostHold -= Dt;
		}
		else
		{
			Track.GhostHp = FMath::FInterpTo(Track.GhostHp, Track.ShownHp, Dt, 4.2f);
		}

		const FVector BodyW = Dummy->GetBodyWorldLocation();
		const FVector CrownW = Dummy->GetCrownWorldLocation();
		const float DistToPlayer = static_cast<float>(FVector::Dist(PlayerLoc, BodyW));
		const bool bDown = Dummy->IsDown();
		const bool bEngaged = !bDown && (Dummy->IsEngaged() || Dummy->IsExposed() || CurHp < Dummy->GetMaxHp() || (Now - Track.LastSeenHitTime) < 5.f);

		if (!bDown && Dummy->IsWindingUp())
		{
			const float W01 = FMath::Clamp(Dummy->Charge01(), 0.f, 1.f);
			if (W01 > 0.10f)
			{
				bAnyWindup = true;
				if (FTrainingDummyCore::IsPointInPulseCylinder(Dummy->GetActorLocation(), PlayerFeetLoc))
				{
					FVector2D DummyScr = FVector2D::ZeroVector;
					if (!IsWorldPointOnScreen(this, CamLoc, CamFwd, BodyW, W, H, 24.f * S, DummyScr) && W01 > BestOffscreenWindup)
					{
						bHasOffscreenWindup = true;
						OffscreenThreatLoc = BodyW;
						BestOffscreenWindup = W01;
					}
				}
			}
		}

		bool bDummyUnderReticle = (!bDown && HitActor == Dummy);
		bool bCrownUnderReticle = false;

		if (!bDown)
		{
			if (bHitWorld && HitActor == Dummy && Dummy->IsWeakHit(CenterHit))
			{
				bCrownUnderReticle = true;
				bDummyUnderReticle = true;
			}
			else if (!bHitWorld || HitActor != Dummy)
			{
				float AlongCrown = 0.f;
				const float PerpCrown = RayToPointDistance(RayOrigin, RayDir, CrownW, AlongCrown);
				const bool bCrownClear = !bHitWorld || CenterHit.Distance >= AlongCrown - DummyCrownRadiusCm;
				if (AlongCrown > 25.f && AlongCrown < 4200.f && PerpCrown <= DummyCrownRadiusCm && bCrownClear)
				{
					bCrownUnderReticle = true;
					bDummyUnderReticle = true;
				}
			}
		}

		if (bDummyUnderReticle)
		{
			bReticleOnEnemy = true;
			ReticleDummy = Dummy;
		}
		if (bCrownUnderReticle)
		{
			bReticleOnWeak = true;
		}

		if (DistToPlayer < 950.f || (bEngaged && DistToPlayer < 2400.f) || (bDummyUnderReticle && bCombatAiming))
		{
			bNearOrEngagedDummy = true;
		}

		if (!bDown || DistToPlayer < 1600.f)
		{
			const FProjPoint BodyPr = ProjectSafe(this, CamLoc, CamFwd, BodyW, W, H, 120.f * S);
			if (BodyPr.bValid && DistToPlayer < 3800.f)
			{
				const float ScreenDist = static_cast<float>(FVector2D::Distance(BodyPr.Pos, FVector2D(CenterX, CenterY)));
				const float EngageBonus = bEngaged ? -320.f : 0.f;
				const float Score = (bDummyUnderReticle ? 0.f : 1000.f) + EngageBonus + ScreenDist + DistToPlayer * 0.15f;
				if (Score < BestPrimaryScore)
				{
					BestPrimaryScore = Score;
					PrimaryFocusActor = Dummy;
				}
			}
		}
	}

	// Legacy practice post ONLY during -CalyxPilot when visible, collidable, and no Hound, Machine, or Automaton exists
	if (!bInFoundry && Me->IsPracticePilot() && Hounds.Num() == 0 && Machines.Num() == 0 && Dummies.Num() == 0)
	{
		for (TActorIterator<ACalyxPost> It(World); It; ++It)
		{
			const ACalyxPost* Post = *It;
			if (!IsValid(Post) || Post->IsActorBeingDestroyed() || Post->IsHidden() || !Post->GetActorEnableCollision())
			{
				continue;
			}
			Posts.Add(Post);
			FPostTrack& PT = State.Posts.FindOrAdd(TWeakObjectPtr<const ACalyxPost>(Post));
			if (Post->LastHit > PT.LastSeenHitTime + KINDA_SMALL_NUMBER && (Now - Post->LastHit) < 0.6f)
			{
				PT.LastSeenHitTime = Post->LastHit;
				PT.GhostHold = 0.22f;
			}
			if (PT.GhostHp < Post->ShownHp)
			{
				PT.GhostHp = Post->ShownHp;
			}
			else if (PT.GhostHold > 0.f)
			{
				PT.GhostHold -= Dt;
			}
			else
			{
				PT.GhostHp = FMath::FInterpTo(PT.GhostHp, Post->ShownHp, Dt, 4.5f);
			}
			if (HitActor == Post && Post->Hp > 0)
			{
				bReticleOnEnemy = true;
			}
		}
	}
	} // end !bInFoundry Reach scans

	// Separate hunt prompt appears only outside Foundry for Scrap-Hound when close/engaged/claimable or mantle awaits equipping
	int32 HuntPromptStage = -1;
	if (!bInFoundry)
	{
		if (!bProfileMode && bHasMantle && !bEquipped)
		{
			HuntPromptStage = 3;
		}
		else if (bProfileMode ? bDeadHoundPersonalSalvage : (bDeadHoundNearby && !bHasMantle))
		{
			HuntPromptStage = 2;
		}
		else if (bAnyAliveHound && bNearOrEngagedHound)
		{
			HuntPromptStage = bAnyJawIntact ? 0 : 1;
		}
	}

	if (HuntPromptStage != State.LastHuntStage)
	{
		State.LastHuntStage = HuntPromptStage;
		State.HuntStageTime = Now;
	}

	// Economize stamina & combat dock softly when peacefully exploring; brighten cleanly during combat/action
	const bool bCombatActive = bNearOrEngagedHound || bNearOrEngagedMachine || bNearOrEngagedDummy || bNearOrEngagedBull
		|| bCombatKitBusy || bCombatAiming || bAnyWindup || (Now - State.HitConfirmTime < 3.5f);
	const bool bWantStamina = Combat && (Stamina01 < 0.995f || bExhausted || bDodging || Me->bSprinting || bCombatActive);
	State.StaminaAlpha = FMath::FInterpTo(State.StaminaAlpha, bWantStamina ? 1.f : 0.f, Dt, bWantStamina ? 12.f : 3.5f);
	State.CombatDockAlpha = FMath::FInterpTo(State.CombatDockAlpha, bCombatActive ? 1.f : 0.f, Dt, bCombatActive ? 10.f : 3.0f);

	const float WantFooter = (bCombatAiming || bAnyWindup) ? 0.50f : 0.92f;
	State.FooterAlpha = FMath::FInterpTo(State.FooterAlpha, WantFooter, Dt, 7.f);

	const float ElapsedSinceStart = Now - State.FirstDrawTime;
	const float InitialHelpAlpha = 1.f - FMath::SmoothStep(5.8f, 7.8f, ElapsedSinceStart);

	// ------------------------------------------------------------------ render layered HUD

	// Gather live player pawns once per frame from GameState->PlayerArray (reused by nameplates, party frames & minimap)
	TArray<const ACalyxCharacter*, TInlineAllocator<24>> LiveChars;
	GatherLiveCharacters(World, State, Now, Me, LiveChars);

	const ACalyxPlayerState* SelfPS = Me->GetPlayerState<ACalyxPlayerState>();
	const bool bHasPendingInvite = (SelfPS != nullptr && SelfPS->HasPendingPartyInvite());
	// In the Foundry the boss occupies the top centre and the circular map shows the arena.
	const bool bArenaMap = bInFoundry && PrimaryBull != nullptr;
	const bool bShowRibbon = Prefs.bCompass && !bSocialOpen && !bArenaMap;
	const bool bShowMinimap = Prefs.bCompass && !bSocialOpen && bArenaMap;
	const float BearingY = bCursor ? 82.f * S : PadY;
	const float MinimapTopY = bHasPendingInvite ? (PadY + 96.f * BaseS) : PadY;

	const FStringView InteractKeyView = State.Keys.Get(ECalBind::Interact);
	const FStringView CharKeyView = State.Keys.Get(ECalBind::Character);

	FTriBatch Batch(0);
	Batch.SwapWith(State.ReusableTris);
	const FTextDrawer Text(Canvas);

	// 1. World-space co-op teammate nameplates (toggled by Prefs.bNameplates & [H] ACalyxController::bShowNames)
	DrawTeammateMarkers(Batch, Text, this, World, PC, Me, State, LiveChars, CamLoc, CamFwd, W, H, S, Dt, bShowNames);

	// Jobs to take or hand in, over the people and boards that give them
	if (bProfileMode && !bInFoundry)
	{
		DrawJobMarkers(Batch, Text, this, *Me, JobLead, CamLoc, CamFwd, PlayerLoc, W, H, S, Now);
	}

	// 2. Redrock Foundry world-space cues (Bull weakpoints/hit pops, Gold Stack Ring, Downed Allies) OR Reach trail waypoint
	if (bInFoundry)
	{
		if (PrimaryBull)
		{
			if (FBullTrack* BullTrack = State.Bulls.Find(TWeakObjectPtr<const ABellowBull>(PrimaryBull)))
			{
				DrawFoundryBullWorldOverlay(Batch, Text, this, World, PC, Me, PrimaryBull, *BullTrack,
					CamLoc, CamFwd, PlayerLoc, W, H, S, Now,
					ReticleBull == PrimaryBull, ReticleBull == PrimaryBull ? ReticleBullPart : INDEX_NONE, bCombatAiming,
					bBullSalvageWaiting && !bCanSalvageBull && !bProfileMode);
			}
			if (bProfileMode && !bPlayerDead && HuntComp && HuntComp->HasUnclaimedSalvage(PrimaryBull))
			{
				DrawProfileWreckSalvageBeam(Batch, Text, this, World, PC, Me, PrimaryBull,
					PrimaryBull->GetActorLocation(), WreckDropRarity(PrimaryBull),
					CamLoc, CamFwd, PlayerLoc, W, H, S, Now, bCanSalvageBull, 4600.f, InteractKeyView);
			}
			if (PrimaryBull->ActiveTelegraph() == EBellowBullTelegraph::GoldRing)
			{
				DrawFoundryGoldRingIndicator(Batch, Text, this, PrimaryBull, CamLoc, CamFwd, PlayerLoc,
					W, H, PadX, PadY, S, Now, GoldRingSoakers, bMeInGoldRing);
			}
		}
		DrawFoundryDownedAllies(Batch, Text, this, World, Me, RevivePromptTarget,
			CamLoc, CamFwd, PlayerLoc, W, H, PadX, PadY, S, Now);
		DrawSupportBeaconWorldTags(Batch, Text, this, Me, LiveChars, CamLoc, CamFwd, W, H, S);
	}
	else if (bJobTracked)
	{
		if (!bPlayerDead && JobLead.bHasPlace && !JobMarkerShows(*Me, JobLead, this, CamLoc, CamFwd, W, H, S))
		{
			FCalyxTrailView JobView;
			JobView.Goal = JobLead.Place;
			DrawTrailWaypoint(Batch, Text, this, JobView, CamLoc, CamFwd, PlayerLoc, W, H, PadX, PadY, S, Now, true, bShowRibbon);
		}
	}
	else if (bHasTrail && !bPlayerDead)
	{
		DrawTrailWaypoint(Batch, Text, this, TrailView, CamLoc, CamFwd, PlayerLoc, W, H, PadX, PadY, S, Now, bProfileMode, bShowRibbon);
	}

	// 3. Prioritized enemy plates & weakpoints (Scrap-Hound + Fanear/Sower Reach Machines + Training Automaton, LOS-occluded)
	for (const AScrapHound* Hound : Hounds)
	{
		if (FHoundTrack* Track = State.Hounds.Find(TWeakObjectPtr<const AScrapHound>(Hound)))
		{
			const bool bIsFocused = (PrimaryFocusActor == Hound);
			const bool bOtherFocused = (PrimaryFocusActor != nullptr && PrimaryFocusActor != Hound);
			DrawScrapHoundOverlay(Batch, Text, this, World, PC, Me, Hound, *Track,
				CamLoc, CamFwd, PlayerLoc, W, H, S, Now,
				bIsFocused, (ReticleHound == Hound) && bReticleOnWeak, bHasMantle, bOtherFocused, bProfileMode, InteractKeyView);
		}
		if (bProfileMode && !bPlayerDead && HuntComp && HuntComp->HasUnclaimedSalvage(Hound))
		{
			const bool bInHoundClaim = HuntComp && HuntComp->CanSalvage(Hound);
			DrawProfileWreckSalvageBeam(Batch, Text, this, World, PC, Me, Hound,
				Hound->GetActorLocation(), WreckDropRarity(Hound),
				CamLoc, CamFwd, PlayerLoc, W, H, S, Now, bInHoundClaim, 3600.f, InteractKeyView);
		}
	}

	if (Machines.Num() > 0)
	{
		// Sort valley machines so focused, telegraphing, engaged, and nearest targets claim screen space first
		Machines.Sort([&](const AReachMachine& A, const AReachMachine& B)
		{
			auto PriorityOf = [&](const AReachMachine& M) -> float
			{
				const float Dist = static_cast<float>(FVector::Dist(PlayerLoc, M.TargetCenter()));
				float Prio = Dist;
				if (&M == ReticleMachine) Prio -= 5000.f;
				if (&M == PrimaryFocusActor) Prio -= 3000.f;
				if (!M.IsDead() && (M.IsWindingUp() || M.IsAttacking() || M.IsFuelFuseLit())) Prio -= 2200.f;
				if (!M.IsDead() && M.IsEngaged()) Prio -= 1200.f;
				if (M.IsDead()) Prio += 1500.f;
				return Prio;
			};
			return PriorityOf(A) < PriorityOf(B);
		});

		TArray<FHudScreenRect, TInlineAllocator<16>> PlacedMachinePlates;
		const int32 MaxDrawnMachines = FMath::Min(Machines.Num(), 6);
		for (int32 MIdx = 0; MIdx < MaxDrawnMachines; ++MIdx)
		{
			const AReachMachine* Machine = Machines[MIdx];
			if (FMachineTrack* Track = State.Machines.Find(TWeakObjectPtr<const AReachMachine>(Machine)))
			{
				const bool bIsFocused = (PrimaryFocusActor == Machine);
				const bool bOtherFocused = (PrimaryFocusActor != nullptr && PrimaryFocusActor != Machine);
				const bool bUnder = (ReticleMachine == Machine);
				DrawReachMachineOverlay(Batch, Text, this, World, PC, Me, Machine, *Track,
					CamLoc, CamFwd, PlayerLoc, W, H, S, Now,
					bIsFocused, bUnder, bUnder ? ReticleMachinePart : INDEX_NONE, bOtherFocused,
					PlacedMachinePlates);
			}
		}

		// Personal subtle rarity beams over eligible dead Reach Machine wrecks (strictly LOS-occluded)
		if (bProfileMode && !bPlayerDead)
		{
			for (const AReachMachine* Machine : Machines)
			{
				if (HuntComp && HuntComp->HasUnclaimedSalvage(Machine))
				{
					const bool bInMachClaim = HuntComp && HuntComp->CanSalvage(Machine);
					DrawProfileWreckSalvageBeam(Batch, Text, this, World, PC, Me, Machine,
						Machine->GetActorLocation(), WreckDropRarity(Machine),
						CamLoc, CamFwd, PlayerLoc, W, H, S, Now, bInMachClaim, 3600.f, InteractKeyView);
				}
			}
		}
	}

	for (const ACalyxTrainingDummy* Dummy : Dummies)
	{
		if (FDummyTrack* Track = State.Dummies.Find(TWeakObjectPtr<const ACalyxTrainingDummy>(Dummy)))
		{
			const bool bIsFocused = (PrimaryFocusActor == Dummy);
			const bool bOtherFocused = (PrimaryFocusActor != nullptr && PrimaryFocusActor != Dummy);
			const bool bUnder = (ReticleDummy == Dummy);
			DrawTrainingAutomatonOverlay(Batch, Text, this, World, PC, Me, Dummy, *Track,
				CamLoc, CamFwd, PlayerLoc, W, H, S, Now,
				bIsFocused, bUnder, bUnder && bReticleOnWeak, bOtherFocused);
		}
	}

	if (Posts.Num() > 0)
	{
		for (const ACalyxPost* Post : Posts)
		{
			if (FPostTrack* PT = State.Posts.Find(TWeakObjectPtr<const ACalyxPost>(Post)))
			{
				DrawPracticePostFallback(Batch, Text, this, Post, *PT,
					CamLoc, CamFwd, PlayerLoc, W, H, S, Now, HitActor == Post, Prefs.bNumbers);
			}
		}
	}

	// 3b. Exact owner local damage numbers (gated by Prefs.bNumbers inside DrawDamagePopups)
	DrawDamagePopups(Batch, Text, this, CamLoc, CamFwd, W, H, S, Now, State.LocalPops);

	// 4. Centered precision reticle + directional battle safety arcs + reticle weak-part scan readout
	if (!bPlayerDead)
	{
		DrawBattleSafetyArcs(Batch, HuntComp, CamFwd, PlayerLoc, CenterX, CenterY, S, Now,
			bHasOffscreenWindup, OffscreenThreatLoc, BestOffscreenWindup, bOffscreenWindupGold);
	}
	bool bReticleOnAlly = false;
	if (ActiveWeapon == ECalyxWeapon::Mender && !bReticleOnEnemy)
	{
		if (const ACalyxCharacter* HitChar = Cast<ACalyxCharacter>(HitActor); HitChar && HitChar != Me)
		{
			const ACalyxPlayerState* OtherPS = HitChar->GetPlayerState<ACalyxPlayerState>();
			const UHuntPlayerComponent* OtherHunt = HitChar->Hunt.Get();
			const bool bStandingOrDowned = !OtherHunt || !OtherHunt->IsDefeated() || OtherHunt->IsDowned();
			const bool bPresent = !OtherPS || (!OtherPS->IsAway() && !OtherPS->IsInactive());
			const bool bClientAlly = (SelfPS && SelfPS->IsInInvitedParty())
				? (OtherPS && SelfPS->IsInSameParty(OtherPS))
				: (!OtherPS || !OtherPS->IsInInvitedParty());
			bReticleOnAlly = bStandingOrDowned && bPresent && bClientAlly;
		}
	}
	const bool bReticleTargetMarked =
		(ReticleBull && !ReticleBull->IsDead() && ReticleBull->MarkedFor(Me))
		|| (ReticleMachine && !ReticleMachine->IsDead() && ReticleMachine->MarkedFor(Me))
		|| (ReticleHound && !ReticleHound->IsDead() && ReticleHound->MarkedFor(Me));
	DrawReticle(Batch, Me, Combat, State, CenterX, CenterY, S, Now, bReticleOnEnemy, bReticleOnWeak, bPlayerDead,
		Support, bReticleOnAlly, bReticleTargetMarked);
	if (!bPlayerDead && ReticleBull && !ReticleBull->IsDead())
	{
		DrawBullReticlePartScan(Batch, Text, ReticleBull, ReticleBullPart, CenterX, CenterY, W, H, S, bCombatAiming);
	}
	else if (!bPlayerDead && ReticleMachine && !ReticleMachine->IsDead())
	{
		DrawReticlePartScan(Batch, Text, ReticleMachine, ReticleMachinePart, CenterX, CenterY, W, H, S, Now, bCombatAiming);
	}
	Batch.Flush(Canvas);

	// 5. Lower-third rescue progress OR strictly prioritized contextual Interact / Character prompts
	if (!bSocialOpen && State.HelpOverlayAlpha < 0.35f)
	{
		const float PromptBaseY = H * 0.76f;
		if (bPlayerDowned || bPlayerRescuing)
		{
			DrawLocalRescuePanel(Batch, Text, HuntComp, CenterX, PromptBaseY, W, S, Now);
		}
		else if (!bPlayerDead)
		{
			// Strict single-Interact priority: Revive downed ally -> Return to Reach -> Enter Foundry -> Salvage/Mantle
			bool bDrewTallFPrompt = false;
			bool bHasAnyFPrompt = false;

			if (RevivePromptTarget)
			{
				bHasAnyFPrompt = true;
				bDrewTallFPrompt = true;
				const UHuntPlayerComponent* TargetHunt = RevivePromptTarget->Hunt.Get();
				const UCalyxSupportComponent* TargetSup = RevivePromptTarget->Support.Get();
				const float TargetDownLeft = TargetHunt ? TargetHunt->DownSecondsLeft() : 0.f;
				const float TargetBeaconRem = TargetSup ? TargetSup->BeaconRemaining() : 0.f;
				const float ChanSec = TargetSup
					? TargetSup->RescueDuration(CalyxRescue::ReviveChannelDurationSec)
					: CalyxRescue::ReviveChannelDurationSec;
				const FString TargetName = TeammateDisplayName(RevivePromptTarget);
				const FString ActionText = FString::Printf(TEXT("Revive %s"), TargetName.IsEmpty() ? TEXT("ally") : *TargetName);
				const FString SubText = (TargetBeaconRem > 0.05f)
					? FString::Printf(TEXT("Beacon %.1fs \u00B7 %.0fs left \u00B7 %.1fs channel"), TargetBeaconRem, FMath::CeilToFloat(TargetDownLeft), ChanSec)
					: FString::Printf(TEXT("Downed \u00B7 %.0fs left \u00B7 %.0fs channel"), FMath::CeilToFloat(TargetDownLeft), ChanSec);
				const FLinearColor RevAccent = (TargetBeaconRem > 0.05f)
					? Colors().TealBright
					: ((TargetDownLeft <= 6.f) ? Colors().EmberBright : Colors().TealBright);
				DrawFoundryContextPrompt(Batch, Text, InteractKeyView, ActionText, SubText,
					CenterX, PromptBaseY, S, Now, RevAccent, false, true);
			}
			else if (bCanLeaveFoundry)
			{
				bHasAnyFPrompt = true;
				bDrewTallFPrompt = true;
				DrawFoundryContextPrompt(Batch, Text, InteractKeyView, TEXT("Return to Emerald Reach"),
					TEXT("Redrock Foundry arrival alcove"), CenterX, PromptBaseY, S, Now, Colors().AmberBright, true, false);
			}
			else if (bCanEnterFoundry)
			{
				bHasAnyFPrompt = true;
				bDrewTallFPrompt = true;
				DrawFoundryContextPrompt(Batch, Text, InteractKeyView, TEXT("Enter Redrock Foundry"),
					TEXT("Alpha Bellow-Bull \u00B7 1\u201320 players"), CenterX, PromptBaseY, S, Now, Colors().AmberBright, true, false);
			}
			else if (bInFoundry)
			{
				if (bCanSalvageBull && PrimaryBull)
				{
					bHasAnyFPrompt = true;
					DrawInteractPrompt(Batch, Text, InteractKeyView,
						FString::Printf(TEXT("Salvage %s"), PrimaryBull->DisplayName()),
						CenterX, PromptBaseY, S, Now, Colors().AmberBright);
				}
			}
			else
			{
				// Never duplicate Interact: pick the nearer target when both a hound mantle and a machine salvage are in range
				const bool bShowMachineSalvage = (SalvagePromptMachine != nullptr)
					&& (!bNearClaimableHound || BestSalvageDistSq <= ClosestClaimableHoundDistSq);
				const bool bShowHoundClaim = bNearClaimableHound && !bShowMachineSalvage;

				if (bShowMachineSalvage || bShowHoundClaim)
				{
					bHasAnyFPrompt = true;
					const FString FPromptLabel = bShowMachineSalvage
						? FString::Printf(TEXT("Salvage %s"), SalvagePromptMachine->DisplayName())
						: (bProfileMode ? FString(TEXT("Salvage Scrap-Hound")) : FString(TEXT("Claim Scrap-Hound mantle")));
					DrawInteractPrompt(Batch, Text, InteractKeyView, FPromptLabel, CenterX, PromptBaseY, S, Now, Colors().AmberBright);
				}
			}

			if (!bHasAnyFPrompt && bProfileMode)
			{
				bDrewTallFPrompt = bHasAnyFPrompt = DrawJobPrompt(Batch, Text, *Me, InteractKeyView, CenterX, PromptBaseY, S, Now)
					|| DrawGatherPrompt(Batch, Text, *Me, InteractKeyView, CenterX, PromptBaseY, S, Now);
			}
			float NextPromptY = bHasAnyFPrompt ? (PromptBaseY - (bDrewTallFPrompt ? 44.f : 38.f) * S) : PromptBaseY;

			if (!bInFoundry && bInLoomRange)
			{
				DrawInteractPrompt(Batch, Text, CharKeyView,
					bProfileMode ? TEXT("Style appearance") : TEXT("Fit woven gear"),
					CenterX, NextPromptY, S, Now, Colors().AmberBright);
				NextPromptY -= 37.f * S;
			}
			if (bProfileMode && !bInFoundry && Profile->AtForge())
			{
				DrawWorkshopHint(Batch, Text, State.Keys.Get(ECalBind::Workshop), ProfileState.RecipesReady, CenterX, NextPromptY, S, Now);
			}
		}
	}

	// 6. Outer peripheral desktop instruments (stay visible even while social panel is passive)
	if (bInFoundry && PrimaryBull)
	{
		if (const FBullTrack* BullTrack = State.Bulls.Find(TWeakObjectPtr<const ABellowBull>(PrimaryBull)))
		{
			const float BossTopY = bCursor ? (82.f * S) : PadY;
			const bool bBullSalvageFPromptActive = bCanSalvageBull && !bPlayerDead && !bPlayerRescuing && !RevivePromptTarget && !bCanLeaveFoundry;
			DrawDesktopFoundryBossBar(Batch, Text, PrimaryBull, *BullTrack, State.Keys, W, BossTopY, S, Now,
				GoldRingSoakers, bMeInGoldRing, CamFwd, bBullSalvageWaiting, bBullSalvageFPromptActive, Me);
		}
	}

	const float JobTopY = PadY + (bProfileMode ? (ProfileVitalsHeight + 6.f) * S : 0.f);
	float TopLeftNextY = JobTopY;
	if (bJobTracked)
	{
		TopLeftNextY = DrawJobTracker(Batch, Text, this, *Me, State, JobLead, CamLoc, CamFwd, PlayerLoc, PadX, JobTopY, W, H, S, Now, bInFoundry) + 8.f * S;
	}
	if (!bInFoundry)
	{
		const float TrailBottomY = bJobTracked ? TopLeftNextY - 8.f * S : DrawExplorationHeader(Batch, Text, this, State,
			CamLoc, CamFwd, PlayerLoc, PadX, JobTopY, W, H, S, Now,
			bHasTrail, TrailView, bNearLoom, bInLoomRange, LoomTargetWorld, Posts.Num() > 0, bProfileMode);
		TopLeftNextY = TrailBottomY + 8.f * S;

		if (HuntPromptStage >= 0)
		{
			DrawSeparateHuntPrompt(Batch, Text, State, PadX, TopLeftNextY, W, S, Now,
				HuntPromptStage, bCloseDangerWindup, bProfileMode);
			TopLeftNextY += 52.f * S;
		}
	}

	// Upgraded Party Health Frames (zero overlap across 960x540..1440p, clear health vs downed state)
	DrawDesktopPartyFrames(Batch, Text, World, Me, LiveChars,
		PadX, TopLeftNextY, W, H, BaseS, S, Now, bInFoundry, bInFoundry && PrimaryBull != nullptr, bSocialOpen, PlayerMaxHp);

	// Both navigation views read the same objective, team and world positions.
	float MinimapBottomY = bHasPendingInvite ? (PadY + 96.f * BaseS) : PadY;
	if (bShowRibbon || bShowMinimap)
	{
		FMinimapContext MapCtx;
		MapCtx.PlayerLoc = PlayerLoc;
		MapCtx.PlayerFwd = Me->GetActorForwardVector();
		MapCtx.CamFwd = CamFwd;
		MapCtx.bInFoundry = bInFoundry;
		MapCtx.bHasTrail = bHasTrail;
		MapCtx.TrailAwakened = TrailView.Awakened;
		MapCtx.ArenaCenter = PrimaryBull ? PrimaryBull->ArenaCenterLocation() : BellowBullRules::DefaultArenaCenter();
		MapCtx.CampLoc = (SunreachForgePosition() + SunreachStashPosition()) * 0.5f;
		MapCtx.RelayLoc = bInFoundry ? CalyxPassage::FoundryReturnAnchor() : CalyxPassage::ReachOutboundMarkerLocation();

		if (bInFoundry)
		{
			if (PrimaryBull)
			{
				if (PrimaryBull->ActiveTelegraph() == EBellowBullTelegraph::GoldRing)
				{
					MapCtx.bHasObjective = true;
					MapCtx.bObjectiveGoldRing = true;
					MapCtx.ObjectiveLoc = PrimaryBull->CastOrigin();
				}
				else if (!PrimaryBull->IsDead())
				{
					MapCtx.bHasObjective = true;
					MapCtx.bObjectiveBoss = true;
					MapCtx.ObjectiveLoc = PrimaryBull->GetActorLocation();
				}
				else if (bBullSalvageWaiting)
				{
					MapCtx.bHasObjective = true;
					MapCtx.bObjectiveSalvage = true;
					MapCtx.ObjectiveLoc = PrimaryBull->GetActorLocation();
				}
			}
		}
		else
		{
			if (bJobTracked && JobLead.bHasPlace)
			{
				MapCtx.bHasObjective = true;
				MapCtx.ObjectiveLoc = JobLead.Place;
				if (JobLead.Shelf == ECalJobShelf::Active)
					for (int32 I = 0; I < JobLead.Job->Goals.Num(); ++I)
					{
						const FCalJobGoal& Goal = JobLead.Job->Goals[I];
						if (I != JobLead.Goal && (Goal.Hint == ECalJobSite::LostCart || Goal.Hint == ECalJobSite::WestDepot)
							&& CalyxJobUI::Count(Profile->Progress().Journal, *JobLead.Job, I) < Goal.Need)
							MapCtx.OtherGoals.Add(CalyxJobUI::Above(Goal.Hint, World));
					}
			}
			else if (!bJobTracked && bHasTrail && TrailView.Awakened < 3)
			{
				MapCtx.bHasObjective = true;
				MapCtx.ObjectiveLoc = TrailView.Goal;
			}
			else if (SalvagePromptMachine != nullptr)
			{
				MapCtx.bHasObjective = true;
				MapCtx.bObjectiveSalvage = true;
				MapCtx.ObjectiveLoc = SalvagePromptMachine->GetActorLocation();
			}
			else if ((bDeadHoundPersonalSalvage || bNearClaimableHound) && !ClosestClaimableHoundLoc.IsNearlyZero())
			{
				MapCtx.bHasObjective = true;
				MapCtx.bObjectiveSalvage = true;
				MapCtx.ObjectiveLoc = ClosestClaimableHoundLoc;
			}
			else if (PrimaryFocusActor != nullptr && (bNearOrEngagedHound || bNearOrEngagedMachine))
			{
				MapCtx.bHasObjective = true;
				MapCtx.bObjectiveBoss = true;
				MapCtx.ObjectiveLoc = PrimaryFocusActor->GetActorLocation();
			}
			else if (bHasTrail && TrailView.Awakened >= 3)
			{
				MapCtx.bHasObjective = true;
				MapCtx.ObjectiveLoc = LoomTargetWorld;
			}
		}

		if (bShowRibbon)
		{
			DrawBearingRibbon(Batch, Text, Me, LiveChars, MapCtx, W, BearingY, S, Now,
				bHasOffscreenWindup ? &OffscreenThreatLoc : nullptr, bOffscreenWindupGold);
		}
		else
		{
			FHudScreenRect UnusedExcl;
			MinimapBottomY = DrawCircularMinimap(Batch, Text, World, Me, LiveChars, MapCtx,
				W - PadX, MinimapTopY, S, Now, UnusedExcl);
		}
	}

	float CombatDockTopY = BottomBaselineY - 56.f * S;
	if (bProfileMode)
	{
		DrawProfilePlayerVitals(Batch, Text, State, ProfileState, Profile, Combat, ProfileStats,
			PadX, PadY, S, Now,
			PlayerHp, PlayerMaxHp, bDodging, bInvulnerable,
			Stamina01, bExhausted, State.StaminaAlpha, bGuarding, ShieldLeft, bInDome,
			bPlayerDowned, bPlayerBeingRevived, bPlayerRescuing, PlayerRescueTimeLeft, Support);

		CombatDockTopY = DrawProfileCombatDock(Batch, Text, Me, Combat, Profile, ProfileState, State.Keys,
			PlayerHp, PlayerMaxHp, W - PadX, BottomBaselineY, S, Now, State.CombatDockAlpha, Support);
	}
	else
	{
		DrawPlayerVitals(Batch, Text, State, PadX, BottomBaselineY, S, Now,
			PlayerHp, bHasMantle && !bInFoundry, bEquipped, bDodging, bInvulnerable,
			Stamina01, bExhausted, State.StaminaAlpha, bGuarding, ShieldLeft, bInDome,
			bPlayerDowned, bPlayerBeingRevived, bPlayerRescuing, PlayerRescueTimeLeft, Support);

		CombatDockTopY = DrawCombatDock(Batch, Text, Me, Combat, State.Keys, W - PadX, BottomBaselineY, S, Now, State.CombatDockAlpha, Support);
	}

	// Optional Recent Combat Log (toggled by Prefs.bLog; stacks cleanly between Combat Dock and Minimap)
	float RightNoticesBottomY = CombatDockTopY;
	if (Prefs.bLog && !bSocialOpen && State.HelpOverlayAlpha < 0.35f)
	{
		RightNoticesBottomY = DrawRecentCombatLog(Batch, Text, State,
			W - PadX, CombatDockTopY - 8.f * S, MinimapBottomY + 10.f * S, W, S, Now);
	}

	// 7. Restrained bottom help, progression/salvage feedback & hold F1 full reference (hidden while social panel is open)
	if (!bSocialOpen)
	{
		const bool bNamesWhisperVisible = (Now - State.NamesToggleTime) >= 0.f && (Now - State.NamesToggleTime) <= 1.75f;
		if (bProfileMode)
		{
			DrawProfileBottomControlsHint(Batch, Text, State.Keys, W, BottomBaselineY, S, State.FooterAlpha, InitialHelpAlpha, State.HelpOverlayAlpha > 0.35f, &ProfileState);
			DrawProfileFullControlsOverlay(Batch, Text, Me, Combat, Profile, ProfileStats, State.Keys, W, H, PadX, PadY, BottomBaselineY, S, State.HelpOverlayAlpha, bShowNames);
			DrawNamesToggleWhisper(Batch, Text, W, BottomBaselineY, S, Now, State.NamesToggleTime, bShowNames);
			if (State.HelpOverlayAlpha < 0.35f)
			{
				const float FeedbackBottom = BottomBaselineY - (bNamesWhisperVisible ? 30.f * S : 0.f);
				const float FeedbackH = DrawProfileFeedbackWhisper(Batch, Text, ProfileState, W, FeedbackBottom, S, Now);
				DrawProfileRewardToast(Batch, Text, ProfileState, W, FeedbackBottom - FeedbackH, S, Now);
				DrawProfileGearNotices(Batch, Text, ProfileState, State.Keys, W - PadX, RightNoticesBottomY, S, Now, MinimapBottomY + 10.f * S);
				DrawProfileLevelUpBanner(Batch, Text, ProfileState, W, bShowRibbon ? BearingY + 40.f * S : PadY, S, Now, bArenaMap);
			}
		}
		else
		{
			DrawBottomControlsHint(Batch, Text, State.Keys, W, BottomBaselineY, S, State.FooterAlpha, InitialHelpAlpha, State.HelpOverlayAlpha > 0.35f);
			DrawFullControlsOverlay(Batch, Text, Me, Combat, State.Keys, W, H, PadX, PadY, BottomBaselineY, S, State.HelpOverlayAlpha, bShowNames);
			DrawNamesToggleWhisper(Batch, Text, W, BottomBaselineY, S, Now, State.NamesToggleTime, bShowNames);
			if (State.HelpOverlayAlpha < 0.35f)
			{
				DrawSalvageGainToast(Batch, Text, HuntComp, W, BottomBaselineY, S, Now, bNamesWhisperVisible);
			}
		}
	}

	Batch.Flush(Canvas);
	Batch.SwapWith(State.ReusableTris);
}
