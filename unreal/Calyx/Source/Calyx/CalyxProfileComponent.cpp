#include "CalyxProfileComponent.h"

#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxCommission.h"
#include "CalyxCraft.h"
#include "CalyxJobs.h"
#include "CalyxJobWorld.h"
#include "CalyxSupportComponent.h"
#include "CalyxTown.h"
#include "CalyxPassage.h"
#include "CalyxProfileStore.h"
#include "CalyxRescue.h"
#include "CalyxSocial.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "LodgeBoard.h"
#include "ReachMachine.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "SeekerAppearanceComponent.h"
#include "SignalPost.h"
#include "SunreachCamp.h"
#include "SunreachGather.h"
#include "WeaverWorkshop.h"

#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "CoreGlobals.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
constexpr int32 MinProfileSlot = 1;
constexpr int32 MaxProfileSlot = 20;
constexpr float CheckpointIntervalSec = 30.0f;
constexpr double CampRangeCm = 500.0;
constexpr float CombatQuietWindowSec = 3.0f;
constexpr float SafeHostileBufferCm = 1400.0f;
constexpr float SafeHoundPatrolBufferCm = 550.0f;
constexpr int32 MaxTestIdLength = 48;
constexpr int32 MaxAwardKeyLength = 160;
constexpr int32 MaxAwardKindLength = 64;
constexpr int32 MaxPendingCloseAttempts = 5;
constexpr float InitialCloseRetryDelaySec = 0.25f;
constexpr float MaxCloseRetryDelaySec = 4.0f;
constexpr double ExhaustedRetryCooldownSec = 2.0;
const FVector FallbackReachSpawn(-950.0, 0.0, 95.0);

// Obstacle-avoiding offsets around the first-view trailhead spawn.
const FVector2D TrailheadRestoreOffsets[] = {
	FVector2D(0.0, 0.0),
	FVector2D(-120.0, 0.0),
	FVector2D(-120.0, -160.0),
	FVector2D(-120.0, 160.0),
	FVector2D(-240.0, 0.0),
	FVector2D(-240.0, -220.0),
	FVector2D(-240.0, 220.0),
	FVector2D(0.0, -220.0),
	FVector2D(0.0, 220.0),
};

// Obstacle-avoiding offsets relative to WeaverLoomPosition() covering the open terrace,
// stair head, sheltered meadow outside the workshop stairs, and open east approach.
const FVector2D CampRestoreOffsets[] = {
	FVector2D(0.0, 0.0),        // Loom standing spot
	FVector2D(70.0, 105.0),     // Open center of workshop terrace
	FVector2D(0.0, 185.0),      // Terrace front deck near stair top
	FVector2D(100.0, 185.0),    // Terrace front-right near stair top
	FVector2D(-60.0, 110.0),    // Terrace west clear patch
	FVector2D(90.0, 655.0),     // Open meadow at foot of workshop stairs
	FVector2D(-40.0, 705.0),    // Camp meadow west of stair foot
	FVector2D(220.0, 705.0),    // Camp meadow east of stair foot
	FVector2D(90.0, 855.0),     // Camp approach clearing
	FVector2D(-180.0, 855.0),   // Camp approach west meadow
	FVector2D(340.0, 520.0),    // Open meadow east of workshop terrace
	FVector2D(480.0, 200.0),    // Sheltered meadow east of terrace
};

constexpr int32 MaxWaitingCredit = 256;
constexpr double RegrowthSec = 90.0;
constexpr double RegrowthLatencySec = 0.5; // a client clock may run slightly ahead
constexpr double RepeatPressSec = 1.5;
constexpr double MaxArrivalStepCm = 60.0; // never on top of a roof or a boulder

// The near bank of the ford, all in sight of the tuning station. Nobody lands on the crossing. From signal.md.
const FVector2D RelayArrivals[] = {
	{ 2610, 373 }, { 2611, 257 }, { 2610, 489 }, { 2610, 605 }, { 2510, 315 },
	{ 2510, 431 }, { 2510, 547 }, { 2610, 721 }, { 2410, 373 }, { 2510, 663 },
	{ 2410, 489 }, { 2410, 605 }, { 2610, 837 }, { 2510, 779 }, { 2309, 431 },
	{ 2409, 721 }, { 2309, 547 }, { 2309, 663 }, { 2610, 953 }, { 2510, 895 },
};

const TCHAR* JobAction(ECalJobVerb Verb)
{
	switch (Verb)
	{
	case ECalJobVerb::Accept:  return TEXT("job_accept");
	case ECalJobVerb::TurnIn:  return TEXT("job_turnin");
	case ECalJobVerb::Pin:     return TEXT("job_pin");
	case ECalJobVerb::Unpin:   return TEXT("job_unpin");
	case ECalJobVerb::Abandon: return TEXT("job_abandon");
	case ECalJobVerb::Use:     return TEXT("job_use");
	default:                   return nullptr;
	}
}

void AddSkillNews(FString& Text, const TCHAR* Skill, int32 Before, int32 After)
{
	if (After <= Before)
	{
		return;
	}
	Text += FString::Printf(TEXT(", +%d %s XP"), After - Before, Skill);
	const int32 Level = CalyxGear::SkillLevel(After);
	if (Level > CalyxGear::SkillLevel(Before))
	{
		Text += FString::Printf(TEXT(" (now level %d)"), Level);
	}
}

// Salvage kinds and job targets share their names, apart from the Bull.
FName CollectTarget(const FString& Kind)
{
	return Kind == TEXT("bellow_bull") ? FName(TEXT("bull")) : FName(*Kind);
}

bool IsAsciiAlphaNum(TCHAR Ch)
{
	return (Ch >= TEXT('a') && Ch <= TEXT('z'))
		|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
		|| (Ch >= TEXT('0') && Ch <= TEXT('9'));
}

bool IsValidTestIdentifier(const FString& Id)
{
	if (Id.IsEmpty() || Id.Len() > MaxTestIdLength)
	{
		return false;
	}
	if (!IsAsciiAlphaNum(Id[0]))
	{
		return false;
	}
	for (const TCHAR Ch : Id)
	{
		if (!IsAsciiAlphaNum(Ch) && Ch != TEXT('_') && Ch != TEXT('-'))
		{
			return false;
		}
	}
	return true;
}

bool HasCommandLineTokenPrefix(const TCHAR* CmdLine, const TCHAR* TokenPrefix)
{
	if (!CmdLine || !TokenPrefix)
	{
		return false;
	}
	const int32 PrefixLen = FCString::Strlen(TokenPrefix);
	const TCHAR* Cursor = CmdLine;
	while ((Cursor = FCString::Stristr(Cursor, TokenPrefix)) != nullptr)
	{
		const bool bAtTokenStart = (Cursor == CmdLine) || FChar::IsWhitespace(Cursor[-1]);
		if (bAtTokenStart)
		{
			const TCHAR Next = Cursor[PrefixLen];
			if (Next == TEXT('\0') || Next == TEXT('=') || FChar::IsWhitespace(Next))
			{
				return true;
			}
		}
		Cursor += PrefixLen;
	}
	return false;
}

bool IsLoopbackRemoteAddress(const FString& RawAddress)
{
	const FString Addr = RawAddress.TrimStartAndEnd();
	if (Addr.IsEmpty())
	{
		// In-process / mock connections without an IP socket return empty here.
		return true;
	}
	return Addr.Equals(TEXT("127.0.0.1"), ESearchCase::IgnoreCase)
		|| Addr.Equals(TEXT("::1"), ESearchCase::IgnoreCase)
		|| Addr.Equals(TEXT("[::1]"), ESearchCase::IgnoreCase)
		|| Addr.Equals(TEXT("localhost"), ESearchCase::IgnoreCase);
}

bool IsValidStableToken(const FString& Value, int32 MaxLen)
{
	if (Value.IsEmpty() || Value.Len() > MaxLen)
	{
		return false;
	}
	for (const TCHAR Ch : Value)
	{
		if (Ch < 0x21 || Ch > 0x7E)
		{
			return false;
		}
	}
	return true;
}

void GetCharacterCapsuleDimensions(const ACalyxCharacter* Char, float& OutRadius, float& OutHalfHeight)
{
	OutRadius = CalyxRescue::DefaultCapsuleRadiusCm;
	OutHalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	if (Char)
	{
		if (const UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
		{
			OutRadius = FMath::Max(10.0f, Capsule->GetScaledCapsuleRadius());
			OutHalfHeight = FMath::Max(20.0f, Capsule->GetScaledCapsuleHalfHeight());
		}
	}
}

bool IsSessionAlreadyClosedError(const FString& Error)
{
	return Error.Contains(TEXT("Session is not active"), ESearchCase::IgnoreCase)
		|| Error.Contains(TEXT("session expired"), ESearchCase::IgnoreCase)
		|| Error.Contains(TEXT("session revoked"), ESearchCase::IgnoreCase)
		|| Error.Contains(TEXT("no active session"), ESearchCase::IgnoreCase);
}

bool IsMissingCharacterError(const FString& Error)
{
	return Error.Contains(TEXT("Character does not exist"), ESearchCase::IgnoreCase);
}

bool IsNonRetryableCheckpointError(const FString& Error)
{
	return Error.Contains(TEXT("Invalid checkpoint"), ESearchCase::IgnoreCase);
}

float ComputeCloseRetryDelaySec(int32 FailedAttempts)
{
	const int32 Shift = FMath::Clamp(FailedAttempts - 1, 0, 4);
	return FMath::Min(MaxCloseRetryDelaySec, InitialCloseRetryDelaySec * static_cast<float>(1 << Shift));
}

bool IsSecondarySlotActive(ECalyxWeapon Held, const FCalProgress& InState)
{
	const ECalyxWeapon Primary = CalyxGear::WeaponAt(InState, false);
	const ECalyxWeapon Secondary = CalyxGear::WeaponAt(InState, true);
	return CalyxRoster::Valid(Held) && Held == Secondary && Primary != Secondary;
}

ECalyxWeapon ResolveActiveWeapon(ECalyxWeapon Held, const FCalProgress& InState)
{
	const ECalyxWeapon Primary = CalyxGear::WeaponAt(InState, false);
	const ECalyxWeapon Secondary = CalyxGear::WeaponAt(InState, true);
	if (CalyxRoster::Valid(Held) && (Held == Primary || Held == Secondary))
	{
		return Held;
	}
	return CalyxRoster::Valid(Primary) ? Primary : ECalyxWeapon::Spear;
}

#if WITH_EDITOR
bool IsIsolatedProfileTestMode()
{
	const TCHAR* CmdLine = FCommandLine::Get();
	if (!HasCommandLineTokenPrefix(CmdLine, TEXT("-CalyxProfileTest")))
	{
		return false;
	}
	FString TestId;
	if (!FParse::Value(CmdLine, TEXT("CalyxProfileTest="), TestId))
	{
		return false;
	}
	TestId.TrimStartAndEndInline();
	return IsValidTestIdentifier(TestId);
}
#endif
} // namespace

// ============================================================================
// FCalDetachedCloseQueue (subsystem-owned, pawn-independent close retry engine)
// ============================================================================

enum class ECalPendingCloseStage : uint8
{
	Checkpoint,
	Close,
	Exhausted,
};

struct FCalPendingSlotClose
{
	int32 Slot = 0;
	FGuid Session;
	uint64 Token = 0;
	bool bCheckpointPending = false;
	FCalCheckpoint Checkpoint;
	ECalPendingCloseStage Stage = ECalPendingCloseStage::Close;
	int32 Attempts = 0;
	bool bInFlight = false;
	double LastAttemptSec = 0.0;
};

struct FCalDetachedCloseHost
{
	TFunction<double()> NowSec;
	TFunction<bool(int32 Slot, const FGuid& Session, const FCalCheckpoint& Cp, FCalSaveDone Done)> SendCheckpoint;
	TFunction<bool(int32 Slot, const FGuid& Session, FCalSaveDone Done)> SendClose;
	TFunction<void(int32 Slot, uint64 Token, float DelaySec)> ScheduleRetry;
	TFunction<void(int32 Slot)> CancelRetry;
	TFunction<void(int32 Slot, const FString& Reason)> ReportExhaustion;
};

struct FCalDetachedCloseQueue : public TSharedFromThis<FCalDetachedCloseQueue>
{
	explicit FCalDetachedCloseQueue(FCalDetachedCloseHost InHost)
		: Host(MoveTemp(InHost))
	{
	}

	bool IsSlotPending(int32 InSlot) const
	{
		return Pending.Contains(InSlot);
	}

	int32 NumPending() const
	{
		return Pending.Num();
	}

	const FCalPendingSlotClose* FindPending(int32 InSlot) const
	{
		return Pending.Find(InSlot);
	}

	void Enqueue(int32 InSlot, const FGuid& InSession, bool bSaveCheckpoint, const FCalCheckpoint& InCheckpoint)
	{
		if (bShuttingDown || InSlot < MinProfileSlot || InSlot > MaxProfileSlot || !InSession.IsValid())
		{
			return;
		}
		if (Host.CancelRetry)
		{
			Host.CancelRetry(InSlot);
		}

		FCalPendingSlotClose Entry;
		Entry.Slot = InSlot;
		Entry.Session = InSession;
		Entry.Token = ++NextToken;
		Entry.bCheckpointPending = bSaveCheckpoint;
		Entry.Checkpoint = InCheckpoint;
		Entry.Stage = bSaveCheckpoint ? ECalPendingCloseStage::Checkpoint : ECalPendingCloseStage::Close;
		Entry.Attempts = 0;
		Entry.bInFlight = false;
		Entry.LastAttemptSec = 0.0;

		Pending.Add(InSlot, MoveTemp(Entry));
		Dispatch(InSlot);
	}

	void OnSlotProbed(int32 InSlot)
	{
		if (bShuttingDown)
		{
			return;
		}
		FCalPendingSlotClose* Entry = Pending.Find(InSlot);
		if (!Entry || Entry->Stage != ECalPendingCloseStage::Exhausted || Entry->bInFlight)
		{
			return;
		}
		const double Now = CurrentTimeSec();
		if (Now - Entry->LastAttemptSec < ExhaustedRetryCooldownSec)
		{
			return;
		}
		// Re-arm a fresh bounded retry batch without changing Checkpoint.Sequence (never overwrite newer saves).
		Entry->Stage = Entry->bCheckpointPending ? ECalPendingCloseStage::Checkpoint : ECalPendingCloseStage::Close;
		Entry->Attempts = 0;
		Dispatch(InSlot);
	}

	void OnRetryTimer(int32 InSlot, uint64 Token)
	{
		if (bShuttingDown)
		{
			return;
		}
		FCalPendingSlotClose* Entry = Pending.Find(InSlot);
		if (!Entry || Entry->Token != Token || Entry->bInFlight || Entry->Stage == ECalPendingCloseStage::Exhausted)
		{
			return;
		}
		Dispatch(InSlot);
	}

	void ShutdownAndDrain(
		const TFunctionRef<void(int32, const FGuid&, const FCalCheckpoint&)>& QueueFinalCheckpoint,
		const TFunctionRef<void(int32, const FGuid&)>& QueueFinalClose)
	{
		bShuttingDown = true;

		for (const TPair<int32, FCalPendingSlotClose>& Pair : Pending)
		{
			const int32 SlotNum = Pair.Key;
			const FCalPendingSlotClose& Entry = Pair.Value;
			if (Host.CancelRetry)
			{
				Host.CancelRetry(SlotNum);
			}
			if (!Entry.Session.IsValid())
			{
				continue;
			}
			if (!Entry.bInFlight && Entry.bCheckpointPending)
			{
				QueueFinalCheckpoint(Entry.Slot, Entry.Session, Entry.Checkpoint);
			}
			// Always ensure a Close is queued unless one is already in flight on the FIFO writer.
			if (!(Entry.bInFlight && Entry.Stage == ECalPendingCloseStage::Close))
			{
				QueueFinalClose(Entry.Slot, Entry.Session);
			}
		}

		Pending.Reset();
	}

private:
	double CurrentTimeSec() const
	{
		return Host.NowSec ? Host.NowSec() : FPlatformTime::Seconds();
	}

	void Dispatch(int32 InSlot)
	{
		if (bShuttingDown)
		{
			return;
		}
		FCalPendingSlotClose* Entry = Pending.Find(InSlot);
		if (!Entry || Entry->bInFlight || Entry->Stage == ECalPendingCloseStage::Exhausted)
		{
			return;
		}
		if (Host.CancelRetry)
		{
			Host.CancelRetry(InSlot);
		}

		Entry->bInFlight = true;
		++Entry->Attempts;
		Entry->LastAttemptSec = CurrentTimeSec();

		const uint64 Token = Entry->Token;
		const ECalPendingCloseStage StepStage = Entry->Stage;
		const FGuid ReqSession = Entry->Session;
		const FCalCheckpoint ReqCp = Entry->Checkpoint;

		TWeakPtr<FCalDetachedCloseQueue> WeakQueue = AsWeak();
		FCalSaveDone Done = [WeakQueue, InSlot, Token, StepStage](FCalSaveResult Result)
		{
			if (TSharedPtr<FCalDetachedCloseQueue> Queue = WeakQueue.Pin())
			{
				Queue->OnStepResult(InSlot, Token, StepStage, Result);
			}
		};

		bool bSent = false;
		if (StepStage == ECalPendingCloseStage::Checkpoint)
		{
			if (Host.SendCheckpoint)
			{
				bSent = Host.SendCheckpoint(InSlot, ReqSession, ReqCp, MoveTemp(Done));
			}
		}
		else if (StepStage == ECalPendingCloseStage::Close)
		{
			if (Host.SendClose)
			{
				bSent = Host.SendClose(InSlot, ReqSession, MoveTemp(Done));
			}
		}

		if (!bSent)
		{
			FCalSaveResult Unavailable;
			Unavailable.bOk = false;
			Unavailable.Error = TEXT("Profile storage is temporarily unavailable.");
			OnStepResult(InSlot, Token, StepStage, Unavailable);
		}
	}

	void OnStepResult(int32 InSlot, uint64 Token, ECalPendingCloseStage CompletedStage, const FCalSaveResult& Result)
	{
		if (bShuttingDown)
		{
			return;
		}
		FCalPendingSlotClose* Entry = Pending.Find(InSlot);
		if (!Entry || Entry->Token != Token || Entry->Stage != CompletedStage)
		{
			return;
		}

		Entry->bInFlight = false;

		if (CompletedStage == ECalPendingCloseStage::Checkpoint)
		{
			// 1. Confirmed checkpoint persisted.
			if (Result.bOk)
			{
				Entry->bCheckpointPending = false;
				Entry->Stage = ECalPendingCloseStage::Close;
				Entry->Attempts = 0;
				Dispatch(InSlot);
				return;
			}

			// 2. Newer or equal checkpoint already stored (e.g. indeterminate prior commit succeeded):
			// never bump Sequence or overwrite newer progress; advance directly to Close.
			if (Result.bExists && Result.Checkpoint.Sequence >= Entry->Checkpoint.Sequence)
			{
				Entry->bCheckpointPending = false;
				Entry->Stage = ECalPendingCloseStage::Close;
				Entry->Attempts = 0;
				Dispatch(InSlot);
				return;
			}

			// 3. Session already revoked/expired in SQLite: slot is no longer locked in DB.
			if (IsSessionAlreadyClosedError(Result.Error))
			{
				if (Host.CancelRetry)
				{
					Host.CancelRetry(InSlot);
				}
				Pending.Remove(InSlot);
				return;
			}

			// 4. No character row or non-retryable checkpoint payload error: still must close session.
			if ((!Result.bExists && IsMissingCharacterError(Result.Error)) || IsNonRetryableCheckpointError(Result.Error))
			{
				Entry->bCheckpointPending = false;
				Entry->Stage = ECalPendingCloseStage::Close;
				Entry->Attempts = 0;
				Dispatch(InSlot);
				return;
			}

			// 5. Transient / indeterminate failure: bounded retry with the exact same Sequence.
			if (Entry->Attempts < MaxPendingCloseAttempts && Host.ScheduleRetry)
			{
				Host.ScheduleRetry(InSlot, Entry->Token, ComputeCloseRetryDelaySec(Entry->Attempts));
				return;
			}

			Entry->Stage = ECalPendingCloseStage::Exhausted;
			UE_LOG(LogCalyx, Error, TEXT("CalyxProfile: detached checkpoint retry exhausted for slot %d (%s); keeping slot locked until confirmed."),
				InSlot, *Result.Error);
			return;
		}

		if (CompletedStage == ECalPendingCloseStage::Close)
		{
			// 1. Confirmed closed or already revoked/expired in SQLite: release slot lock.
			if (Result.bOk || IsSessionAlreadyClosedError(Result.Error))
			{
				if (Host.CancelRetry)
				{
					Host.CancelRetry(InSlot);
				}
				Pending.Remove(InSlot);
				return;
			}

			// 2. Transient / indeterminate failure: bounded retry while keeping slot locked.
			if (Entry->Attempts < MaxPendingCloseAttempts && Host.ScheduleRetry)
			{
				Host.ScheduleRetry(InSlot, Entry->Token, ComputeCloseRetryDelaySec(Entry->Attempts));
				return;
			}

			// 3. Exhausted: never unlock before confirmed.
			Entry->Stage = ECalPendingCloseStage::Exhausted;
			Host.ReportExhaustion(InSlot, Result.Error);
		}
	}

	FCalDetachedCloseHost Host;
	TMap<int32, FCalPendingSlotClose> Pending;
	uint64 NextToken = 0;
	bool bShuttingDown = false;
};

// ============================================================================
// UCalyxProfileWorldSubsystem
// ============================================================================

bool UCalyxProfileWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World != nullptr && World->IsGameWorld();
}

void UCalyxProfileWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bShuttingDown = false;
	bConfigEvaluated = false;
	bValidDbConfig = false;
	DatabasePath.Reset();
	DbConfigError.Reset();
	DetachedCloseQueue.Reset();
	PendingCloseTimers.Reset();
	ActiveSlotSessions.Reset();
	WorldRelays = 0;
	FordRelay = ECalRelay::Broken;
	Town = FCalTown();
}

void UCalyxProfileWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (IsWorldProfileModeAllowed(&InWorld))
	{
		FString Error;
		EnsureConfigured(Error);
	}
}

void UCalyxProfileWorldSubsystem::OnWorldEndPlay(UWorld& InWorld)
{
	// Flush every pawn's final checkpoint + Close and destroy the SQLite store immediately
	// when this world stops so a stopped world can never clobber newer progress.
	ShutdownStoreAndCloseAll();
	Super::OnWorldEndPlay(InWorld);
}

void UCalyxProfileWorldSubsystem::Deinitialize()
{
	ShutdownStoreAndCloseAll();
	Super::Deinitialize();
}

bool UCalyxProfileWorldSubsystem::IsWorldProfileModeAllowed(const UWorld* World)
{
	if (!World || !World->IsGameWorld())
	{
		return false;
	}

	const TCHAR* CmdLine = FCommandLine::Get();
	if (!FParse::Param(CmdLine, TEXT("CalyxProfiles")))
	{
		return false;
	}

	const ENetMode NetMode = World->GetNetMode();
	if (NetMode == NM_Standalone)
	{
		return true;
	}

#if !UE_BUILD_SHIPPING
	if (NetMode == NM_DedicatedServer)
	{
		if (!FParse::Param(CmdLine, TEXT("CalyxLocalGuests")))
		{
			return false;
		}
		FString MultiHome;
		if (!FParse::Value(CmdLine, TEXT("multihome="), MultiHome))
		{
			return false;
		}
		return MultiHome.TrimStartAndEnd().Equals(TEXT("127.0.0.1"), ESearchCase::IgnoreCase);
	}
#endif

	// Never enable on NM_ListenServer, NM_Client, Shipping dedicated servers, or remote hosts.
	return false;
}

bool UCalyxProfileWorldSubsystem::ResolveDatabasePath(FString& OutPath, FString& OutError)
{
	OutPath.Reset();
	OutError.Reset();

#if WITH_EDITOR
	const TCHAR* CmdLine = FCommandLine::Get();
	if (HasCommandLineTokenPrefix(CmdLine, TEXT("-CalyxProfileTest")))
	{
		FString TestId;
		if (!FParse::Value(CmdLine, TEXT("CalyxProfileTest="), TestId))
		{
			OutError = TEXT("Invalid profile test identifier.");
			return false;
		}
		TestId.TrimStartAndEndInline();
		if (!IsValidTestIdentifier(TestId))
		{
			OutError = TEXT("Invalid profile test identifier.");
			return false;
		}
		// Always the project's own Saved folder. Checks that run side by side each get another one for what Unreal writes,
		// and a check that restarts its server may come back in the other slot.
		OutPath = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectDir(), TEXT("Saved/ProfileTests"), TestId, TEXT("Reach.sqlite")));
		return true;
	}
#endif

	// Packaged and offscreen checks may display the chooser. Only isolated editor fixtures may access data.
	if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) || FParse::Param(FCommandLine::Get(), TEXT("CalyxOpeningOnly")))
	{
		OutError = TEXT("This preview cannot open local saves.");
		return false;
	}
	const FString UserSettings = FPlatformProcess::UserSettingsDir();
	if (UserSettings.IsEmpty())
	{
		OutError = TEXT("Local user settings directory is unavailable.");
		return false;
	}
	OutPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(UserSettings, TEXT("Calyx"), TEXT("Local"), TEXT("Reach.sqlite")));
	return true;
}

bool UCalyxProfileWorldSubsystem::IsProfileModeEnabled() const
{
	return !bShuttingDown && IsWorldProfileModeAllowed(GetWorld());
}

bool UCalyxProfileWorldSubsystem::EnsureConfigured(FString& OutError)
{
	if (!IsProfileModeEnabled())
	{
		OutError = TEXT("Local profile mode is not enabled.");
		return false;
	}
	if (!bConfigEvaluated)
	{
		bConfigEvaluated = true;
		bValidDbConfig = ResolveDatabasePath(DatabasePath, DbConfigError);
		if (!bValidDbConfig)
		{
			UE_LOG(LogCalyx, Error, TEXT("CalyxProfile: %s"), *DbConfigError);
		}
	}
	if (!bValidDbConfig)
	{
		OutError = DbConfigError;
		return false;
	}
	return true;
}

FCalyxProfileStore* UCalyxProfileWorldSubsystem::GetStore(FString& OutError)
{
	if (bShuttingDown)
	{
		OutError = TEXT("World is closing.");
		return nullptr;
	}
	if (!EnsureConfigured(OutError))
	{
		return nullptr;
	}
	if (!Store)
	{
		const FString Dir = FPaths::GetPath(DatabasePath);
		if (!Dir.IsEmpty() && !IFileManager::Get().MakeDirectory(*Dir, true))
		{
			OutError = TEXT("Could not prepare local profile folder.");
			UE_LOG(LogCalyx, Error, TEXT("CalyxProfile: failed to create directory %s"), *Dir);
			return nullptr;
		}
		Store = MakeShared<FCalyxProfileStore>(DatabasePath);
	}
	return Store.Get();
}

void UCalyxProfileWorldSubsystem::EnsureDetachedCloseQueue()
{
	if (DetachedCloseQueue || bShuttingDown)
	{
		return;
	}

	TWeakObjectPtr<UCalyxProfileWorldSubsystem> WeakSub(this);
	FCalDetachedCloseHost Host;
	Host.ReportExhaustion = [](int32 Slot, const FString& Reason)
	{
		UE_LOG(LogCalyx, Error, TEXT("CalyxProfile: detached close retry exhausted for slot %d (%s); keeping slot locked until confirmed."),
			Slot, *Reason);
	};
	Host.NowSec = []() -> double
	{
		return FPlatformTime::Seconds();
	};
	Host.SendCheckpoint = [WeakSub](int32 InSlot, const FGuid& InSession, const FCalCheckpoint& Cp, FCalSaveDone Done) -> bool
	{
		UCalyxProfileWorldSubsystem* Self = WeakSub.Get();
		if (!Self || Self->bShuttingDown || IsEngineExitRequested())
		{
			return false;
		}
		const UWorld* World = Self->GetWorld();
		if (!World || World->bIsTearingDown)
		{
			return false;
		}
		FString StoreError;
		FCalyxProfileStore* ActiveStore = Self->GetStore(StoreError);
		if (!ActiveStore)
		{
			return false;
		}
		ActiveStore->Checkpoint(InSlot, InSession, Cp, MoveTemp(Done));
		return true;
	};
	Host.SendClose = [WeakSub](int32 InSlot, const FGuid& InSession, FCalSaveDone Done) -> bool
	{
		UCalyxProfileWorldSubsystem* Self = WeakSub.Get();
		if (!Self || Self->bShuttingDown || IsEngineExitRequested())
		{
			return false;
		}
		const UWorld* World = Self->GetWorld();
		if (!World || World->bIsTearingDown)
		{
			return false;
		}
		FString StoreError;
		FCalyxProfileStore* ActiveStore = Self->GetStore(StoreError);
		if (!ActiveStore)
		{
			return false;
		}
		ActiveStore->Close(InSlot, InSession, MoveTemp(Done));
		return true;
	};
	Host.ScheduleRetry = [WeakSub](int32 InSlot, uint64 Token, float DelaySec)
	{
		if (UCalyxProfileWorldSubsystem* Self = WeakSub.Get())
		{
			Self->SchedulePendingCloseRetry(InSlot, Token, DelaySec);
		}
	};
	Host.CancelRetry = [WeakSub](int32 InSlot)
	{
		if (UCalyxProfileWorldSubsystem* Self = WeakSub.Get())
		{
			Self->CancelPendingCloseRetry(InSlot);
		}
	};

	DetachedCloseQueue = MakeShared<FCalDetachedCloseQueue>(MoveTemp(Host));
}

void UCalyxProfileWorldSubsystem::QueueDetachedClose(
	int32 InSlot,
	const FGuid& InSession,
	const UCalyxProfileComponent* OwnerComp,
	bool bSaveCheckpoint,
	const FCalCheckpoint& FinalCheckpoint)
{
	if (InSlot < MinProfileSlot || InSlot > MaxProfileSlot)
	{
		return;
	}

	// Atomically transfer slot ownership from the departing component to the subsystem-owned close queue.
	if (const TWeakObjectPtr<UCalyxProfileComponent>* Found = SlotLocks.Find(InSlot))
	{
		if (!Found->IsValid() || Found->Get() == OwnerComp)
		{
			SlotLocks.Remove(InSlot);
			ActiveSlotSessions.Remove(InSlot);
		}
	}

	if (bShuttingDown || !InSession.IsValid())
	{
		return;
	}

	EnsureDetachedCloseQueue();
	if (DetachedCloseQueue)
	{
		DetachedCloseQueue->Enqueue(InSlot, InSession, bSaveCheckpoint, FinalCheckpoint);
	}
}

void UCalyxProfileWorldSubsystem::SchedulePendingCloseRetry(int32 InSlot, uint64 Token, float DelaySec)
{
	if (bShuttingDown || IsEngineExitRequested())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return;
	}

	FTimerHandle& Handle = PendingCloseTimers.FindOrAdd(InSlot);
	World->GetTimerManager().ClearTimer(Handle);

	TWeakObjectPtr<UCalyxProfileWorldSubsystem> WeakSub(this);
	World->GetTimerManager().SetTimer(
		Handle,
		FTimerDelegate::CreateLambda([WeakSub, InSlot, Token]()
		{
			UCalyxProfileWorldSubsystem* Self = WeakSub.Get();
			if (!Self || Self->bShuttingDown || IsEngineExitRequested())
			{
				return;
			}
			const UWorld* LocalWorld = Self->GetWorld();
			if (!LocalWorld || LocalWorld->bIsTearingDown)
			{
				return;
			}
			if (Self->DetachedCloseQueue)
			{
				Self->DetachedCloseQueue->OnRetryTimer(InSlot, Token);
			}
		}),
		FMath::Max(0.05f, DelaySec),
		false);
}

void UCalyxProfileWorldSubsystem::CancelPendingCloseRetry(int32 InSlot)
{
	if (FTimerHandle* Handle = PendingCloseTimers.Find(InSlot))
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(*Handle);
		}
		PendingCloseTimers.Remove(InSlot);
	}
}

void UCalyxProfileWorldSubsystem::RegisterComponent(UCalyxProfileComponent* Comp)
{
	if (!bShuttingDown && IsValid(Comp))
	{
		RegisteredComponents.Add(Comp);
	}
}

void UCalyxProfileWorldSubsystem::UnregisterComponent(UCalyxProfileComponent* Comp)
{
	if (Comp)
	{
		RegisteredComponents.Remove(Comp);
	}
}

void UCalyxProfileWorldSubsystem::PublishWorldRelays(uint32 Relays, bool bJustHappened)
{
	const uint32 Added = Relays & ~WorldRelays;
	if (bShuttingDown || Added == 0)
	{
		return;
	}
	WorldRelays |= Added;
	if (!(Added & CalyxJobs::FordRelay))
	{
		return;
	}
	FordRelay = bJustHappened ? ECalRelay::Repaired : ECalRelay::Restored;
	for (const TWeakObjectPtr<UCalyxProfileComponent>& Comp : RegisteredComponents)
	{
		if (Comp.IsValid())
		{
			Comp->SetRelay(FordRelay);
		}
	}
}

void UCalyxProfileWorldSubsystem::PublishTown(const FCalTown& Now)
{
	// The tally only grows, so its total says which of two answers is the newer one.
	auto Total = [](const FCalTown& It)
	{
		int64 Sum = 0;
		for (const FCalTownWorks& Works : It.Works) Sum += int64(Works.Given.Shards) + Works.Given.Salvage + Works.Given.Sunleaf;
		return Sum;
	};
	if (bShuttingDown || !Now.bKnown || (Town.bKnown && Total(Now) < Total(Town)) || Now == Town)
	{
		return;
	}
	for (const FCalTownProject& Project : CalyxTown::Projects())
	{
		if (Town.bKnown && !CalyxTown::IsDone(Town, Project.Id) && CalyxTown::IsDone(Now, Project.Id))
		{
			UE_LOG(LogCalyx, Display, TEXT("Town project %d finished: %s"), Project.Id, Project.Title);
		}
	}
	Town = Now;
	for (const TWeakObjectPtr<UCalyxProfileComponent>& Comp : RegisteredComponents)
	{
		if (Comp.IsValid())
		{
			Comp->SetTown(Town);
		}
	}
}

void UCalyxProfileWorldSubsystem::PruneStaleSlots()
{
	TArray<TPair<int32, FGuid>> OrphanedSessions;

	for (auto It = SlotLocks.CreateIterator(); It; ++It)
	{
		const int32 LockedSlot = It.Key();
		UCalyxProfileComponent* Comp = It.Value().Get();
		if (IsValid(Comp) && IsValid(Comp->GetOwner()))
		{
			// Keep live and destroying pawns locked until EndPlay transfers them to DetachedCloseQueue.
			continue;
		}

		// Pawn/component was GC'd without EndPlay: never unlock silently if a DB session may still be open.
		if (const FGuid* OrphanSession = ActiveSlotSessions.Find(LockedSlot); OrphanSession && OrphanSession->IsValid())
		{
			OrphanedSessions.Emplace(LockedSlot, *OrphanSession);
		}
		ActiveSlotSessions.Remove(LockedSlot);
		It.RemoveCurrent();
	}

	if (!OrphanedSessions.IsEmpty() && !bShuttingDown)
	{
		EnsureDetachedCloseQueue();
		if (DetachedCloseQueue)
		{
			for (const TPair<int32, FGuid>& Pair : OrphanedSessions)
			{
				DetachedCloseQueue->Enqueue(Pair.Key, Pair.Value, false, FCalCheckpoint());
			}
		}
	}
}

bool UCalyxProfileWorldSubsystem::IsSlotAvailable(int32 InSlot, const UCalyxProfileComponent* Requester, FString& OutError)
{
	if (bShuttingDown)
	{
		OutError = TEXT("World is closing.");
		return false;
	}
	if (InSlot < MinProfileSlot || InSlot > MaxProfileSlot)
	{
		OutError = TEXT("Choose a local slot from 1 to 20.");
		return false;
	}

	PruneStaleSlots();

	// Never unlock or reuse a slot while a detached disconnect close is unconfirmed.
	if (DetachedCloseQueue && DetachedCloseQueue->IsSlotPending(InSlot))
	{
		DetachedCloseQueue->OnSlotProbed(InSlot);
		if (DetachedCloseQueue->IsSlotPending(InSlot))
		{
			OutError = FString::Printf(TEXT("Local slot %d is finishing sign-out. Please try again in a moment."), InSlot);
			return false;
		}
	}

	if (const TWeakObjectPtr<UCalyxProfileComponent>* Found = SlotLocks.Find(InSlot))
	{
		const UCalyxProfileComponent* Holder = Found->Get();
		if (Holder != nullptr && Holder != Requester)
		{
			OutError = FString::Printf(TEXT("Local slot %d is already in use."), InSlot);
			return false;
		}
	}
	return true;
}

bool UCalyxProfileWorldSubsystem::TryAcquireSlot(int32 InSlot, UCalyxProfileComponent* Requester, FGuid& OutSession, FString& OutError)
{
	OutSession.Invalidate();
	if (!IsValid(Requester))
	{
		OutError = TEXT("Invalid profile component.");
		return false;
	}
	if (!IsSlotAvailable(InSlot, Requester, OutError))
	{
		return false;
	}
	OutSession = FGuid::NewGuid();
	SlotLocks.Add(InSlot, Requester);
	ActiveSlotSessions.Add(InSlot, OutSession);
	RegisteredComponents.Add(Requester);
	return true;
}

void UCalyxProfileWorldSubsystem::ReleaseSlot(int32 InSlot, const UCalyxProfileComponent* OwnerComp)
{
	if (InSlot < MinProfileSlot || InSlot > MaxProfileSlot)
	{
		return;
	}
	if (const TWeakObjectPtr<UCalyxProfileComponent>* Found = SlotLocks.Find(InSlot))
	{
		if (!Found->IsValid() || Found->Get() == OwnerComp)
		{
			SlotLocks.Remove(InSlot);
			ActiveSlotSessions.Remove(InSlot);
		}
	}
}

bool UCalyxProfileWorldSubsystem::OwnsSlot(int32 InSlot, const UCalyxProfileComponent* OwnerComp) const
{
	if (!OwnerComp || InSlot < MinProfileSlot || InSlot > MaxProfileSlot)
	{
		return false;
	}
	if (DetachedCloseQueue && DetachedCloseQueue->IsSlotPending(InSlot))
	{
		return false;
	}
	const TWeakObjectPtr<UCalyxProfileComponent>* Found = SlotLocks.Find(InSlot);
	return Found != nullptr && Found->Get() == OwnerComp;
}

void UCalyxProfileWorldSubsystem::ShutdownStoreAndCloseAll()
{
	if (!bShuttingDown)
	{
		bShuttingDown = true;

		if (UWorld* World = GetWorld())
		{
			for (TPair<int32, FTimerHandle>& Pair : PendingCloseTimers)
			{
				World->GetTimerManager().ClearTimer(Pair.Value);
			}
		}
		PendingCloseTimers.Reset();

		TArray<UCalyxProfileComponent*> ToClose;
		ToClose.Reserve(RegisteredComponents.Num() + SlotLocks.Num());
		for (const TWeakObjectPtr<UCalyxProfileComponent>& WeakComp : RegisteredComponents)
		{
			if (UCalyxProfileComponent* Comp = WeakComp.Get(); IsValid(Comp))
			{
				ToClose.AddUnique(Comp);
			}
		}
		for (const TPair<int32, TWeakObjectPtr<UCalyxProfileComponent>>& Pair : SlotLocks)
		{
			if (UCalyxProfileComponent* Comp = Pair.Value.Get(); IsValid(Comp))
			{
				ToClose.AddUnique(Comp);
			}
		}

		TSet<int32> ClosedSlots;
		for (UCalyxProfileComponent* Comp : ToClose)
		{
			const int32 CompSlot = Comp->Slot;
			Comp->ServerCloseForWorldShutdown();
			if (CompSlot >= MinProfileSlot && CompSlot <= MaxProfileSlot)
			{
				ClosedSlots.Add(CompSlot);
			}
		}

		// Close any orphaned sessions whose components were already GC'd before shutdown.
		if (FCalyxProfileStore* ActiveStore = Store.Get())
		{
			for (const TPair<int32, FGuid>& Pair : ActiveSlotSessions)
			{
				if (!ClosedSlots.Contains(Pair.Key) && Pair.Value.IsValid())
				{
					ActiveStore->Close(Pair.Key, Pair.Value);
				}
			}
		}

		if (DetachedCloseQueue)
		{
			FCalyxProfileStore* ActiveStore = Store.Get();
			DetachedCloseQueue->ShutdownAndDrain(
				[ActiveStore](int32 SlotNum, const FGuid& Sess, const FCalCheckpoint& Cp)
				{
					if (ActiveStore)
					{
						ActiveStore->Checkpoint(SlotNum, Sess, Cp);
					}
				},
				[ActiveStore](int32 SlotNum, const FGuid& Sess)
				{
					if (ActiveStore)
					{
						ActiveStore->Close(SlotNum, Sess);
					}
				});
			DetachedCloseQueue.Reset();
		}

		SlotLocks.Reset();
		ActiveSlotSessions.Reset();
		RegisteredComponents.Reset();
	}

	if (Store)
	{
		Store->Flush();
		Store.Reset();
		UE_LOG(LogCalyx, Display, TEXT("CalyxProfile: local save worker stopped after final flush"));
	}
}

// ============================================================================
// UCalyxProfileComponent
// ============================================================================

UCalyxProfileComponent::UCalyxProfileComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCalyxProfileComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCalyxProfileComponent, Outfit);
	DOREPLIFETIME(UCalyxProfileComponent, Relay);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, TownState, COND_OwnerOnly); // everyone's own pawn has a copy
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Phase, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Slot, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, State, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Feedback, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, bPending, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Gathered, COND_OwnerOnly);
}

void UCalyxProfileComponent::BeginPlay()
{
	Super::BeginPlay();

	if (ACalyxCharacter* OwnerChar = GetOwnerCharacter())
	{
		OwnerChar->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UCalyxProfileComponent::HandleControllerChanged);
	}

	if (HasOwnerAuthority())
	{
		if (ACalyxCharacter* OwnerChar = GetOwnerCharacter())
		{
			const FVector StartLoc = OwnerChar->GetActorLocation();
			float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
			float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
			GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);
			if (IsSafeReachLocation(StartLoc, Radius))
			{
				DefaultSafeSpawn = StartLoc;
				DefaultSafeRot = FRotator(0.0f, OwnerChar->GetActorRotation().Yaw, 0.0f);
			}
			else
			{
				DefaultSafeSpawn = FallbackReachSpawn;
				DefaultSafeRot = FRotator::ZeroRotator;
			}
			bCapturedDefaultSpawn = true;
		}

		UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
		if (Sub && Sub->IsProfileModeEnabled())
		{
			Sub->RegisterComponent(this);
			Relay = Sub->FordRelay;
			TownState = Sub->Town;
			Slot = 0;
			State = FCalProgress();
			Outfit = FCalOutfit();
			bPending = false;
			bPendingWeaponChange = false;
			bSigningOut = false;
			bSignOutCheckpointConfirmed = false;
			Session.Invalidate();
			CheckpointSequence = 0;
			LastSafeCheckpoint = MakeDefaultSafeCheckpoint();
			PendingSignOutCheckpoint = LastSafeCheckpoint;

			FString ConfigError;
			// An offscreen opening capture can draw the chooser without opening
			// a database. GetStore still refuses any access to real saves.
			const bool bChooserPreview = IsNetMode(NM_Standalone)
				&& FParse::Param(FCommandLine::Get(), TEXT("CalyxOpeningOnly"))
				&& FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
			if (!bChooserPreview && !Sub->EnsureConfigured(ConfigError))
			{
				Phase = ECalProfileStep::Failed;
				Feedback = ConfigError.IsEmpty() ? TEXT("Local profile storage is unavailable.") : ConfigError;
			}
			else
			{
				Phase = ECalProfileStep::Choose;
				Feedback.Reset();
			}

			LockPawnForLobby(false);
			ForceOwnerNetUpdate();
		}
		else
		{
			Phase = ECalProfileStep::Guest;
		}
	}

	if (!IsNetMode(NM_DedicatedServer) && Outfit.bActive && !bPreview)
	{
		ApplyConfirmedOutfit();
	}
	if (RelayRestored())
	{
		ShowRelay(false);
	}
	if (CalyxTown::IsDone(TownState, CalyxTown::Lanterns))
	{
		ShowTown(FCalTown());
	}
}

void UCalyxProfileComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ACalyxCharacter* OwnerChar = GetOwnerCharacter())
	{
		OwnerChar->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UCalyxProfileComponent::HandleControllerChanged);
	}

	if (bPreview)
	{
		EndPreview();
	}

	StopCheckpointTimer();

	if (HasOwnerAuthority())
	{
		const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
		const bool bWasInFoundry = OwnerChar && CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation());
		CloseActiveSession(true);
		if (UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem())
		{
			Sub->UnregisterComponent(this);
		}
		if (bWasInFoundry)
		{
			const UWorld* World = GetWorld();
			if (World && !World->bIsTearingDown)
			{
				MaybeResetEmptyFoundryBoss(OwnerChar);
			}
		}
	}

	Super::EndPlay(Reason);
}

// ---- Queries & Local Preview ----

bool UCalyxProfileComponent::AtCamp() const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || OwnerChar->IsActorBeingDestroyed())
	{
		return false;
	}
	if (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated())
	{
		return false;
	}
	const FVector Loc = OwnerChar->GetActorLocation();
	if (CalyxRescue::IsInFoundry(Loc))
	{
		return false;
	}
	float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);
	const FVector Feet = Loc - FVector(0.0, 0.0, static_cast<double>(HalfHeight));
	const FVector Loom = WeaverLoomPosition();
	return FVector::DistSquared(Feet, Loom) <= CampRangeCm * CampRangeCm;
}

bool UCalyxProfileComponent::AtForge() const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	return IsValid(OwnerChar) && !OwnerChar->IsActorBeingDestroyed() && SunreachGather::AtForge(*OwnerChar);
}

float UCalyxProfileComponent::GatherSecondsLeft(int32 NodeId) const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!Playing() || !IsValid(OwnerChar) || !OwnerChar->Hunt)
	{
		return 0.f;
	}
	const FCalGatherRest* Rest = Gathered.FindByPredicate([NodeId](const FCalGatherRest& It) { return It.NodeId == NodeId; });
	return Rest ? float(FMath::Clamp(Rest->ReadyAt - OwnerChar->Hunt->GetClockTime(), 0.0, RegrowthSec)) : 0.f;
}

FCalGearStats UCalyxProfileComponent::Stats(ECalyxWeapon Weapon) const
{
	if (!Playing() || !CalyxRoster::Valid(Weapon))
	{
		return FCalGearStats();
	}
	return CalyxGear::Stats(State, Weapon);
}

FCalGearStats UCalyxProfileComponent::Stats(bool bBow) const
{
	return Stats(bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
}

bool UCalyxProfileComponent::AllowsSkill(ECalyxWeapon Weapon, int32 SkillIndex) const
{
	if (!CalyxRoster::Valid(Weapon))
	{
		return false;
	}
	if (!Enabled())
	{
		return true;
	}
	if (!Playing())
	{
		return false;
	}
	return CalyxGear::SkillUnlocked(CalyxGear::WeaponXP(State, Weapon), SkillIndex);
}

bool UCalyxProfileComponent::AllowsSkill(bool bBow, int32 SkillIndex) const
{
	return AllowsSkill(bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear, SkillIndex);
}

void UCalyxProfileComponent::Preview(const FCalOutfit& Draft)
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || !OwnerChar->IsLocallyControlled())
	{
		return;
	}
	if (!CalyxGear::IsLookValid(Draft.Look))
	{
		return;
	}
	FCalOutfit CleanDraft = Draft;
	CleanDraft.bActive = true;
	if (!CalyxRoster::Valid(CleanDraft.Primary))
	{
		CleanDraft.Primary = (Outfit.bActive && CalyxRoster::Valid(Outfit.Primary)) ? Outfit.Primary : ECalyxWeapon::Spear;
	}
	if (!CalyxRoster::Valid(CleanDraft.Secondary) || CleanDraft.Secondary == CleanDraft.Primary)
	{
		CleanDraft.Secondary = (Outfit.bActive && CalyxRoster::Valid(Outfit.Secondary) && Outfit.Secondary != CleanDraft.Primary)
			? Outfit.Secondary
			: (CleanDraft.Primary == ECalyxWeapon::Spear ? ECalyxWeapon::Bow : ECalyxWeapon::Spear);
	}
	PreviewOutfit = CleanDraft;
	bPreview = true;
	ApplyAppearance(CleanDraft);
}

void UCalyxProfileComponent::EndPreview()
{
	bPreview = false;
	if (!IsNetMode(NM_DedicatedServer))
	{
		ApplyConfirmedOutfit();
	}
}

void UCalyxProfileComponent::OnRep_Outfit()
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	// A newly replicated committed outfit supersedes any completed local preview and restores appearance after relogin.
	bPreview = false;
	ApplyConfirmedOutfit();
}

void UCalyxProfileComponent::HandleControllerChanged(APawn* /*Pawn*/, AController* /*OldController*/, AController* NewController)
{
	if (HasOwnerAuthority() && Enabled() && !Playing())
	{
		if (ACalyxCharacter* OwnerChar = GetOwnerCharacter())
		{
			if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
			{
				Move->DefaultLandMovementMode = MOVE_None;
				Move->StopMovementImmediately();
				Move->DisableMovement();
			}
		}
	}

	if (!IsNetMode(NM_DedicatedServer) && NewController != nullptr && Outfit.bActive && !bPreview)
	{
		ApplyConfirmedOutfit();
	}
}

// ---- Authority Non-RPC Actions ----

bool UCalyxProfileComponent::ServerAward(const FString& Key, const FString& Kind, uint8 Parts, TFunction<void(bool)> Finished,
	TOptional<ECalyxWeapon> EarnedWith, int32 MachineLevel)
{
	bAwardNeedsSpace = false;
	if (!HasOwnerAuthority() || !Playing())
	{
		return false;
	}
	if (bSavingCredit)
	{
		// A friend's kill must not swallow this press. Finished still hears the outcome exactly once.
		TSharedRef<TFunction<void(bool)>> Tell = MakeShared<TFunction<void(bool)>>(MoveTemp(Finished));
		return HoldForCredit([this, Key, Kind, Parts, Tell, EarnedWith, MachineLevel]()
		{
			auto Done = [Tell](bool bCommitted) { if (*Tell) (*Tell)(bCommitted); };
			if (!ServerAward(Key, Kind, Parts, Done, EarnedWith, MachineLevel))
			{
				Done(false);
			}
		});
	}
	if (Busy())
	{
		return false;
	}
	if (Slot < MinProfileSlot || Slot > MaxProfileSlot || !Session.IsValid())
	{
		return false;
	}
	if (!IsValidStableToken(Key, MaxAwardKeyLength) || !IsValidStableToken(Kind, MaxAwardKindLength))
	{
		return false;
	}

	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || OwnerChar->IsActorBeingDestroyed() || !OwnerChar->GetController())
	{
		return false;
	}
	if (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated())
	{
		return false;
	}

	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub || !Sub->IsProfileModeEnabled() || Sub->IsShuttingDown() || !Sub->OwnsSlot(Slot, this))
	{
		return false;
	}
	FString StoreError;
	if (!Sub->GetStore(StoreError))
	{
		Feedback = StoreError.IsEmpty() ? TEXT("Profile storage is unavailable.") : StoreError;
		ForceOwnerNetUpdate();
		return false;
	}

	FCalProgress Candidate = State;
	const int32 Credits = JobCredit.Num();
	AddWaitingCredit(Candidate);
	const ECalyxWeapon ActiveWeapon = EarnedWith.Get(ResolveActiveWeapon(OwnerChar->Weapon, State));
	FString AwardError;
	// A full bag refuses the claim and leaves the wreck, so the dice come from the wreck itself. Pressing again rolls the same.
	int32 Seed = CalyxGear::LootSeed(Key, State.Name);
#if WITH_EDITOR
	if (FParse::Param(FCommandLine::Get(), TEXT("CalyxPlainLoot"))) Seed = 0; // Save checks compare exact totals.
#endif
	if (!CalyxGear::Award(Candidate, Kind, Parts, ActiveWeapon, Seed, AwardError, MachineLevel))
	{
		bAwardNeedsSpace = AwardError == CalyxGear::LootNeedsSpace;
		Feedback = AwardError.IsEmpty() ? TEXT("Could not claim reward.") : AwardError;
		ForceOwnerNetUpdate();
		return false;
	}
	// Same transaction and receipt as the loot, so a replayed claim can never count twice.
	CalyxJobs::Advance(Candidate, ECalJobEvent::Collect, CollectTarget(Kind));
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Reward validation failed.");
		ForceOwnerNetUpdate();
		return false;
	}

	// Finished(true) runs after the committed Progress() is in place. HuntPlayerComponent reads Progress().Salvage there.
	CommitCandidate(Candidate, TEXT("award"), Key, MoveTemp(Finished), Credits, Kind);
	return true;
}

void UCalyxProfileComponent::ServerCheckpoint()
{
	if (!HasOwnerAuthority() || !Playing() || bSigningOut)
	{
		return;
	}
	if (Slot < MinProfileSlot || Slot > MaxProfileSlot || !Session.IsValid())
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || OwnerChar->IsActorBeingDestroyed())
	{
		return;
	}

	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub || !Sub->IsProfileModeEnabled() || Sub->IsShuttingDown() || !Sub->OwnsSlot(Slot, this))
	{
		return;
	}

	FString StoreError;
	FCalyxProfileStore* Store = Sub->GetStore(StoreError);
	if (!Store)
	{
		return;
	}

	const FCalCheckpoint Checkpoint = BuildCheckpointForSave();
	Store->Checkpoint(Slot, Session, Checkpoint);
}

void UCalyxProfileComponent::ServerClose()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	CloseActiveSession(true);
}

#if WITH_EDITOR
bool UCalyxProfileComponent::ServerSetMasteryForTest(ECalyxWeapon Weapon, int32 WeaponXP, TFunction<void(bool)> Finished)
{
	if (!HasOwnerAuthority() || !Playing() || Busy())
	{
		return false;
	}
	if (!IsIsolatedProfileTestMode())
	{
		return false;
	}
	if (!CalyxRoster::Valid(Weapon) || WeaponXP < 0)
	{
		return false;
	}
	if (Slot < MinProfileSlot || Slot > MaxProfileSlot || !Session.IsValid())
	{
		return false;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || OwnerChar->IsActorBeingDestroyed())
	{
		return false;
	}
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FString StoreError;
	FCalyxProfileStore* Store = Sub ? Sub->GetStore(StoreError) : nullptr;
	if (!Sub || !Store || !Sub->IsProfileModeEnabled() || Sub->IsShuttingDown() || !Sub->OwnsSlot(Slot, this))
	{
		return false;
	}

	const int32 ClampedXP = FMath::Clamp(WeaponXP, 0, CalyxGear::MasteryXP(CalyxGear::MaxLevel));
	if (CalyxGear::WeaponXP(State, Weapon) == ClampedXP)
	{
		if (Finished)
		{
			Finished(true);
		}
		return true;
	}

	FCalProgress Candidate = State;
	switch (Weapon)
	{
	case ECalyxWeapon::Spear:  Candidate.SpearXP = ClampedXP;  break;
	case ECalyxWeapon::Bow:    Candidate.BowXP = ClampedXP;    break;
	case ECalyxWeapon::Maul:   Candidate.MaulXP = ClampedXP;   break;
	case ECalyxWeapon::Pulse:  Candidate.PulseXP = ClampedXP;  break;
	case ECalyxWeapon::Mender: Candidate.MenderXP = ClampedXP; break;
	default: return false;
	}

	if (!CalyxGear::IsValid(Candidate))
	{
		return false;
	}

	CommitCandidate(Candidate, TEXT("test_mastery"), FString(), MoveTemp(Finished));
	return true;
}
#endif

// ---- Server RPCs ----

void UCalyxProfileComponent::ServerOpen_Implementation(int32 Number)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (Busy())
	{
		return;
	}
	if (Phase == ECalProfileStep::Playing)
	{
		Feedback = TEXT("Sign out before switching slots.");
		ForceOwnerNetUpdate();
		return;
	}
	if (Phase != ECalProfileStep::Choose && Phase != ECalProfileStep::Create
		&& Phase != ECalProfileStep::Ready && Phase != ECalProfileStep::Failed)
	{
		return;
	}

	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub)
	{
		return;
	}

	FString SlotError;
	if (!Sub->IsSlotAvailable(Number, this, SlotError))
	{
		Feedback = SlotError;
		ForceOwnerNetUpdate();
		return;
	}

	FString StoreError;
	if (!Sub->GetStore(StoreError))
	{
		Phase = ECalProfileStep::Failed;
		Feedback = StoreError.IsEmpty() ? TEXT("Local profile storage is unavailable.") : StoreError;
		ForceOwnerNetUpdate();
		return;
	}

	// If switching from an already-open lobby session, confirm its DB close before releasing and opening the next slot.
	if (Slot >= MinProfileSlot && Slot <= MaxProfileSlot && Session.IsValid())
	{
		bPending = true;
		bSigningOut = true;
		bSignOutCheckpointConfirmed = false;
		Feedback.Reset();
		const uint64 Token = ++OpGeneration;
		const int32 OldSlot = Slot;
		const FGuid OldSession = Session;
		ForceOwnerNetUpdate();

		TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
		BeginConfirmedSessionClose(Token, OldSlot, OldSession,
			[WeakSelf, Number](bool bClosed, const FString& CloseError)
			{
				UCalyxProfileComponent* Self = WeakSelf.Get();
				if (!Self)
				{
					return;
				}
				Self->bSigningOut = false;
				Self->bSignOutCheckpointConfirmed = false;
				if (!bClosed)
				{
					Self->bPending = false;
					Self->Feedback = CloseError.IsEmpty()
						? TEXT("Could not close current profile slot. Please try again.")
						: FString::Printf(TEXT("Could not switch slots: %s"), *CloseError);
					Self->ForceOwnerNetUpdate();
					return;
				}

				Self->bPending = false;
				Self->BeginOpenSlot(Number);
			});
		return;
	}

	BeginOpenSlot(Number);
}

void UCalyxProfileComponent::BeginOpenSlot(int32 Number)
{
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub || !Sub->IsProfileModeEnabled() || Sub->IsShuttingDown())
	{
		return;
	}

	FString SlotError;
	if (!Sub->IsSlotAvailable(Number, this, SlotError))
	{
		Feedback = SlotError;
		ForceOwnerNetUpdate();
		return;
	}

	FString StoreError;
	FCalyxProfileStore* Store = Sub->GetStore(StoreError);
	if (!Store)
	{
		Phase = ECalProfileStep::Failed;
		Feedback = StoreError.IsEmpty() ? TEXT("Local profile storage is unavailable.") : StoreError;
		ForceOwnerNetUpdate();
		return;
	}

	FGuid NewSession;
	if (!Sub->TryAcquireSlot(Number, this, NewSession, SlotError))
	{
		Feedback = SlotError;
		ForceOwnerNetUpdate();
		return;
	}

	Slot = Number;
	Session = NewSession;
	State = FCalProgress();
	Outfit = FCalOutfit();
	Gathered.Reset();
	bPendingWeaponChange = false;
	ForgetJobWork();
	if (ACalyxCharacter* OwnerChar = GetOwnerCharacter(); IsValid(OwnerChar))
	{
		OwnerChar->Weapon = ECalyxWeapon::Spear;
	}
	ApplyConfirmedOutfit();
	Phase = ECalProfileStep::Loading;
	bPending = true;
	Feedback.Reset();
	const uint64 Token = ++OpGeneration;
	ForceOwnerNetUpdate();

	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	Store->Open(Number, NewSession,
		[WeakSelf, Token, Number, NewSession](FCalSaveResult Result)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || !Self->IsCallbackCurrent(Token, Number, NewSession))
			{
				return;
			}

			if (!Result.bOk)
			{
				Self->bPending = false;
				if (UCalyxProfileWorldSubsystem* LocalSub = Self->GetProfileSubsystem())
				{
					LocalSub->ReleaseSlot(Number, Self);
				}
				Self->Session.Invalidate();
				Self->Phase = ECalProfileStep::Failed;
				Self->Feedback = Result.Error.IsEmpty() ? TEXT("Could not open local profile.") : Result.Error;
				Self->ForceOwnerNetUpdate();
				return;
			}
			if (UCalyxProfileWorldSubsystem* LocalSub = Self->GetProfileSubsystem())
			{
				LocalSub->PublishWorldRelays(Result.WorldRelays, false);
				if (Result.Town) LocalSub->PublishTown(*Result.Town);
			}

			if (!Result.bExists)
			{
				Self->bPending = false;
				Self->State = FCalProgress();
				Self->Outfit = FCalOutfit();
				Self->ApplyConfirmedOutfit();
				Self->LastSafeCheckpoint = Self->MakeDefaultSafeCheckpoint();
				Self->CheckpointSequence = 0;
				Self->Phase = ECalProfileStep::Create;
				Self->Feedback.Reset();
				Self->ForceOwnerNetUpdate();
				return;
			}

			if (!CalyxGear::IsValid(Result.State))
			{
				// Close the newly opened DB session before releasing the slot so it is not left locked in SQLite.
				Self->BeginConfirmedSessionClose(Token, Number, NewSession,
					[WeakSelf, Number](bool bClosed, const FString& CloseError)
					{
						UCalyxProfileComponent* Inner = WeakSelf.Get();
						if (!Inner)
						{
							return;
						}
						Inner->bPending = false;
						if (bClosed)
						{
							Inner->Slot = Number;
						}
						Inner->Phase = ECalProfileStep::Failed;
						Inner->Feedback = bClosed
							? TEXT("Saved character data is invalid.")
							: FString::Printf(TEXT("Saved character data is invalid (%s)."), *CloseError);
						Inner->ForceOwnerNetUpdate();
					});
				return;
			}

			Self->bPending = false;
			Self->ApplyCommittedState(Result.State);
			Self->CheckpointSequence = FMath::Max<int64>(0, Result.Checkpoint.Sequence);
			Self->LastSafeCheckpoint = Self->SanitizeLoadedCheckpoint(Result.Checkpoint);
			Self->Phase = ECalProfileStep::Ready;
			Self->Feedback.Reset();
			Self->ForceOwnerNetUpdate();
		});
}

void UCalyxProfileComponent::ServerCreate_Implementation(const FString& Name, FCalLook Look)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Create)
	{
		return;
	}
	if (Slot < MinProfileSlot || Slot > MaxProfileSlot || !Session.IsValid())
	{
		Phase = ECalProfileStep::Choose;
		Feedback = TEXT("Select a local slot first.");
		ForceOwnerNetUpdate();
		return;
	}

	FString CleanName;
	FString NameKey;
	FString NameError;
	if (!CalyxGear::CheckName(Name, CleanName, NameKey, NameError))
	{
		Feedback = NameError.IsEmpty() ? TEXT("Enter a valid character name.") : NameError;
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsLookValid(Look))
	{
		Feedback = TEXT("Invalid appearance choice.");
		ForceOwnerNetUpdate();
		return;
	}

	const FCalProgress Starter = CalyxGear::Starter(CleanName, Look);
	if (!CalyxGear::IsValid(Starter))
	{
		Feedback = TEXT("Could not create starter character.");
		ForceOwnerNetUpdate();
		return;
	}

	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FString StoreError;
	FCalyxProfileStore* Store = Sub ? Sub->GetStore(StoreError) : nullptr;
	if (!Store || !Sub->OwnsSlot(Slot, this))
	{
		Feedback = StoreError.IsEmpty() ? TEXT("Local profile storage is unavailable.") : StoreError;
		ForceOwnerNetUpdate();
		return;
	}

	bPending = true;
	Feedback.Reset();
	const uint64 Token = ++OpGeneration;
	const int32 RequestSlot = Slot;
	const FGuid RequestSession = Session;
	ForceOwnerNetUpdate();

	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	Store->Create(RequestSlot, RequestSession, Starter,
		[WeakSelf, Token, RequestSlot, RequestSession](FCalSaveResult Result)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
			{
				return;
			}

			Self->bPending = false;
			if (!Result.bOk || !CalyxGear::IsValid(Result.State))
			{
				// Keep Phase == Create so the creator preserves the player's choices on name-taken or DB error.
				Self->Feedback = Result.Error.IsEmpty() ? TEXT("Could not create character.") : Result.Error;
				Self->ForceOwnerNetUpdate();
				return;
			}

			if (UCalyxProfileWorldSubsystem* LocalSub = Self->GetProfileSubsystem())
			{
				LocalSub->PublishWorldRelays(Result.WorldRelays, false);
			}
			Self->ApplyCommittedState(Result.State);
			Self->LastSafeCheckpoint = Self->MakeDefaultSafeCheckpoint();
			Self->CheckpointSequence = FMath::Max<int64>(0, Result.Checkpoint.Sequence);
			Self->Feedback.Reset();
			// Enters Playing if a validated safe Reach spot is clear; otherwise retains Ready with a retry notice.
			Self->BeginPlayingWorld();
		});
}

void UCalyxProfileComponent::ServerEnter_Implementation()
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Ready)
	{
		return;
	}
	if (Slot < MinProfileSlot || Slot > MaxProfileSlot || !Session.IsValid())
	{
		Phase = ECalProfileStep::Choose;
		Feedback = TEXT("Select a local slot first.");
		ForceOwnerNetUpdate();
		return;
	}
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub || !Sub->OwnsSlot(Slot, this))
	{
		Phase = ECalProfileStep::Choose;
		Feedback = TEXT("Slot lock expired. Choose a slot again.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsValid(State))
	{
		Phase = ECalProfileStep::Failed;
		Feedback = TEXT("Saved character data is invalid.");
		ForceOwnerNetUpdate();
		return;
	}

	BeginPlayingWorld();
}

void UCalyxProfileComponent::ServerStyle_Implementation(FCalLook Look)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (HoldForCredit([this, Look]() { ServerStyle_Implementation(Look); }))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Playing)
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated()))
	{
		Feedback = TEXT("Cannot change appearance while defeated.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsLookValid(Look))
	{
		Feedback = TEXT("Invalid appearance choice.");
		ForceOwnerNetUpdate();
		return;
	}
	if (Look == State.Look)
	{
		Feedback.Reset();
		ForceOwnerNetUpdate();
		return;
	}

	FCalLook HelmetToggleOnly = State.Look;
	HelmetToggleOnly.bHideHelmet = Look.bHideHelmet;
	const bool bOnlyHideHelmet = (Look == HelmetToggleOnly);
	if (!bOnlyHideHelmet)
	{
		if (!AtCamp())
		{
			Feedback = TEXT("Visit the camp workshop to change your appearance.");
			ForceOwnerNetUpdate();
			return;
		}
		if (IsInCombat())
		{
			Feedback = TEXT("Cannot change appearance during combat.");
			ForceOwnerNetUpdate();
			return;
		}
	}

	FCalProgress Candidate = State;
	Candidate.Look = Look;
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Invalid appearance update.");
		ForceOwnerNetUpdate();
		return;
	}

	CommitCandidate(Candidate, bOnlyHideHelmet ? TEXT("hide_helmet") : TEXT("style"), FString());
}

void UCalyxProfileComponent::ServerEquip_Implementation(FGuid Item, bool bWear)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (HoldForCredit([this, Item, bWear]() { ServerEquip_Implementation(Item, bWear); }))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Playing)
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated()))
	{
		Feedback = TEXT("Cannot change equipment while defeated.");
		ForceOwnerNetUpdate();
		return;
	}
	if (IsInCombat())
	{
		Feedback = TEXT("Cannot change equipment during combat.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!Item.IsValid())
	{
		Feedback = TEXT("Invalid item.");
		ForceOwnerNetUpdate();
		return;
	}

	if (const FCalItemRow* TargetRow = CalyxGear::Find(State, Item); TargetRow && CalyxGear::IsWeapon(TargetRow->Kind))
	{
		if (!bWear)
		{
			Feedback = TEXT("Keep two weapons equipped. Visit the Sunreach camp armory to change weapons.");
			ForceOwnerNetUpdate();
			return;
		}
		// A better spear can replace a spear anywhere.
		if (!AtCamp() && !CalyxGear::Wields(State, TargetRow->Kind))
		{
			Feedback = TEXT("Visit the Sunreach camp armory to change weapons.");
			ForceOwnerNetUpdate();
			return;
		}
	}

	FCalProgress Candidate = State;
	FString GearError;
	if (!CalyxGear::Equip(Candidate, Item, bWear, GearError))
	{
		Feedback = GearError.IsEmpty() ? TEXT("Cannot change that equipment.") : GearError;
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Equipment validation failed.");
		ForceOwnerNetUpdate();
		return;
	}

	const ECalyxWeapon OldPrimary = CalyxGear::WeaponAt(State, false);
	const ECalyxWeapon OldSecondary = CalyxGear::WeaponAt(State, true);
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, bWear ? TEXT("equip") : TEXT("unequip"), FString(),
		[WeakSelf, OldPrimary, OldSecondary](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!bCommitted || !Self)
			{
				return;
			}
			Self->SyncActiveWeaponAfterCommit(OldPrimary, OldSecondary);
		});
}

void UCalyxProfileComponent::ServerSetWeaponSlot_Implementation(ECalyxWeapon Weapon, bool bSecondary)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (HoldForCredit([this, Weapon, bSecondary]() { ServerSetWeaponSlot_Implementation(Weapon, bSecondary); }))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Playing)
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated()))
	{
		Feedback = TEXT("Cannot change weapons while defeated.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxRoster::Valid(Weapon))
	{
		Feedback = TEXT("Invalid weapon choice.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!AtCamp())
	{
		Feedback = TEXT("Visit the Sunreach camp armory to change weapons.");
		ForceOwnerNetUpdate();
		return;
	}
	if (IsInCombat())
	{
		Feedback = TEXT("Cannot change weapons during combat.");
		ForceOwnerNetUpdate();
		return;
	}
	if (CalyxGear::WeaponAt(State, bSecondary) == Weapon)
	{
		Feedback.Reset();
		ForceOwnerNetUpdate();
		return;
	}

	FCalProgress Candidate = State;
	FString GearError;
	if (!CalyxGear::SetWeapon(Candidate, Weapon, bSecondary, GearError))
	{
		Feedback = GearError.IsEmpty() ? TEXT("Cannot equip that weapon.") : GearError;
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Weapon armory validation failed.");
		ForceOwnerNetUpdate();
		return;
	}

	const ECalyxWeapon OldPrimary = CalyxGear::WeaponAt(State, false);
	const ECalyxWeapon OldSecondary = CalyxGear::WeaponAt(State, true);
	bPendingWeaponChange = true;
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, TEXT("armory"), FString(),
		[WeakSelf, OldPrimary, OldSecondary](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!bCommitted || !Self)
			{
				return;
			}
			Self->SyncActiveWeaponAfterCommit(OldPrimary, OldSecondary);
			const ACalyxCharacter* Char = Self->GetOwnerCharacter();
			const ECalyxWeapon ActiveWeapon = Char ? ResolveActiveWeapon(Char->Weapon, Self->State) : Self->Outfit.Primary;
			UE_LOG(LogCalyx, Display, TEXT("CalyxProfile: slot %d armory paired %s/%s (active=%s)"),
				Self->Slot, CalyxRoster::Label(Self->Outfit.Primary), CalyxRoster::Label(Self->Outfit.Secondary),
				CalyxRoster::Label(ActiveWeapon));
		});
}

void UCalyxProfileComponent::ServerSocket_Implementation(FGuid Host, FGuid Coil)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (HoldForCredit([this, Host, Coil]() { ServerSocket_Implementation(Host, Coil); }))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Playing)
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated()))
	{
		Feedback = TEXT("Cannot socket coils while defeated.");
		ForceOwnerNetUpdate();
		return;
	}
	if (IsInCombat())
	{
		Feedback = TEXT("Cannot socket coils during combat.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!Host.IsValid() || !Coil.IsValid())
	{
		Feedback = TEXT("Choose both an item and a coil.");
		ForceOwnerNetUpdate();
		return;
	}

	FCalProgress Candidate = State;
	FString GearError;
	if (!CalyxGear::Socket(Candidate, Host, Coil, GearError))
	{
		Feedback = GearError.IsEmpty() ? TEXT("Cannot socket that coil.") : GearError;
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Coil validation failed.");
		ForceOwnerNetUpdate();
		return;
	}

	CommitCandidate(Candidate, TEXT("socket"), FString());
}

void UCalyxProfileComponent::ServerUnsocket_Implementation(FGuid Host, int32 SocketIndex)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (HoldForCredit([this, Host, SocketIndex]() { ServerUnsocket_Implementation(Host, SocketIndex); }))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Playing)
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || (OwnerChar->Hunt && OwnerChar->Hunt->IsDefeated()))
	{
		Feedback = TEXT("Cannot remove coils while defeated.");
		ForceOwnerNetUpdate();
		return;
	}
	if (IsInCombat())
	{
		Feedback = TEXT("Cannot remove coils during combat.");
		ForceOwnerNetUpdate();
		return;
	}
	if (!Host.IsValid() || SocketIndex < 0)
	{
		Feedback = TEXT("Choose a valid socketed coil.");
		ForceOwnerNetUpdate();
		return;
	}

	FCalProgress Candidate = State;
	FString GearError;
	if (!CalyxGear::Unsocket(Candidate, Host, SocketIndex, GearError))
	{
		Feedback = GearError.IsEmpty() ? TEXT("Cannot remove that coil.") : GearError;
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Coil removal validation failed.");
		ForceOwnerNetUpdate();
		return;
	}

	CommitCandidate(Candidate, TEXT("unsocket"), FString());
}

void UCalyxProfileComponent::ServerUseSalve_Implementation()
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (HoldForCredit([this]() { ServerUseSalve_Implementation(); }))
	{
		return;
	}
	if (Busy() || Phase != ECalProfileStep::Playing)
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	UHuntPlayerComponent* Hunt = OwnerChar ? OwnerChar->Hunt.Get() : nullptr;
	if (!IsValid(OwnerChar) || !Hunt)
	{
		return;
	}
	// Never consume or lose a salve when defeated or already at full health.
	if (Hunt->IsDefeated() || Hunt->Hp <= 0)
	{
		Feedback = TEXT("Cannot use a salve while defeated.");
		ForceOwnerNetUpdate();
		return;
	}
	if (Hunt->Hp >= UHuntPlayerComponent::MaxHp)
	{
		Feedback = TEXT("Health is already full.");
		ForceOwnerNetUpdate();
		return;
	}

	FCalProgress Candidate = State;
	FString GearError;
	if (!CalyxGear::UseSalve(Candidate, GearError))
	{
		Feedback = GearError.IsEmpty() ? TEXT("No healing salve left.") : GearError;
		ForceOwnerNetUpdate();
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Salve validation failed.");
		ForceOwnerNetUpdate();
		return;
	}

	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, TEXT("use_salve"), FString(),
		[WeakSelf](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!bCommitted || !Self || !Self->Playing())
			{
				return;
			}
			ACalyxCharacter* Char = Self->GetOwnerCharacter();
			UHuntPlayerComponent* LocalHunt = Char ? Char->Hunt.Get() : nullptr;
			if (!IsValid(Char) || !LocalHunt || LocalHunt->IsDefeated() || LocalHunt->Hp <= 0)
			{
				return;
			}
			const ECalyxWeapon ActiveWeapon = ResolveActiveWeapon(Char->Weapon, Self->State);
			const FCalGearStats GearStats = Self->Stats(ActiveWeapon);
			const int32 HealAmount = CalyxGear::SalveAmount(GearStats);
			LocalHunt->Hp = FMath::Min(UHuntPlayerComponent::MaxHp, LocalHunt->Hp + HealAmount);
			Char->ForceNetUpdate();
		});
}

void UCalyxProfileComponent::ServerSignOut_Implementation()
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
	{
		return;
	}
	if (Phase == ECalProfileStep::Choose)
	{
		return;
	}
	if (HoldForCredit([this]() { ServerSignOut_Implementation(); }))
	{
		return;
	}
	// Reject UI sign-out while another async profile write or load is in flight.
	if (Busy())
	{
		return;
	}

	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return;
	}

	const bool bWasPlaying = (Phase == ECalProfileStep::Playing);
	if (bWasPlaying)
	{
		// Never allow leaving into/from the Foundry or while in combat.
		if (CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation()))
		{
			Feedback = TEXT("Return to Emerald Reach before signing out.");
			ForceOwnerNetUpdate();
			return;
		}
		if (IsInCombat())
		{
			Feedback = TEXT("Cannot sign out during combat.");
			ForceOwnerNetUpdate();
			return;
		}
		if (!JobCredit.IsEmpty())
		{
			// Job credit is still waiting to be saved. Leave once it is on disk, or stay and say so.
			SaveJobCredit([WeakSelf = TWeakObjectPtr<UCalyxProfileComponent>(this)](bool bSaved)
			{
				UCalyxProfileComponent* Self = WeakSelf.Get();
				if (!Self)
				{
					return;
				}
				if (bSaved)
				{
					Self->ServerSignOut_Implementation();
				}
				else
				{
					Self->Refuse(TEXT("Could not save your job progress. Please try signing out again."));
				}
			});
			if (!JobCredit.IsEmpty())
			{
				return;
			}
		}
	}

	// If no live DB session is held (e.g. after a failed Open), return directly to Choose.
	if (Slot < MinProfileSlot || Slot > MaxProfileSlot || !Session.IsValid())
	{
		if (UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem(); Sub && Slot >= MinProfileSlot && Slot <= MaxProfileSlot)
		{
			Sub->ReleaseSlot(Slot, this);
		}
		FinishSignOutToChoose();
		return;
	}

	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FString StoreError;
	FCalyxProfileStore* Store = Sub ? Sub->GetStore(StoreError) : nullptr;
	if (!Sub || !Store || !Sub->OwnsSlot(Slot, this))
	{
		Feedback = StoreError.IsEmpty()
			? TEXT("Could not save and sign out right now. Please try again.")
			: FString::Printf(TEXT("Sign-out failed: %s"), *StoreError);
		ForceOwnerNetUpdate();
		return;
	}

	// Retain slot ownership, Session, State, Outfit, and Phase until final checkpoint and close are confirmed.
	StopCheckpointTimer();
	bPending = true;
	bSigningOut = true;
	bSignOutCheckpointConfirmed = false;
	Feedback.Reset();
	const uint64 Token = ++OpGeneration;
	const int32 RequestSlot = Slot;
	const FGuid RequestSession = Session;

	if (bWasPlaying)
	{
		OwnerChar->SetSprinting(false);
		OwnerChar->SetAiming(false);
		OwnerChar->StopJumping();
		if (OwnerChar->Combat)
		{
			OwnerChar->Combat->CancelInput();
		}
	}
	ForceOwnerNetUpdate();

	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);

	auto RunConfirmedClose = [WeakSelf, Token, RequestSlot, RequestSession]()
	{
		UCalyxProfileComponent* Self = WeakSelf.Get();
		if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
		{
			return;
		}

		Self->BeginConfirmedSessionClose(Token, RequestSlot, RequestSession,
			[WeakSelf](bool bClosed, const FString& CloseError)
			{
				UCalyxProfileComponent* Inner = WeakSelf.Get();
				if (!Inner)
				{
					return;
				}
				Inner->bSigningOut = false;
				Inner->bSignOutCheckpointConfirmed = false;
				if (!bClosed)
				{
					Inner->bPending = false;
					if (Inner->Phase == ECalProfileStep::Playing)
					{
						Inner->StartCheckpointTimer();
					}
					Inner->Feedback = CloseError.IsEmpty()
						? TEXT("Could not close profile session. Please try again.")
						: FString::Printf(TEXT("Could not close session: %s"), *CloseError);
					Inner->ForceOwnerNetUpdate();
					return;
				}

				Inner->FinishSignOutToChoose();
			});
	};

	if (bWasPlaying)
	{
		const FCalCheckpoint FinalCp = BuildCheckpointForSave();
		PendingSignOutCheckpoint = FinalCp;
		const int64 SentSequence = FinalCp.Sequence;
		Store->Checkpoint(RequestSlot, RequestSession, FinalCp,
			[WeakSelf, Token, RequestSlot, RequestSession, SentSequence, RunConfirmedClose = MoveTemp(RunConfirmedClose)](FCalSaveResult CpResult)
			{
				UCalyxProfileComponent* Self = WeakSelf.Get();
				if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
				{
					return;
				}

				if (!CpResult.bOk)
				{
					// If an equal or newer checkpoint is already saved, never overwrite it; proceed directly to Close.
					if (CpResult.bExists && CpResult.Checkpoint.Sequence >= SentSequence)
					{
						Self->CheckpointSequence = FMath::Max(Self->CheckpointSequence, CpResult.Checkpoint.Sequence);
						Self->bSignOutCheckpointConfirmed = true;
						RunConfirmedClose();
						return;
					}
					// If the DB session already expired/revoked, finalize local sign-out cleanly.
					if (IsSessionAlreadyClosedError(CpResult.Error))
					{
						if (UCalyxProfileWorldSubsystem* LocalSub = Self->GetProfileSubsystem())
						{
							LocalSub->ReleaseSlot(RequestSlot, Self);
						}
						Self->Session.Invalidate();
						++Self->OpGeneration;
						Self->FinishSignOutToChoose();
						return;
					}

					Self->bPending = false;
					Self->bSigningOut = false;
					Self->bSignOutCheckpointConfirmed = false;
					if (Self->Phase == ECalProfileStep::Playing)
					{
						Self->StartCheckpointTimer();
					}
					Self->Feedback = CpResult.Error.IsEmpty()
						? TEXT("Could not save checkpoint before signing out. Please try again.")
						: FString::Printf(TEXT("Could not save before sign-out: %s"), *CpResult.Error);
					Self->ForceOwnerNetUpdate();
					return;
				}

				Self->bSignOutCheckpointConfirmed = true;
				RunConfirmedClose();
			});
		return;
	}

	RunConfirmedClose();
}

void UCalyxProfileComponent::BeginConfirmedSessionClose(
	uint64 Token,
	int32 RequestSlot,
	const FGuid& RequestSession,
	TFunction<void(bool, const FString&)> OnClosed)
{
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FString StoreError;
	FCalyxProfileStore* Store = Sub ? Sub->GetStore(StoreError) : nullptr;
	if (!Sub || !Store || !Sub->OwnsSlot(RequestSlot, this))
	{
		if (OnClosed)
		{
			OnClosed(false, StoreError.IsEmpty() ? TEXT("Profile storage is unavailable.") : StoreError);
		}
		return;
	}

	TSharedPtr<TFunction<void(bool, const FString&)>> CallbackBox;
	if (OnClosed) CallbackBox = MakeShared<TFunction<void(bool, const FString&)>>(MoveTemp(OnClosed));
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);

	Store->Close(RequestSlot, RequestSession,
		[WeakSelf, Token, RequestSlot, RequestSession, CallbackBox](FCalSaveResult CloseResult)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
			{
				return;
			}

			if (!CloseResult.bOk && !IsSessionAlreadyClosedError(CloseResult.Error))
			{
				if (CallbackBox && *CallbackBox)
				{
					(*CallbackBox)(false, CloseResult.Error);
				}
				return;
			}

			if (UCalyxProfileWorldSubsystem* LocalSub = Self->GetProfileSubsystem())
			{
				LocalSub->ReleaseSlot(RequestSlot, Self);
			}
			Self->Session.Invalidate();
			++Self->OpGeneration;

			if (CallbackBox && *CallbackBox)
			{
				(*CallbackBox)(true, FString());
			}
		});
}

void UCalyxProfileComponent::FinishSignOutToChoose()
{
	StopCheckpointTimer();
	ForgetJobWork();
	bSigningOut = false;
	bSignOutCheckpointConfirmed = false;
	bPending = false;
	bPendingWeaponChange = false;
	Session.Invalidate();

	Phase = ECalProfileStep::Choose;
	Slot = 0;
	State = FCalProgress();
	Outfit = FCalOutfit();
	Gathered.Reset();
	Feedback.Reset();
	CheckpointSequence = 0;
	LastSafeCheckpoint = MakeDefaultSafeCheckpoint();
	PendingSignOutCheckpoint = LastSafeCheckpoint;

	if (ACalyxCharacter* OwnerChar = GetOwnerCharacter(); IsValid(OwnerChar))
	{
		if (OwnerChar->Hunt)
		{
			if (OwnerChar->Support) OwnerChar->Support->ResetState();
			OwnerChar->Hunt->ServerCancelRescue(TEXT("signout"));
			OwnerChar->Hunt->Salvage = 0;
			// Phase is now Choose and Slot is 0, so ServerRefreshRights clears slot-specific rights cleanly.
			OwnerChar->Hunt->ServerRefreshRights();
		}
		if (OwnerChar->Combat)
		{
			OwnerChar->Combat->ServerResetCombat();
		}
		OwnerChar->Weapon = ECalyxWeapon::Spear;
		if (ACalyxPlayerState* PS = OwnerChar->GetPlayerState<ACalyxPlayerState>())
		{
			PS->ServerSetProfileName(FString());
		}

		const bool bNeedSafeReachMove = CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation());
		LockPawnForLobby(bNeedSafeReachMove);
		if (bNeedSafeReachMove)
		{
			MaybeResetEmptyFoundryBoss(OwnerChar);
		}
	}

	ApplyConfirmedOutfit();
	ForceOwnerNetUpdate();
}

// ---- Jobs ----

void UCalyxProfileComponent::ServerJob_Implementation(ECalJobVerb Verb, ECalJobSite Site, int32 Id, int32 SeenRun)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing())
	{
		return;
	}
	if (HoldForCredit([this, Verb, Site, Id, SeenRun]() { ServerJob_Implementation(Verb, Site, Id, SeenRun); }))
	{
		return;
	}
	if (Busy())
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!OwnerChar->CanAct())
	{
		Refuse(TEXT("You can't do that while defeated."));
		return;
	}
	if (Verb == ECalJobVerb::Travel)
	{
		Travel(Site);
		return;
	}
	const TCHAR* Action = JobAction(Verb);
	if (!Action)
	{
		return;
	}

	// Pin, unpin and abandon work from the journal anywhere. The rest happen face to face.
	if (Verb == ECalJobVerb::Accept || Verb == ECalJobVerb::TurnIn || Verb == ECalJobVerb::Use)
	{
		if (Verb == ECalJobVerb::Use && Site != ECalJobSite::Cart && Site != ECalJobSite::Relay
			&& Site != ECalJobSite::LostCart && Site != ECalJobSite::WestDepot)
		{
			return;
		}
		if (!CalyxJobWorld::CanUse(*OwnerChar, Site))
		{
			Refuse(TEXT("Move closer."));
			return;
		}
		if (IsInCombat())
		{
			Refuse(TEXT("Finish the fight first."));
			return;
		}
	}

	// Credit earned before this press counts before it, in the same transaction.
	FCalProgress Candidate = State;
	const int32 Credits = JobCredit.Num();
	AddWaitingCredit(Candidate);
	if (!CalyxJobs::Act(Candidate, Verb, Site, Id, SeenRun, Error))
	{
		Refuse(Error.IsEmpty() ? TEXT("That job has changed. Check your journal.") : Error);
		return;
	}
	if (Candidate == State)
	{
		Refuse(FString());
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Refuse(TEXT("Could not update that job."));
		return;
	}

	// One receipt per character, job and run. Even a turn-in whose reply was lost can only pay once.
	const FString Receipt = Verb == ECalJobVerb::TurnIn ? FString::Printf(TEXT("job:%d:%d"), Id, SeenRun) : FString();
	TArray<FCalGain> Pays;
	if (const FCalJobDef* Def = Verb == ECalJobVerb::TurnIn ? CalyxJobs::Find(Id) : nullptr; Def && Def->RewardXP > 0)
	{
		Pays.Add(CalyxExperience::Job(*Def, CalyxGear::Level(State.XP)));
	}
	if (Candidate.Journal.Discovered & ~State.Journal.Discovered & CalyxJobs::FordRelay)
	{
		Pays.Add(CalyxExperience::Relay());
	}
	const FString Clue = Verb == ECalJobVerb::Use ? CalyxJobs::Clue(State.Journal, Candidate.Journal) : FString();
	if (Clue.IsEmpty())
	{
		CommitCandidate(Candidate, Action, Receipt, {}, Credits, FString(), FCalTownGift(), Pays);
		return;
	}
	// Show what was found only once it is on disk.
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, Action, Receipt,
		[WeakSelf, Clue, RequestSlot = Slot, RequestSession = Session](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (bCommitted && Self && Self->Slot == RequestSlot && Self->Session == RequestSession)
			{
				Self->Feedback = Clue;
			}
		}, Credits, FString(), FCalTownGift(), Pays);
}

void UCalyxProfileComponent::ServerJobEvent(ECalJobEvent Event, FName Target, int32 Count)
{
	if (!HasOwnerAuthority() || !Playing() || !Session.IsValid() || Target.IsNone() || Count <= 0)
	{
		return;
	}
	if (JobCredit.Num() >= MaxWaitingCredit)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxProfile: slot %d has too much unsaved job credit, dropping %s"), Slot, *Target.ToString());
		return;
	}
	JobCredit.Add({ Event, Target, Count });
	// After a failed save the retry timer carries it, so a busy disk is not asked again for every kill.
	if (CreditRetries == 0)
	{
		SaveJobCredit();
	}
}

void UCalyxProfileComponent::ServerGain(FCalGain Gain)
{
	if (!HasOwnerAuthority() || !Playing() || !Session.IsValid() || Gain.Amount <= 0)
	{
		return;
	}
	// Nothing left to earn, so a kill has no need to write to the disk.
	if (State.XP >= CalyxGear::LevelXP(CalyxGear::MaxLevel))
	{
		return;
	}
	if (Gains.Num() >= MaxWaitingCredit)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxProfile: slot %d has too much unsaved experience, dropping %s"), Slot, *Gain.Source);
		return;
	}
	if (Gain.Key.IsEmpty())
	{
		Gain.Key = TEXT("once:") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}
	Gain.Again = 0;
	Gains.Add(MoveTemp(Gain));
	if (CreditRetries == 0)
	{
		SaveJobCredit();
	}
}

void UCalyxProfileComponent::ClientGained_Implementation(const TArray<FCalGainNote>& Notes)
{
	constexpr int32 MaxShown = 8;
	const UWorld* World = GetWorld();
	for (const FCalGainNote& Note : Notes)
	{
		GainsShown.Add({ Note, World ? World->GetTimeSeconds() : 0.0 });
	}
	if (GainsShown.Num() > MaxShown)
	{
		GainsShown.RemoveAt(0, GainsShown.Num() - MaxShown);
	}
}

void UCalyxProfileComponent::LookForLandmarks()
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!Playing() || !IsValid(OwnerChar) || !OwnerChar->CanAct() || CalyxRescue::IsInFoundry(OwnerChar->GetActorLocation()))
	{
		return;
	}
	const FVector2D Here(OwnerChar->GetActorLocation());
	const TConstArrayView<CalyxExperience::FLandmark> All = CalyxExperience::Landmarks();
	for (int32 Index = 0; Index < All.Num(); ++Index)
	{
		if (LandmarksSeen & (1u << Index) || FVector2D::DistSquared(Here, All[Index].Place) > FMath::Square(All[Index].RadiusCm))
		{
			continue;
		}
		LandmarksSeen |= 1u << Index;
		ServerGain(CalyxExperience::Landmark(All[Index]));
	}
}

bool UCalyxProfileComponent::AddWaitingCredit(FCalProgress& Progress, int32 First) const
{
	bool bChanged = false;
	for (int32 Index = First; Index < JobCredit.Num(); ++Index)
	{
		const FJobCredit& Credit = JobCredit[Index];
		bChanged |= CalyxJobs::Advance(Progress, Credit.Event, Credit.Target, Credit.Count);
	}
	return bChanged;
}

void UCalyxProfileComponent::SaveJobCredit(TFunction<void(bool)> OnResolved)
{
	if (!HasWaitingCredit() || !Playing() || Busy())
	{
		return;
	}
	FCalProgress Candidate = State;
	const bool bJobs = AddWaitingCredit(Candidate);
	if (!bJobs && Gains.IsEmpty())
	{
		// No active job wanted any of it.
		JobCredit.Reset();
		CreditRetries = 0;
		return;
	}
	bSavingCredit = true;
	CommitCandidate(Candidate, bJobs ? TEXT("job_progress") : TEXT("experience"), FString(), MoveTemp(OnResolved), JobCredit.Num());
}

void UCalyxProfileComponent::SaveJobCreditBeforeClose()
{
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FCalyxProfileStore* Store = Sub ? Sub->Store.Get() : nullptr;
	if (!Store || !HasWaitingCredit() || !Playing() || !Session.IsValid())
	{
		return;
	}
	// The store works in order. Build on the running save: if that one fails, this one is refused and nothing is invented.
	FCalProgress Last = Writing.Get(State);
	const bool bJobs = AddWaitingCredit(Last, Writing ? WritingCredits : 0);
	// Experience already in the running save may ride along again. Its receipt keeps it from paying twice, and covers a replayed press.
	if (bJobs || !Gains.IsEmpty())
	{
		Store->Commit(Slot, Session, Last, bJobs ? TEXT("job_progress") : TEXT("experience"), FString(), {}, FString(), FCalTownGift(), Gains);
	}
}

bool UCalyxProfileComponent::HoldForCredit(TUniqueFunction<void()> Action)
{
	if (!bSavingCredit || Held)
	{
		return false;
	}
	Held = MoveTemp(Action);
	return true;
}

void UCalyxProfileComponent::ContinueAfterSave(bool bSaved)
{
	TUniqueFunction<void()> Next = MoveTemp(Held);
	Held.Reset();
	if (Next)
	{
		Next();
	}
	if (!HasWaitingCredit() || !Playing() || Busy())
	{
		return;
	}
	if (bSaved)
	{
		SaveJobCredit();
		return;
	}
	if (UWorld* World = GetWorld(); World && !World->bIsTearingDown)
	{
		const float Delay = FMath::Min(30.f, float(1 << FMath::Min(CreditRetries, 5)));
		++CreditRetries;
		World->GetTimerManager().SetTimer(CreditRetryTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { SaveJobCredit(); }), Delay, false);
	}
}

void UCalyxProfileComponent::ForgetJobWork()
{
	JobCredit.Reset();
	Gains.Reset();
	LandmarksSeen = 0;
	Held.Reset();
	Writing.Reset();
	bSavingCredit = false;
	CreditRetries = 0;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CreditRetryTimer);
	}
}

void UCalyxProfileComponent::Refuse(const FString& Why)
{
	Feedback = Why;
	ForceOwnerNetUpdate();
}

// ---- Gathering and the forge ----

bool UCalyxProfileComponent::SawCurrentProgress(int32 SeenRevision) const
{
	return AcceptsPress(SeenRevision, SettledRevision, State.Revision);
}

// Copies what is still regrowing for this slot to its owner.
void UCalyxProfileComponent::ShowGathered()
{
	Gathered.Reset();
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	TMap<int32, double>* Resting = Sub ? Sub->Regrowth.Find(Slot) : nullptr;
	if (!Resting || !IsValid(OwnerChar) || !OwnerChar->Hunt)
	{
		return;
	}
	const double Now = OwnerChar->Hunt->GetClockTime();
	for (auto It = Resting->CreateIterator(); It; ++It)
	{
		if (It.Value() <= Now)
		{
			It.RemoveCurrent();
			continue;
		}
		FCalGatherRest& Rest = Gathered.AddDefaulted_GetRef();
		Rest.NodeId = It.Key();
		Rest.ReadyAt = It.Value();
	}
}

// After the save: match the hunt's public salvage count and say what was really gained.
void UCalyxProfileComponent::FinishFieldWork(const FCalProgress& Before, const FString& Made)
{
	const int32 Salvage = State.Salvage - Before.Salvage;
	if (ACalyxCharacter* OwnerChar = GetOwnerCharacter(); IsValid(OwnerChar) && OwnerChar->Hunt)
	{
		UHuntPlayerComponent* Hunt = OwnerChar->Hunt;
		Hunt->Salvage = State.Salvage;
		// Remote owners do this when the count arrives.
		if (Salvage > 0 && !IsNetMode(NM_DedicatedServer))
		{
			Hunt->LastSalvageGain = Salvage;
			Hunt->LastSalvageTime = GetWorld()->GetTimeSeconds();
		}
		OwnerChar->ForceNetUpdate();
	}

	FString Text = Made;
	if (Text.IsEmpty())
	{
		const int32 Leaves = CalyxCraft::LeafCount(State) - CalyxCraft::LeafCount(Before);
		Text = Leaves > 0 ? FString::Printf(TEXT("+%d Sunleaf"), Leaves) : FString::Printf(TEXT("+%d salvage"), FMath::Max(0, Salvage));
	}
	AddSkillNews(Text, TEXT("Salvaging"), Before.SalvagingXP, State.SalvagingXP);
	AddSkillNews(Text, TEXT("Foraging"), Before.ForagingXP, State.ForagingXP);
	AddSkillNews(Text, TEXT("Forging"), Before.ForgingXP, State.ForgingXP);
	AddSkillNews(Text, TEXT("Brewing"), Before.BrewingXP, State.BrewingXP);
	Feedback = Text;
}

void UCalyxProfileComponent::ServerGather_Implementation(int32 NodeId, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing())
	{
		return;
	}
	if (HoldForCredit([this, NodeId, SeenRevision]() { ServerGather_Implementation(NodeId, SeenRevision); }))
	{
		return;
	}
	if (Busy() || !SawCurrentProgress(SeenRevision))
	{
		return;
	}
	const FCalGatherSpot* Spot = SunreachGather::Find(NodeId);
	if (!Spot)
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!OwnerChar->CanAct())
	{
		Refuse(TEXT("You can't do that while defeated."));
		return;
	}
	if (!SunreachGather::CanUse(*OwnerChar, NodeId))
	{
		Refuse(TEXT("Move closer."));
		return;
	}
	if (IsInCombat())
	{
		Refuse(TEXT("Finish the fight first."));
		return;
	}

	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	const double Now = OwnerChar->Hunt->GetClockTime();
	if (const TMap<int32, double>* Resting = Sub->Regrowth.Find(Slot))
	{
		const double Left = Resting->FindRef(NodeId) - Now;
		if (Left > RegrowthSec - RepeatPressSec)
		{
			return; // the same press again, so keep the good news on screen
		}
		if (Left > RegrowthLatencySec)
		{
			Refuse(FString::Printf(TEXT("%s in %d s."), Spot->bLeaf ? TEXT("Grows back") : TEXT("More scrap"), FMath::CeilToInt32(Left)));
			return;
		}
	}

	FCalProgress Candidate = State;
	const int32 Credits = JobCredit.Num();
	AddWaitingCredit(Candidate);
	if (!CalyxCraft::Gather(Candidate, Spot->bLeaf, Error))
	{
		Refuse(Error.IsEmpty() ? TEXT("You can't carry any more.") : Error);
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Refuse(TEXT("Could not gather that."));
		return;
	}

	// Taken from the moment the save starts. If the player drops out before the answer, it stays taken.
	Sub->Regrowth.FindOrAdd(Slot).Add(NodeId, Now + RegrowthSec);
	const FString Receipt = FString::Printf(TEXT("gather:%d:%d"), NodeId, State.Revision);
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, TEXT("gather"), Receipt,
		[WeakSelf, NodeId, Before = State, RequestSlot = Slot, RequestSession = Session](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || Self->Slot != RequestSlot || Self->Session != RequestSession)
			{
				return;
			}
			if (bCommitted)
			{
				Self->ShowGathered();
				Self->FinishFieldWork(Before, FString());
				return;
			}
			if (UCalyxProfileWorldSubsystem* World = Self->GetProfileSubsystem())
			{
				if (TMap<int32, double>* Resting = World->Regrowth.Find(RequestSlot))
				{
					Resting->Remove(NodeId);
				}
			}
		}, Credits, FString(), FCalTownGift(), { CalyxExperience::Gather(Spot->bLeaf) });
}

void UCalyxProfileComponent::ServerCraft_Implementation(int32 RecipeId, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing())
	{
		return;
	}
	if (HoldForCredit([this, RecipeId, SeenRevision]() { ServerCraft_Implementation(RecipeId, SeenRevision); }))
	{
		return;
	}
	if (Busy() || !SawCurrentProgress(SeenRevision))
	{
		return;
	}
	const FCalRecipe* Recipe = CalyxCraft::Find(RecipeId);
	if (!Recipe)
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!OwnerChar->CanAct())
	{
		Refuse(TEXT("You can't do that while defeated."));
		return;
	}
	if (!AtForge())
	{
		Refuse(TEXT("Go to Nell's forge to make that."));
		return;
	}
	if (IsInCombat())
	{
		Refuse(TEXT("Finish the fight first."));
		return;
	}

	FCalProgress Candidate = State;
	const int32 Credits = JobCredit.Num();
	AddWaitingCredit(Candidate);
	// The server's own copy of the tally, which no client can change.
	if (!CalyxCraft::Make(Candidate, RecipeId, Error, GetProfileSubsystem()->Town))
	{
		Refuse(Error.IsEmpty() ? TEXT("You can't make that right now.") : Error);
		return;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Refuse(TEXT("Could not make that."));
		return;
	}

	// Revisions only go up, so this names one craft. Trying again after a lost answer can neither charge nor pay twice.
	const FString Receipt = FString::Printf(TEXT("craft:%d:%d"), RecipeId, State.Revision);
	const FString Made = FString::Printf(TEXT("Made %s"), CalyxCraft::Name(*Recipe));
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, TEXT("craft"), Receipt,
		[WeakSelf, Made, Before = State, RequestSession = Session](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (bCommitted && Self && Self->Session == RequestSession)
			{
				Self->FinishFieldWork(Before, Made);
			}
		}, Credits, FString(), FCalTownGift(), { CalyxExperience::Recipe(RecipeId) });
}

// ---- The town board ----

bool UCalyxProfileComponent::AtTownBoard() const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	return OwnerChar && CalyxJobWorld::CanUse(*OwnerChar, ECalJobSite::TownBoard);
}

void UCalyxProfileComponent::ServerGive_Implementation(int32 Project, ECalTownSupply Supply, int32 Want, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, Project, Supply, Want, SeenRevision]() { ServerGive_Implementation(Project, Supply, Want, SeenRevision); }))
	{
		return;
	}
	if (Busy() || !SawCurrentProgress(SeenRevision) || Want <= 0)
	{
		return;
	}
	if (!GetOwnerCharacter()->CanAct())
	{
		Refuse(TEXT("You can't do that while defeated."));
		return;
	}
	if (!AtTownBoard())
	{
		Refuse(TEXT("Go to the town board to give."));
		return;
	}
	if (IsInCombat())
	{
		Refuse(TEXT("Finish the fight first."));
		return;
	}
	const FCalTown& Now = GetProfileSubsystem()->Town;
	if (CalyxTown::IsDone(Now, Project))
	{
		Refuse(TEXT("That is already paid for."));
		return;
	}

	FCalProgress Candidate = State;
	const int32 Credits = JobCredit.Num();
	AddWaitingCredit(Candidate);
	// Worked out here. The store checks it against the saved tally once more, in case somebody else's gift is ahead of this one.
	const int32 Amount = CalyxTown::Offer(Candidate, Now, Project, Supply, Want);
	if (Amount <= 0)
	{
		Refuse(CalyxTown::Find(Project) && CalyxTown::Left(Now, Project).Of(Supply) <= 0
			? FString::Printf(TEXT("The board has all the %s it needs."), CalyxTown::SupplyName(Supply))
			: FString::Printf(TEXT("You have no %s to give."), CalyxTown::SupplyName(Supply)));
		return;
	}
	if (!CalyxTown::Take(Candidate, Supply, Amount, Error) || !CalyxGear::IsValid(Candidate))
	{
		Refuse(Error.IsEmpty() ? TEXT("You can't give that right now.") : Error);
		return;
	}
	FCalTownGift Gift;
	Gift.Project = Project;
	Gift.Sum.Of(Supply) = Amount;
	// Revisions only go up, so this names one gift. A repeated answer can neither charge nor count twice.
	const FString Receipt = FString::Printf(TEXT("town_give:%d:%d"), Project, State.Revision);
	const FString Done = FString::Printf(TEXT("You gave %d %s."), Amount, CalyxTown::SupplyName(Supply));
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, TEXT("town_give"), Receipt,
		[WeakSelf, Done, Before = State, RequestSession = Session](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (bCommitted && Self && Self->Session == RequestSession)
			{
				Self->FinishFieldWork(Before, Done);
			}
		}, Credits, FString(), Gift);
}

void UCalyxProfileComponent::SetTown(const FCalTown& Now)
{
	const FCalTown Old = MoveTemp(TownState);
	TownState = Now;
	ForceOwnerNetUpdate();
	ShowTown(Old);
}

void UCalyxProfileComponent::OnRep_Town(const FCalTown& Old)
{
	ShowTown(HasBegunPlay() ? Old : FCalTown());
}

/** Lights the lane. Somebody who saw it dark watches it happen; for anybody arriving later it is simply lit. */
void UCalyxProfileComponent::ShowTown(const FCalTown& Old) const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (IsNetMode(NM_DedicatedServer) || !OwnerChar || !CalyxTown::IsDone(TownState, CalyxTown::Lanterns))
	{
		return;
	}
	const bool bWatched = Old.bKnown && !CalyxTown::IsDone(Old, CalyxTown::Lanterns);
	for (TActorIterator<ACalyxClearing> It(GetWorld()); It; ++It)
	{
		SetLaneLit(*It, bWatched);
	}
}

bool UCalyxProfileComponent::TownBuiltIn(const UWorld* World, int32 Project)
{
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (It->Profile && CalyxTown::IsDone(It->Profile->TownState, Project))
		{
			return true;
		}
	}
	return false;
}

// ---- Scrapping, tempering, retuning and Nell's shelf ----

// The store looks for "buy" receipts under this name to know what Nell has already sold.
FString UCalyxProfileComponent::SmithReceipt(const TCHAR* Action, const FGuid& Item, int32 Revision)
{
	return SmithReceipt(Action, Item.ToString(EGuidFormats::DigitsWithHyphensLower), Revision);
}

FString UCalyxProfileComponent::SmithReceipt(const TCHAR* Action, const FString& What, int32 Revision)
{
	return FString::Printf(TEXT("%s:%s:%d"), Action, *What, Revision);
}

// What names the item or order the work is about, in the receipt. Work that pays a little experience says for which item. An unset
// id there means whatever new piece came out of it.
void UCalyxProfileComponent::SmithWork(const TCHAR* Action, const FString& What, int32 SeenRevision, bool bNeedsForge,
	TFunctionRef<bool(FCalProgress&, FString&, FString&)> Work, TOptional<FGuid> PaysFor)
{
	if (Busy() || !SawCurrentProgress(SeenRevision))
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!OwnerChar->CanAct())
	{
		Refuse(TEXT("You can't do that while defeated."));
		return;
	}
	if (bNeedsForge && !AtForge())
	{
		Refuse(TEXT("Go to Nell's forge to do that."));
		return;
	}
	if (IsInCombat())
	{
		Refuse(TEXT("Finish the fight first."));
		return;
	}

	FCalProgress Candidate = State;
	const int32 Credits = JobCredit.Num();
	AddWaitingCredit(Candidate);
	FString Error, Done;
	if (!Work(Candidate, Error, Done) || !CalyxGear::IsValid(Candidate))
	{
		Refuse(Error.IsEmpty() ? TEXT("You can't do that right now.") : Error);
		return;
	}
	TArray<FCalGain> Pays;
	if (PaysFor)
	{
		const FCalItemRow* Row = PaysFor->IsValid() ? CalyxGear::Find(Candidate, *PaysFor)
			: Candidate.Items.FindByPredicate([this](const FCalItemRow& Each) { return !CalyxGear::Find(State, Each.Id); });
		if (Row)
		{
			Pays.Add(CalyxExperience::Smith(Action, CalyxGear::ItemLevel(*Row)));
		}
	}
	const FString Receipt = SmithReceipt(Action, What, State.Revision);
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, Action, Receipt,
		[WeakSelf, Done, Before = State, RequestSession = Session](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (bCommitted && Self && Self->Session == RequestSession)
			{
				Self->FinishFieldWork(Before, Done);
			}
		}, Credits, FString(), FCalTownGift(), Pays);
}

void UCalyxProfileComponent::ServerScrap_Implementation(FGuid Item, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, Item, SeenRevision]() { ServerScrap_Implementation(Item, SeenRevision); }))
	{
		return;
	}
	SmithWork(TEXT("scrap"), Item.ToString(EGuidFormats::DigitsWithHyphensLower), SeenRevision, false, [&Item](FCalProgress& Next, FString& Why, FString& Done)
	{
		const FCalItemRow* Row = CalyxGear::Find(Next, Item);
		if (Row)
		{
			const CalyxGear::FPrice Value = CalyxGear::ScrapValue(*Row);
			Done = Value.Shards + Value.Salvage > 0
				? FString::Printf(TEXT("Scrapped %s, +%d shards, +%d salvage"), *CalyxGear::Title(*Row), Value.Shards, Value.Salvage)
				: FString::Printf(TEXT("Scrapped %s. Plain pieces give nothing back."), *CalyxGear::Title(*Row));
		}
		return CalyxGear::Scrap(Next, Item, Why);
	});
}

void UCalyxProfileComponent::ServerTemper_Implementation(FGuid Item, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, Item, SeenRevision]() { ServerTemper_Implementation(Item, SeenRevision); }))
	{
		return;
	}
	SmithWork(TEXT("temper"), Item.ToString(EGuidFormats::DigitsWithHyphensLower), SeenRevision, true, [&Item](FCalProgress& Next, FString& Why, FString& Done)
	{
		if (!CalyxGear::Temper(Next, Item, Why))
		{
			return false;
		}
		const FCalItemRow& Row = *CalyxGear::Find(Next, Item);
		Done = FString::Printf(TEXT("%s is now item level %d"), *CalyxGear::Title(Row), CalyxGear::ItemLevel(Row));
		return true;
	}, Item);
}

void UCalyxProfileComponent::ServerRetune_Implementation(FGuid Item, ECalAffix Hold, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, Item, Hold, SeenRevision]() { ServerRetune_Implementation(Item, Hold, SeenRevision); }))
	{
		return;
	}
	SmithWork(TEXT("retune"), Item.ToString(EGuidFormats::DigitsWithHyphensLower), SeenRevision, true, [&Item, Hold](FCalProgress& Next, FString& Why, FString& Done)
	{
		if (!CalyxGear::Retune(Next, Item, FMath::Rand32(), Why, Hold))
		{
			return false;
		}
		Done = FString::Printf(TEXT("New bonus stats for %s. Choose which to keep"), *CalyxGear::Title(*CalyxGear::Find(Next, Item)));
		return true;
	}, Item);
}

void UCalyxProfileComponent::ServerRetuneChoice_Implementation(FGuid Item, bool bNew, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, Item, bNew, SeenRevision]() { ServerRetuneChoice_Implementation(Item, bNew, SeenRevision); }))
	{
		return;
	}
	SmithWork(TEXT("retune_choice"), Item.ToString(EGuidFormats::DigitsWithHyphensLower), SeenRevision, false, [&Item, bNew](FCalProgress& Next, FString& Why, FString& Done)
	{
		if (!CalyxGear::Choose(Next, Item, bNew, Why))
		{
			return false;
		}
		Done = FString::Printf(TEXT("%s keeps its %s bonus stats"), *CalyxGear::Title(*CalyxGear::Find(Next, Item)), bNew ? TEXT("new") : TEXT("old"));
		return true;
	});
}

void UCalyxProfileComponent::ServerBuy_Implementation(int32 ShelfIndex, FGuid Expected, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, ShelfIndex, Expected, SeenRevision]() { ServerBuy_Implementation(ShelfIndex, Expected, SeenRevision); }))
	{
		return;
	}
	SmithWork(TEXT("buy"), Expected.ToString(EGuidFormats::DigitsWithHyphensLower), SeenRevision, true, [&Expected, ShelfIndex](FCalProgress& Next, FString& Why, FString& Done)
	{
		if (!CalyxGear::Buy(Next, ShelfIndex, Expected, Why))
		{
			return false;
		}
		Done = FString::Printf(TEXT("Bought %s"), *CalyxGear::Title(*CalyxGear::Find(Next, Expected)));
		return true;
	});
}

void UCalyxProfileComponent::ServerCommission_Implementation(int32 Order, ECalItem Kind, int32 SeenRevision)
{
	FString Error;
	if (!ValidateServerRpc(Error) || !Playing()
		|| HoldForCredit([this, Order, Kind, SeenRevision]() { ServerCommission_Implementation(Order, Kind, SeenRevision); }))
	{
		return;
	}
	SmithWork(TEXT("commission"), FString::FromInt(Order), SeenRevision, true, [Order, Kind](FCalProgress& Next, FString& Why, FString& Done)
	{
		FGuid Made;
		if (!CalyxCommission::Make(Next, Order, Kind, FMath::Rand32(), Made, Why))
		{
			return false;
		}
		const FCalItemRow& Row = *CalyxGear::Find(Next, Made);
		Done = FString::Printf(TEXT("Nell made you %s, %s"), *CalyxGear::Title(Row), CalyxGear::QualityName(CalyxGear::Quality(Row)));
		return true;
	}, FGuid());
}

// ---- Travel ----

bool UCalyxProfileComponent::IsHunted() const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	for (TActorIterator<AScrapHound> It(GetWorld()); It; ++It)
	{
		if (It->HasAggroOn(OwnerChar))
		{
			return true;
		}
	}
	for (TActorIterator<AReachMachine> It(GetWorld()); It; ++It)
	{
		if (It->HasAggroOn(OwnerChar))
		{
			return true;
		}
	}
	return false;
}

void UCalyxProfileComponent::Travel(ECalJobSite Site)
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	UHuntPlayerComponent* Hunt = OwnerChar->Hunt;
	UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement();
	const bool bRelay = Site == ECalJobSite::Relay;
	if (!bRelay && Site != ECalJobSite::Camp)
	{
		return;
	}
	if (bRelay && !(State.Journal.Discovered & CalyxJobs::FordRelay))
	{
		Refuse(TEXT("Visit the ford Relay first."));
		return;
	}
	float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);
	if (!IsSafeReachLocation(OwnerChar->GetActorLocation(), Radius))
	{
		Refuse(TEXT("Return to Emerald Reach before travelling."));
		return;
	}
	if (IsInCombat() || IsHunted())
	{
		Refuse(TEXT("You can't travel while machines are after you."));
		return;
	}
	if (!Move->IsMovingOnGround())
	{
		Refuse(TEXT("Stand on solid ground to travel."));
		return;
	}
	if (Hunt->GetClockTime() - Hunt->Passage.LastPassageTime < CalyxPassage::PassageCooldownSec)
	{
		return;
	}

	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	OwnerChar->StopJumping();
	OwnerChar->Combat->CancelInput();
	Move->StopMovementImmediately();

	// Everyone tries their own seat first, so a party that travels together does not fight over one spot.
	constexpr int32 Spots = UE_ARRAY_COUNT(RelayArrivals);
	static_assert(Spots == SunreachArrivals);
	const FVector Station = ReachSignalMarker();
	for (int32 Index = 0; Index < Spots; ++Index)
	{
		const int32 Spot = (OwnerChar->Seat + Index) % Spots;
		const FTransform Camp = SunreachCampSpawn(Spot);
		const FVector2D XY = bRelay ? RelayArrivals[Spot] : FVector2D(Camp.GetLocation());
		FVector Ground;
		if (!ResolveSafeGround(XY, Radius, HalfHeight, Ground)
			|| FMath::Abs(Ground.Z - HalfHeight - ReachTraversal::SurfaceZ(XY)) > MaxArrivalStepCm)
		{
			continue;
		}
		const double Yaw = bRelay ? (Station - Ground).Rotation().Yaw : Camp.Rotator().Yaw;
		FVector Landed;
		if (!TryArrive(Ground, FRotator(0.0, Yaw, 0.0), Landed))
		{
			continue;
		}

		Move->StopMovementImmediately();
		Hunt->Passage.LastPassageTime = Hunt->GetClockTime();
		const FRotator View(CalyxPassage::ArrivalViewPitchDeg, Yaw, 0.0);
		AController* Controller = OwnerChar->GetController();
		Controller->SetControlRotation(View);
		Controller->ClientSetRotation(View);
		ClientTraveled(View);

		// Checked ground, so it is safe to come back to even if they quit before the next checkpoint.
		LastSafeCheckpoint.At = Landed;
		ServerCheckpoint();
		FCalyxTelemetry::Event(GetWorld(), TEXT("travel"), FString::Printf(TEXT("\"slot\":%d,\"to\":\"%s\",\"p\":[%.1f,%.1f,%.1f]"),
			Slot, bRelay ? TEXT("relay") : TEXT("camp"), Landed.X, Landed.Y, Landed.Z));
		Refuse(FString());
		return;
	}
	Refuse(TEXT("There is no safe place to arrive right now. Try again soon."));
}

void UCalyxProfileComponent::ClientTraveled_Implementation(FRotator View)
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return;
	}
	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	OwnerChar->StopJumping();
	OwnerChar->Combat->CancelInput();
	OwnerChar->GetCharacterMovement()->StopMovementImmediately();
	if (APlayerController* PC = Cast<APlayerController>(OwnerChar->GetController()))
	{
		PC->SetControlRotation(View);
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
	}
}

// ---- The ford Relay ----

void UCalyxProfileComponent::SetRelay(ECalRelay Now)
{
	if (Relay == Now)
	{
		return;
	}
	Relay = Now;
	ForceOwnerNetUpdate();
	ShowRelay(Now == ECalRelay::Repaired);
}

void UCalyxProfileComponent::OnRep_Relay()
{
	// The first state of a pawn arrives before BeginPlay. Only a change after that is something this player was here for.
	ShowRelay(HasBegunPlay() && Relay == ECalRelay::Repaired);
}

void UCalyxProfileComponent::ShowRelay(bool bPlay) const
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	for (TActorIterator<ACalyxClearing> It(GetWorld()); It; ++It)
	{
		SetReachSignalRestored(*It, RelayRestored(), bPlay);
	}
}

bool UCalyxProfileComponent::RelayRestoredIn(const UWorld* World)
{
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		if (It->Profile && It->Profile->RelayRestored())
		{
			return true;
		}
	}
	return false;
}

// ---- Private Implementation Helpers ----

bool UCalyxProfileComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner != nullptr && Owner->HasAuthority();
}

ACalyxCharacter* UCalyxProfileComponent::GetOwnerCharacter() const
{
	return Cast<ACalyxCharacter>(GetOwner());
}

UCalyxProfileWorldSubsystem* UCalyxProfileComponent::GetProfileSubsystem() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UCalyxProfileWorldSubsystem>() : nullptr;
}

bool UCalyxProfileComponent::ValidateServerRpc(FString& OutError) const
{
	if (!HasOwnerAuthority())
	{
		OutError = TEXT("Authority required.");
		return false;
	}
	if (!Enabled())
	{
		OutError = TEXT("Local profile mode is disabled.");
		return false;
	}
	const UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		OutError = TEXT("World is closing.");
		return false;
	}
	const UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub || !Sub->IsProfileModeEnabled() || Sub->IsShuttingDown())
	{
		OutError = TEXT("Local profile mode is disabled.");
		return false;
	}

	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || OwnerChar->IsActorBeingDestroyed())
	{
		OutError = TEXT("Invalid character.");
		return false;
	}
	const APlayerController* PC = Cast<APlayerController>(OwnerChar->GetController());
	if (!PC)
	{
		OutError = TEXT("No owning controller.");
		return false;
	}

	// Reject any non-loopback network peer on a dedicated development server.
	if (World->GetNetMode() == NM_DedicatedServer && PC->NetConnection != nullptr)
	{
		const FString RemoteAddr = PC->NetConnection->LowLevelGetRemoteAddress(false);
		if (!IsLoopbackRemoteAddress(RemoteAddr))
		{
			OutError = TEXT("Local profiles are only available on loopback.");
			return false;
		}
	}

	return true;
}

bool UCalyxProfileComponent::IsCallbackCurrent(uint64 Token, int32 RequestSlot, const FGuid& RequestSession) const
{
	if (!HasOwnerAuthority() || IsEngineExitRequested())
	{
		return false;
	}
	const UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return false;
	}
	const UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	if (!Sub || !Sub->IsProfileModeEnabled() || Sub->IsShuttingDown())
	{
		return false;
	}
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || OwnerChar->IsActorBeingDestroyed())
	{
		return false;
	}
	if (OpGeneration != Token)
	{
		return false;
	}
	if (Slot != RequestSlot || Slot < MinProfileSlot || Slot > MaxProfileSlot)
	{
		return false;
	}
	if (!Session.IsValid() || Session != RequestSession)
	{
		return false;
	}
	return Sub->OwnsSlot(Slot, this);
}

bool UCalyxProfileComponent::IsInCombat() const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	const UWorld* World = GetWorld();
	if (!IsValid(OwnerChar) || !World)
	{
		return true;
	}
	if (OwnerChar->bAiming || OwnerChar->IsDodging())
	{
		return true;
	}
	if (const UCalyxCombatComponent* Combat = OwnerChar->Combat.Get())
	{
		if (Combat->Action() != ECalAction::None
			|| Combat->IsSwapping()
			|| Combat->IsDrawing()
			|| Combat->IsGuarding()
			|| Combat->IsAiming())
		{
			return true;
		}
	}
	if (const UHuntPlayerComponent* Hunt = OwnerChar->Hunt.Get())
	{
		if (Hunt->IsDefeated() || Hunt->IsDowned() || Hunt->IsRescuing() || Hunt->IsBeingRevived())
		{
			return true;
		}
		if (Hunt->LastHitTime > -50.0f && (World->GetTimeSeconds() - Hunt->LastHitTime) < CombatQuietWindowSec)
		{
			return true;
		}
		if (Hunt->IsInFoundry() && Hunt->Passage.FoundryEngagedUntil > Hunt->GetClockTime())
		{
			return true;
		}
	}

	const FVector Loc = OwnerChar->GetActorLocation();
	if (CalyxRescue::IsInFoundry(Loc))
	{
		for (TActorIterator<ABellowBull> It(World); It; ++It)
		{
			if (const ABellowBull* Bull = *It; IsValid(Bull) && Bull->IsEngaged())
			{
				return true;
			}
		}
	}
	else
	{
		const double HostileRangeSq = static_cast<double>(SafeHostileBufferCm) * static_cast<double>(SafeHostileBufferCm);
		for (TActorIterator<AScrapHound> It(World); It; ++It)
		{
			if (const AScrapHound* Hound = *It; IsValid(Hound) && Hound->IsEngaged()
				&& FVector::DistSquared2D(Loc, Hound->GetActorLocation()) <= HostileRangeSq)
			{
				return true;
			}
		}
		for (TActorIterator<AReachMachine> It(World); It; ++It)
		{
			if (const AReachMachine* Machine = *It; IsValid(Machine) && Machine->IsEngaged()
				&& FVector::DistSquared2D(Loc, Machine->GetActorLocation()) <= HostileRangeSq)
			{
				return true;
			}
		}
	}

	return false;
}

bool UCalyxProfileComponent::IsSafeReachLocation(const FVector& Location, float CapsuleRadius) const
{
	if (Location.ContainsNaN())
	{
		return false;
	}
	if (CalyxRescue::IsInFoundry(Location))
	{
		return false;
	}
	return CalyxPassage::IsInsideReachPlayableRim(FVector2D(Location.X, Location.Y), CapsuleRadius);
}

bool UCalyxProfileComponent::ResolveSafeGround(const FVector2D& XY, float CapsuleRadius, float CapsuleHalfHeight, FVector& OutLocation) const
{
	if (!CalyxPassage::IsInsideReachPlayableRim(XY, CapsuleRadius))
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	double SurfaceZ = static_cast<double>(ReachTraversal::SurfaceZ(XY));

	if (World)
	{
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CalyxProfileGround), false);
		if (OwnerChar)
		{
			TraceParams.AddIgnoredActor(OwnerChar);
		}
		FHitResult Hit;
		const FVector Start(XY.X, XY.Y, FMath::Max(SurfaceZ + 320.0, 500.0));
		const FVector End(XY.X, XY.Y, FMath::Min(SurfaceZ - 240.0, -240.0));
		if (World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), TraceParams))
		{
			if (Hit.ImpactNormal.Z < 0.65f)
			{
				return false;
			}
			SurfaceZ = Hit.ImpactPoint.Z;
		}
	}

	const FVector Candidate(XY.X, XY.Y, SurfaceZ + static_cast<double>(CapsuleHalfHeight + CalyxRescue::SpawnFloorClearanceCm));
	if (CalyxRescue::IsInFoundry(Candidate))
	{
		return false;
	}

	if (World)
	{
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(CalyxProfileSpawnOverlap), false);
		if (OwnerChar)
		{
			OverlapParams.AddIgnoredActor(OwnerChar);
		}
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(
			CapsuleRadius + 4.0f,
			FMath::Max(16.0f, CapsuleHalfHeight - 4.0f));
		if (World->OverlapBlockingTestByChannel(Candidate, FQuat::Identity, ECC_Pawn, Shape, OverlapParams))
		{
			return false;
		}

		const double HoundBufSq = static_cast<double>(SafeHoundPatrolBufferCm) * static_cast<double>(SafeHoundPatrolBufferCm);
		const double EngagedBufSq = static_cast<double>(SafeHostileBufferCm) * static_cast<double>(SafeHostileBufferCm);
		for (TActorIterator<AScrapHound> It(World); It; ++It)
		{
			const AScrapHound* Hound = *It;
			if (!IsValid(Hound) || Hound->IsDead())
			{
				continue;
			}
			const double DistSq = FVector::DistSquared2D(Candidate, Hound->GetActorLocation());
			if (DistSq < HoundBufSq || (Hound->IsEngaged() && DistSq < EngagedBufSq))
			{
				return false;
			}
		}
		for (TActorIterator<AReachMachine> It(World); It; ++It)
		{
			const AReachMachine* Machine = *It;
			if (!IsValid(Machine) || Machine->IsDead())
			{
				continue;
			}
			if (Machine->IsEngaged() && FVector::DistSquared2D(Candidate, Machine->GetActorLocation()) < EngagedBufSq)
			{
				return false;
			}
		}
	}

	OutLocation = Candidate;
	return true;
}

FCalCheckpoint UCalyxProfileComponent::MakeDefaultSafeCheckpoint() const
{
	FCalCheckpoint Cp;
	Cp.At = bCapturedDefaultSpawn ? DefaultSafeSpawn : FallbackReachSpawn;
	Cp.Hp = UHuntPlayerComponent::MaxHp;
	Cp.Stamina = CalyxCombatConstants::MaxStamina;
	Cp.bSecondary = false;
	Cp.Sequence = CheckpointSequence;
	return Cp;
}

FCalCheckpoint UCalyxProfileComponent::SanitizeLoadedCheckpoint(const FCalCheckpoint& Loaded) const
{
	FCalCheckpoint Clean = MakeDefaultSafeCheckpoint();
	float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	GetCharacterCapsuleDimensions(GetOwnerCharacter(), Radius, HalfHeight);

	if (IsSafeReachLocation(Loaded.At, Radius))
	{
		Clean.At = Loaded.At;
	}
	Clean.Hp = (Loaded.Hp >= 1 && Loaded.Hp <= UHuntPlayerComponent::MaxHp) ? Loaded.Hp : UHuntPlayerComponent::MaxHp;
	Clean.Stamina = (FMath::IsFinite(Loaded.Stamina) && Loaded.Stamina >= 0.0f && Loaded.Stamina <= CalyxCombatConstants::MaxStamina)
		? Loaded.Stamina
		: CalyxCombatConstants::MaxStamina;
	Clean.bSecondary = Loaded.bSecondary;
	Clean.Sequence = FMath::Max<int64>(0, Loaded.Sequence);
	return Clean;
}

FCalCheckpoint UCalyxProfileComponent::BuildCheckpointForSave()
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (IsValid(OwnerChar) && !OwnerChar->IsActorBeingDestroyed())
	{
		float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
		float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
		GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);

		const UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement();
		const UHuntPlayerComponent* Hunt = OwnerChar->Hunt.Get();
		const UCalyxCombatComponent* Combat = OwnerChar->Combat.Get();
		const FVector Loc = OwnerChar->GetActorLocation();

		const bool bAlive = (!Hunt || !Hunt->IsDefeated());
		const bool bGrounded = (Move != nullptr && Move->IsMovingOnGround());
		const bool bInSafeReach = IsSafeReachLocation(Loc, Radius);

		bool bTooCloseToHound = false;
		if (const UWorld* World = GetWorld(); World && bInSafeReach)
		{
			const double HoundBufSq = static_cast<double>(SafeHoundPatrolBufferCm) * static_cast<double>(SafeHoundPatrolBufferCm);
			for (TActorIterator<AScrapHound> It(World); It; ++It)
			{
				if (const AScrapHound* Hound = *It; IsValid(Hound) && !Hound->IsDead()
					&& FVector::DistSquared2D(Loc, Hound->GetActorLocation()) < HoundBufSq)
				{
					bTooCloseToHound = true;
					break;
				}
			}
		}

		// Only advance the saved safe location when grounded, alive, non-combat, and safely in Emerald Reach.
		if (bAlive && bGrounded && bInSafeReach && !bTooCloseToHound && !IsInCombat())
		{
			LastSafeCheckpoint.At = Loc;
			LastSafeCheckpoint.Hp = Hunt ? FMath::Clamp(Hunt->Hp, 1, UHuntPlayerComponent::MaxHp) : UHuntPlayerComponent::MaxHp;
			LastSafeCheckpoint.Stamina = Combat
				? FMath::Clamp(Combat->Stamina01() * CalyxCombatConstants::MaxStamina, 0.0f, CalyxCombatConstants::MaxStamina)
				: CalyxCombatConstants::MaxStamina;
			LastSafeCheckpoint.bSecondary = IsSecondarySlotActive(OwnerChar->Weapon, State);
		}
		else if (bAlive && !CalyxRescue::IsInFoundry(Loc))
		{
			// Keep LastSafeCheckpoint.At untouched, only refresh active weapon slot & positive HP in Reach.
			LastSafeCheckpoint.bSecondary = IsSecondarySlotActive(OwnerChar->Weapon, State);
			if (Hunt && Hunt->Hp > 0)
			{
				LastSafeCheckpoint.Hp = FMath::Clamp(Hunt->Hp, 1, UHuntPlayerComponent::MaxHp);
			}
		}
	}

	// Ensure LastSafeCheckpoint.At is never in Foundry or NaN.
	if (!IsSafeReachLocation(LastSafeCheckpoint.At, CalyxRescue::DefaultCapsuleRadiusCm))
	{
		LastSafeCheckpoint.At = bCapturedDefaultSpawn ? DefaultSafeSpawn : FallbackReachSpawn;
	}

	++CheckpointSequence;
	FCalCheckpoint Out = LastSafeCheckpoint;
	Out.Sequence = CheckpointSequence;
	return Out;
}

void UCalyxProfileComponent::GatherSafeRestoreCandidates(TArray<FVector2D>& OutCandidates, float CapsuleRadius) const
{
	OutCandidates.Reset();
	OutCandidates.Reserve(1 + UE_ARRAY_COUNT(TrailheadRestoreOffsets) + UE_ARRAY_COUNT(CampRestoreOffsets));

	auto AddUnique = [&OutCandidates, CapsuleRadius](const FVector2D& XY)
	{
		if (XY.ContainsNaN() || !CalyxPassage::IsInsideReachPlayableRim(XY, CapsuleRadius))
		{
			return;
		}
		constexpr double MinSeparationSq = 25.0 * 25.0;
		for (const FVector2D& Existing : OutCandidates)
		{
			if (FVector2D::DistSquared(Existing, XY) < MinSeparationSq)
			{
				return;
			}
		}
		OutCandidates.Add(XY);
	};

	// 1. Saved safe Emerald Reach checkpoint (never Foundry).
	if (IsSafeReachLocation(LastSafeCheckpoint.At, CapsuleRadius))
	{
		AddUnique(FVector2D(LastSafeCheckpoint.At.X, LastSafeCheckpoint.At.Y));
	}

	// 2. First-view trailhead spawn and nearby clear trailhead offsets.
	const FVector FirstView = bCapturedDefaultSpawn ? DefaultSafeSpawn : FallbackReachSpawn;
	const FVector2D FirstView2D(FirstView.X, FirstView.Y);
	for (const FVector2D& Offset : TrailheadRestoreOffsets)
	{
		AddUnique(FirstView2D + Offset);
	}

	// 3. Sunreach workshop terrace and sheltered camp meadow offsets away from obstacles.
	const FVector Loom = WeaverLoomPosition();
	const FVector2D Loom2D(Loom.X, Loom.Y);
	for (const FVector2D& Offset : CampRestoreOffsets)
	{
		AddUnique(Loom2D + Offset);
	}
}

FRotator UCalyxProfileComponent::FacingForSafeRestore(const FVector& Location) const
{
	const FVector Loom = WeaverLoomPosition();
	if (FVector::DistSquared2D(Location, Loom) <= CampRangeCm * CampRangeCm)
	{
		// Face outward from the workshop terrace toward the open clearing.
		return FRotator(0.0f, 90.0f, 0.0f);
	}
	if (bCapturedDefaultSpawn && FVector::DistSquared2D(Location, DefaultSafeSpawn) <= 320.0 * 320.0)
	{
		return DefaultSafeRot;
	}
	return CalyxPassage::FacingReachClearing(Location);
}

bool UCalyxProfileComponent::ChooseSafeRestoreLocation(FVector& OutLocation, FRotator& OutRotation) const
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);

	TArray<FVector2D> Candidates;
	GatherSafeRestoreCandidates(Candidates, Radius);

	for (const FVector2D& CandidateXY : Candidates)
	{
		FVector Resolved = FVector::ZeroVector;
		if (ResolveSafeGround(CandidateXY, Radius, HalfHeight, Resolved))
		{
			OutLocation = Resolved;
			OutRotation = FacingForSafeRestore(Resolved);
			return true;
		}
	}

	return false;
}

bool UCalyxProfileComponent::TryTeleportToSafeRestoreLocation(FVector& OutLocation, FRotator& OutRotation)
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return false;
	}

	float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);

	TArray<FVector2D> Candidates;
	GatherSafeRestoreCandidates(Candidates, Radius);

	for (const FVector2D& CandidateXY : Candidates)
	{
		FVector Resolved = FVector::ZeroVector;
		if (!ResolveSafeGround(CandidateXY, Radius, HalfHeight, Resolved))
		{
			continue;
		}
		const FRotator Facing = FacingForSafeRestore(Resolved);
		if (TryArrive(Resolved, Facing, OutLocation))
		{
			OutRotation = Facing;
			return true;
		}
	}

	return false;
}

bool UCalyxProfileComponent::TryArrive(const FVector& Spot, const FRotator& Facing, FVector& OutLocation)
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return false;
	}
	float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);

	const FVector PriorLocation = OwnerChar->GetActorLocation();
	const FRotator PriorRotation = OwnerChar->GetActorRotation();
	if (!OwnerChar->TeleportTo(Spot, Facing, /*bIsATest=*/false, /*bNoCheck=*/false))
	{
		return false;
	}
	const FVector Landed = OwnerChar->GetActorLocation();
	if (!IsSafeReachLocation(Landed, Radius) || FVector::DistSquared2D(Landed, Spot) > 150.0 * 150.0)
	{
		OwnerChar->TeleportTo(PriorLocation, PriorRotation, /*bIsATest=*/false, /*bNoCheck=*/true);
		return false;
	}
	OutLocation = Landed;
	return true;
}

void UCalyxProfileComponent::ApplyAppearance(const FCalOutfit& InOutfit)
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return;
	}
	USeekerAppearanceComponent* Appearance = OwnerChar->Outfit.Get();
	if (!Appearance)
	{
		Appearance = OwnerChar->FindComponentByClass<USeekerAppearanceComponent>();
	}
	if (!Appearance)
	{
		return;
	}
	if (InOutfit.bActive || bHasAppliedProfileOutfit)
	{
		Appearance->ApplyProfile(InOutfit);
		bHasAppliedProfileOutfit = InOutfit.bActive;
	}
}

void UCalyxProfileComponent::ApplyConfirmedOutfit()
{
	ApplyAppearance(Outfit);
}

void UCalyxProfileComponent::ApplyCommittedState(const FCalProgress& Committed)
{
	State = Committed;
	SettledRevision = State.Revision;
	FCalOutfit NextOutfit = CalyxGear::Outfit(State);
	NextOutfit.bActive = true;
	Outfit = NextOutfit;
	if (!IsNetMode(NM_DedicatedServer))
	{
		bPreview = false;
		ApplyConfirmedOutfit();
	}
}

void UCalyxProfileComponent::SyncActiveWeaponAfterCommit(ECalyxWeapon OldPrimary, ECalyxWeapon OldSecondary)
{
	ACalyxCharacter* Char = GetOwnerCharacter();
	if (!IsValid(Char))
	{
		return;
	}
	const ECalyxWeapon NewPrimary = CalyxGear::WeaponAt(State, false);
	const ECalyxWeapon NewSecondary = CalyxGear::WeaponAt(State, true);

	// Preserve the active SLOT (Primary vs Secondary), not the displaced weapon identity.
	const bool bActiveIsSecondary = CalyxRoster::Valid(Char->Weapon)
		&& Char->Weapon == OldSecondary
		&& OldPrimary != OldSecondary;
	const ECalyxWeapon NextWeapon = bActiveIsSecondary ? NewSecondary : NewPrimary;

	if (Char->Weapon != NextWeapon)
	{
		// Clear transient held stances/buffers without resetting cooldowns.
		Char->SetAiming(false);
		if (Char->Combat)
		{
			Char->Combat->CancelInput();
		}
		Char->Weapon = CalyxRoster::Valid(NextWeapon) ? NextWeapon : ECalyxWeapon::Spear;
	}
	LastSafeCheckpoint.bSecondary = bActiveIsSecondary;
}

// Credits is how many waiting job credits the candidate already includes. They are dropped once this save is on disk.
void UCalyxProfileComponent::CommitCandidate(const FCalProgress& Candidate, const FString& Action, const FString& GrantKey,
	TFunction<void(bool)> OnResolved, int32 Credits, const FString& Source, const FCalTownGift& Gift, const TArray<FCalGain>& Extra)
{
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FString StoreError;
	FCalyxProfileStore* Store = Sub ? Sub->GetStore(StoreError) : nullptr;
	if (!Store || !Sub->OwnsSlot(Slot, this) || !Session.IsValid())
	{
		bPendingWeaponChange = false;
		if (!bSavingCredit)
		{
			Feedback = StoreError.IsEmpty() ? TEXT("Profile storage is unavailable.") : StoreError;
		}
		bSavingCredit = false;
		ForceOwnerNetUpdate();
		if (OnResolved)
		{
			OnResolved(false);
		}
		ContinueAfterSave(false);
		return;
	}

	if (!bSavingCredit)
	{
		bPending = true;
		Feedback.Reset();
	}
	Writing = Candidate;
	Writing->Revision = Candidate.Revision + 1;
	WritingCredits = Credits;
	WritingGains = Gains.Num();
	TArray<FCalGain> Pays = Gains;
	Pays.Append(Extra);
	const uint64 Token = ++OpGeneration;
	const int32 RequestSlot = Slot;
	const FGuid RequestSession = Session;
	ForceOwnerNetUpdate();

	TSharedPtr<TFunction<void(bool)>> CallbackBox;
	if (OnResolved) CallbackBox = MakeShared<TFunction<void(bool)>>(MoveTemp(OnResolved));
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	TWeakObjectPtr<UCalyxProfileWorldSubsystem> WeakSub(Sub);

	Store->Commit(RequestSlot, RequestSession, Candidate, Action, GrantKey,
		[WeakSelf, WeakSub, Token, RequestSlot, RequestSession, CallbackBox, Credits](FCalSaveResult Result)
		{
			// The Relay is repaired for everyone, even if whoever did it left before the save came back.
			if (UCalyxProfileWorldSubsystem* World = WeakSub.Get(); World && Result.bOk)
			{
				World->PublishWorldRelays(Result.WorldRelays, true);
			}
			// So is the town's tally. It also comes back with a refused gift, so the giver sees what somebody else has just paid.
			if (UCalyxProfileWorldSubsystem* World = WeakSub.Get(); World && Result.Town)
			{
				World->PublishTown(*Result.Town);
			}

			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
			{
				if (Self && IsValid(Self->GetOwner()))
				{
					const UWorld* World = Self->GetWorld();
					if (World && !World->bIsTearingDown && CallbackBox && *CallbackBox)
					{
						(*CallbackBox)(false);
					}
				}
				return;
			}

			const bool bCreditOnly = Self->bSavingCredit;
			const bool bSaved = Result.bOk && CalyxGear::IsValid(Result.State);
			Self->bPending = false;
			Self->bSavingCredit = false;
			Self->bPendingWeaponChange = false;
			Self->Writing.Reset();
			if (bSaved)
			{
				// Credit changes only the journal. It must not close somebody's wardrobe preview or wipe a notice.
				if (bCreditOnly)
				{
					Self->State = Result.State;
				}
				else
				{
					Self->ApplyCommittedState(Result.State);
					Self->Feedback.Reset();
				}
				// A replayed receipt saved nothing new, so any credit it carried still has to go.
				if (!Result.bDuplicate || Result.bGainsDone)
				{
					Self->JobCredit.RemoveAt(0, FMath::Min(Credits, Self->JobCredit.Num()));
				}
				if (Result.bGainsDone)
				{
					Self->Gains.RemoveAt(0, FMath::Min(Self->WritingGains, Self->Gains.Num()));
				}
				Self->CreditRetries = 0;
				TArray<FCalGainNote> Notes;
				for (const FCalGain& Gain : Result.Paid)
				{
					FCalGainNote& Note = Notes.AddDefaulted_GetRef();
					Note.Amount = Gain.Amount;
					Note.Level = Gain.bGrey ? Gain.Level : 0;
					Note.Percent = Gain.Percent < 100 ? uint8(FMath::Max(0, Gain.Percent)) : 0;
					Note.What = Gain.What;
				}
				if (Notes.Num() > 0)
				{
					Self->ClientGained(Notes);
				}
			}
			else if (bCreditOnly)
			{
				UE_LOG(LogCalyx, Warning, TEXT("CalyxProfile: slot %d job credit not saved yet (%s)"), RequestSlot, *Result.Error);
			}
			else
			{
				Self->Feedback = Result.Error.IsEmpty() ? TEXT("Could not save change.") : Result.Error;
			}
			if (CallbackBox && *CallbackBox)
			{
				(*CallbackBox)(bSaved);
			}
			Self->ForceOwnerNetUpdate();
			Self->ContinueAfterSave(bSaved);
		}, Source, Gift, Pays);
}

bool UCalyxProfileComponent::BeginPlayingWorld()
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return false;
	}

	FVector RestoreLoc = FVector::ZeroVector;
	FRotator RestoreRot = DefaultSafeRot;
	if (!TryTeleportToSafeRestoreLocation(RestoreLoc, RestoreRot))
	{
		// Never enter play into an unvalidated or blocked position; retain Ready so the player can retry cleanly.
		Phase = ECalProfileStep::Ready;
		Feedback = TEXT("No safe arrival spot is clear right now. Please try entering again.");
		LockPawnForLobby(false);
		ForceOwnerNetUpdate();
		return false;
	}

	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	OwnerChar->StopJumping();
	if (OwnerChar->Combat)
	{
		if (OwnerChar->Support) OwnerChar->Support->ResetState();
		OwnerChar->Combat->ServerResetCombat(LastSafeCheckpoint.Stamina);
	}
	if (OwnerChar->Hunt)
	{
		OwnerChar->Hunt->ServerCancelRescue(TEXT("enter"));
	}

	UnlockPawnForPlay();

	if (AController* PC = OwnerChar->GetController())
	{
		const FRotator ViewRot(CalyxPassage::ArrivalViewPitchDeg, RestoreRot.Yaw, 0.0f);
		PC->SetControlRotation(ViewRot);
		PC->ClientSetRotation(ViewRot);
	}

	// Restore active weapon from the validated equipped pair using the slot-based checkpoint.
	const bool bHasSecondary = (CalyxGear::Worn(State, ECalSlot::Secondary) != nullptr);
	const bool bHasPrimary = (CalyxGear::Worn(State, ECalSlot::Primary) != nullptr);
	const bool bUseSecondary = LastSafeCheckpoint.bSecondary ? bHasSecondary : (!bHasPrimary && bHasSecondary);
	const ECalyxWeapon RestoredWeapon = CalyxGear::WeaponAt(State, bUseSecondary);
	OwnerChar->Weapon = CalyxRoster::Valid(RestoredWeapon) ? RestoredWeapon : ECalyxWeapon::Spear;
	LastSafeCheckpoint.bSecondary = bUseSecondary;

	// Publish Playing before refreshing hunt rights so ACalyxCharacter::HuntGuestId() uses the active slot ID.
	Phase = ECalProfileStep::Playing;
	Feedback.Reset();
	ShowGathered();

	if (OwnerChar->Hunt)
	{
		OwnerChar->Hunt->Hp = (LastSafeCheckpoint.Hp >= 1 && LastSafeCheckpoint.Hp <= UHuntPlayerComponent::MaxHp)
			? LastSafeCheckpoint.Hp
			: UHuntPlayerComponent::MaxHp;
		OwnerChar->Hunt->Salvage = State.Salvage;
		OwnerChar->Hunt->Passage.FoundryEngagedUntil = CalyxRescue::InactiveTime;
		OwnerChar->Hunt->ServerRefreshRights();
	}
	if (ACalyxPlayerState* PS = OwnerChar->GetPlayerState<ACalyxPlayerState>())
	{
		PS->ServerSetProfileName(State.Name);
	}

	LastSafeCheckpoint.At = RestoreLoc;
	ApplyConfirmedOutfit();
	StartCheckpointTimer();
	ForceOwnerNetUpdate();
	return true;
}

void UCalyxProfileComponent::LockPawnForLobby(bool bSnapToSafeReach)
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return;
	}

	OwnerChar->SetActorHiddenInGame(false);
	OwnerChar->SetSprinting(false);
	OwnerChar->SetAiming(false);
	OwnerChar->StopJumping();
	if (OwnerChar->Combat)
	{
		OwnerChar->Combat->CancelInput();
	}

	if (bSnapToSafeReach)
	{
		FVector SafeLoc = FVector::ZeroVector;
		FRotator SafeRot = DefaultSafeRot;
		if (TryTeleportToSafeRestoreLocation(SafeLoc, SafeRot))
		{
			if (AController* PC = OwnerChar->GetController())
			{
				const FRotator ViewRot(CalyxPassage::ArrivalViewPitchDeg, SafeRot.Yaw, 0.0f);
				PC->SetControlRotation(ViewRot);
				PC->ClientSetRotation(ViewRot);
			}
		}
	}
	else if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement(); Move && !Move->IsMovingOnGround())
	{
		float Radius = CalyxRescue::DefaultCapsuleRadiusCm;
		float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
		GetCharacterCapsuleDimensions(OwnerChar, Radius, HalfHeight);
		const FVector Loc = OwnerChar->GetActorLocation();
		FVector Grounded = FVector::ZeroVector;
		if (IsSafeReachLocation(Loc, Radius)
			&& ResolveSafeGround(FVector2D(Loc.X, Loc.Y), Radius, HalfHeight, Grounded)
			&& FMath::Abs(Grounded.Z - Loc.Z) <= 160.0)
		{
			OwnerChar->SetActorLocation(Grounded, false);
		}
	}

	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		// Keep DefaultLandMovementMode at MOVE_None so ACharacter::Restart() on Possess cannot re-enable walking.
		Move->DefaultLandMovementMode = MOVE_None;
		Move->StopMovementImmediately();
		Move->DisableMovement();
	}
	if (OwnerChar->Hunt)
	{
		OwnerChar->Hunt->bInvulnerable = true;
		bHoldingLobbyInvuln = true;
	}
}

void UCalyxProfileComponent::UnlockPawnForPlay()
{
	ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar))
	{
		return;
	}

	OwnerChar->SetActorHiddenInGame(false);
	if (UCharacterMovementComponent* Move = OwnerChar->GetCharacterMovement())
	{
		Move->DefaultLandMovementMode = MOVE_Walking;
		Move->SetMovementMode(MOVE_Walking);
		Move->StopMovementImmediately();
	}
	if (OwnerChar->Hunt && bHoldingLobbyInvuln)
	{
		OwnerChar->Hunt->bInvulnerable = false;
		bHoldingLobbyInvuln = false;
	}
}

void UCalyxProfileComponent::StartCheckpointTimer()
{
	if (UWorld* World = GetWorld(); World && !World->bIsTearingDown)
	{
		World->GetTimerManager().SetTimer(LandmarkTimer, this, &UCalyxProfileComponent::LookForLandmarks, 1.0f, true);
		World->GetTimerManager().SetTimer(
			CheckpointTimer,
			this,
			&UCalyxProfileComponent::OnCheckpointTimer,
			CheckpointIntervalSec,
			true);
	}
}

void UCalyxProfileComponent::StopCheckpointTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LandmarkTimer);
		World->GetTimerManager().ClearTimer(CheckpointTimer);
	}
}

void UCalyxProfileComponent::OnCheckpointTimer()
{
	const ACalyxCharacter* OwnerChar = GetOwnerCharacter();
	if (!IsValid(OwnerChar) || !OwnerChar->GetController())
	{
		return;
	}
	ServerCheckpoint();
}

void UCalyxProfileComponent::MaybeResetEmptyFoundryBoss(const ACalyxCharacter* LeavingPlayer) const
{
	const UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return;
	}

	bool bAnyRemainingInFoundry = false;
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		const ACalyxCharacter* Other = *It;
		if (!IsValid(Other) || Other == LeavingPlayer || Other->IsActorBeingDestroyed())
		{
			continue;
		}
		if (!CalyxRescue::IsInFoundry(Other->GetActorLocation()))
		{
			continue;
		}
		const ACalyxPlayerState* PS = Other->GetPlayerState<ACalyxPlayerState>();
		if (!Other->GetController() || (PS && (PS->IsAway() || PS->IsInactive())))
		{
			continue;
		}
		bAnyRemainingInFoundry = true;
		break;
	}

	if (bAnyRemainingInFoundry)
	{
		return;
	}

	for (TActorIterator<ABellowBull> It(World); It; ++It)
	{
		if (ABellowBull* Bull = *It; IsValid(Bull) && Bull->IsEngaged())
		{
			Bull->ServerResetEncounter();
		}
	}
}

void UCalyxProfileComponent::ForceOwnerNetUpdate() const
{
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}

void UCalyxProfileComponent::CloseActiveSession(bool bSaveFinalCheckpoint)
{
	StopCheckpointTimer();
	SaveJobCreditBeforeClose();
	ForgetJobWork();
	++OpGeneration;
	bPending = false;
	bPendingWeaponChange = false;

	const int32 ClosingSlot = Slot;
	const FGuid ClosingSession = Session;
	const bool bWasPlaying = (Phase == ECalProfileStep::Playing);
	const bool bWasSigningOut = bSigningOut;
	const bool bNeedCheckpoint = bSaveFinalCheckpoint && bWasPlaying && !bSignOutCheckpointConfirmed;

	FCalCheckpoint FinalCp;
	if (bNeedCheckpoint)
	{
		// Reuse the exact in-flight UI sign-out checkpoint if one was already dispatched to avoid sequence bumps.
		FinalCp = (bWasSigningOut && PendingSignOutCheckpoint.Sequence > 0)
			? PendingSignOutCheckpoint
			: BuildCheckpointForSave();
	}

	bSigningOut = false;
	bSignOutCheckpointConfirmed = false;
	Session.Invalidate();

	if (ClosingSlot >= MinProfileSlot && ClosingSlot <= MaxProfileSlot)
	{
		if (UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem())
		{
			if (ClosingSession.IsValid())
			{
				// Hand off to the subsystem-owned bounded retry queue; slot stays locked until DB close is confirmed.
				Sub->QueueDetachedClose(ClosingSlot, ClosingSession, this, bNeedCheckpoint, FinalCp);
			}
			else
			{
				Sub->ReleaseSlot(ClosingSlot, this);
			}
		}
	}
}

void UCalyxProfileComponent::ServerCloseForWorldShutdown()
{
	StopCheckpointTimer();
	SaveJobCreditBeforeClose();
	ForgetJobWork();
	++OpGeneration;
	bPending = false;
	bPendingWeaponChange = false;

	const int32 ClosingSlot = Slot;
	const FGuid ClosingSession = Session;
	const bool bWasPlaying = (Phase == ECalProfileStep::Playing);
	const bool bWasSigningOut = bSigningOut;
	const bool bNeedCheckpoint = bWasPlaying && !bSignOutCheckpointConfirmed;

	bSigningOut = false;
	bSignOutCheckpointConfirmed = false;
	Session.Invalidate();
	Slot = 0;

	if (ClosingSlot >= MinProfileSlot && ClosingSlot <= MaxProfileSlot && ClosingSession.IsValid())
	{
		if (UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem())
		{
			// Access existing store directly during shutdown (GetStore refuses new store creation when bShuttingDown).
			if (FCalyxProfileStore* Store = Sub->Store.Get())
			{
				if (bNeedCheckpoint)
				{
					const FCalCheckpoint FinalCp = (bWasSigningOut && PendingSignOutCheckpoint.Sequence > 0)
						? PendingSignOutCheckpoint
						: BuildCheckpointForSave();
					Store->Checkpoint(ClosingSlot, ClosingSession, FinalCp);
				}
				Store->Close(ClosingSlot, ClosingSession);
			}
		}
	}
}

// ============================================================================
// Targeted Regression Tests (detached close retry, slot lock & stale checkpoint)
// ============================================================================

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
struct FMockCloseHarness
{
	double ClockSec = 100.0;
	int32 CheckpointCalls = 0;
	int32 CloseCalls = 0;
	TArray<int32> ExhaustedSlots;
	TArray<int64> CheckpointSequences;
	TArray<bool> CheckpointSecondaries;
	TArray<FCalSaveResult> CheckpointScript;
	TArray<FCalSaveResult> CloseScript;
	bool bDeferCallbacks = false;

	struct FDeferredOp
	{
		FCalSaveDone Done;
		FCalSaveResult Result;
	};
	TArray<FDeferredOp> DeferredOps;

	struct FScheduledRetry
	{
		int32 Slot = 0;
		uint64 Token = 0;
		float DelaySec = 0.0f;
	};
	TMap<int32, FScheduledRetry> Timers;

	TSharedPtr<FCalDetachedCloseQueue> MakeQueue()
	{
		FCalDetachedCloseHost Host;
		Host.ReportExhaustion = [this](int32 Slot, const FString&) { ExhaustedSlots.Add(Slot); };
		Host.NowSec = [this]() -> double { return ClockSec; };
		Host.SendCheckpoint = [this](int32 /*Slot*/, const FGuid& /*Sess*/, const FCalCheckpoint& Cp, FCalSaveDone Done) -> bool
		{
			++CheckpointCalls;
			CheckpointSequences.Add(Cp.Sequence);
			CheckpointSecondaries.Add(Cp.bSecondary);
			FCalSaveResult Res;
			if (CheckpointScript.Num() > 0)
			{
				Res = CheckpointScript[0];
				CheckpointScript.RemoveAt(0);
			}
			else
			{
				Res.bOk = true;
			}
			if (bDeferCallbacks)
			{
				DeferredOps.Add(FDeferredOp{ MoveTemp(Done), MoveTemp(Res) });
			}
			else if (Done)
			{
				Done(MoveTemp(Res));
			}
			return true;
		};
		Host.SendClose = [this](int32 /*Slot*/, const FGuid& /*Sess*/, FCalSaveDone Done) -> bool
		{
			++CloseCalls;
			FCalSaveResult Res;
			if (CloseScript.Num() > 0)
			{
				Res = CloseScript[0];
				CloseScript.RemoveAt(0);
			}
			else
			{
				Res.bOk = true;
			}
			if (bDeferCallbacks)
			{
				DeferredOps.Add(FDeferredOp{ MoveTemp(Done), MoveTemp(Res) });
			}
			else if (Done)
			{
				Done(MoveTemp(Res));
			}
			return true;
		};
		Host.ScheduleRetry = [this](int32 Slot, uint64 Token, float DelaySec)
		{
			Timers.Add(Slot, FScheduledRetry{ Slot, Token, DelaySec });
		};
		Host.CancelRetry = [this](int32 Slot)
		{
			Timers.Remove(Slot);
		};
		return MakeShared<FCalDetachedCloseQueue>(MoveTemp(Host));
	}

	bool FireTimer(FCalDetachedCloseQueue& Queue, int32 Slot)
	{
		FScheduledRetry Scheduled;
		if (!Timers.RemoveAndCopyValue(Slot, Scheduled))
		{
			return false;
		}
		ClockSec += static_cast<double>(Scheduled.DelaySec);
		Queue.OnRetryTimer(Scheduled.Slot, Scheduled.Token);
		return true;
	}

	void FlushDeferred()
	{
		while (DeferredOps.Num() > 0)
		{
			FDeferredOp Op = MoveTemp(DeferredOps[0]);
			DeferredOps.RemoveAt(0);
			if (Op.Done)
			{
				Op.Done(MoveTemp(Op.Result));
			}
		}
	}
};

FCalSaveResult MakeFailResult(const TCHAR* Error, bool bExists = false, int64 ExistingSeq = 0)
{
	FCalSaveResult Res;
	Res.bOk = false;
	Res.bExists = bExists;
	Res.Error = Error;
	Res.Checkpoint.Sequence = ExistingSeq;
	return Res;
}

FCalSaveResult MakeOkResult()
{
	FCalSaveResult Res;
	Res.bOk = true;
	return Res;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileDetachedCloseRetryTest,
	"Calyx.Profile.DetachedCloseRetry",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileDetachedCloseRetryTest::RunTest(const FString& Parameters)
{
	// 1. Failed Checkpoint holds Close & slot lock, retries with SAME sequence, then runs Close and unlocks.
	{
		FMockCloseHarness H;
		H.CheckpointScript = {
			MakeFailResult(TEXT("Database is busy")),
			MakeOkResult(),
		};
		H.CloseScript = {
			MakeFailResult(TEXT("Database is busy")),
			MakeOkResult(),
		};

		TSharedPtr<FCalDetachedCloseQueue> Q = H.MakeQueue();
		FCalCheckpoint Cp;
		Cp.Sequence = 7;
		Cp.bSecondary = true;
		Q->Enqueue(3, FGuid::NewGuid(), true, Cp);

		TestTrue(TEXT("Slot stays locked after failed checkpoint"), Q->IsSlotPending(3));
		TestEqual(TEXT("Close not called while checkpoint failed"), H.CloseCalls, 0);
		TestEqual(TEXT("Checkpoint attempt 1 ran"), H.CheckpointCalls, 1);
		TestTrue(TEXT("Retry timer scheduled for checkpoint"), H.Timers.Contains(3));

		TestTrue(TEXT("Fire checkpoint retry"), H.FireTimer(*Q, 3));
		TestEqual(TEXT("Checkpoint retried once"), H.CheckpointCalls, 2);
		TestTrue(TEXT("Checkpoint retry preserved exact sequence (no bump)"),
			H.CheckpointSequences.Num() == 2 && H.CheckpointSequences[1] == int64(7));
		TestTrue(TEXT("Checkpoint retry preserved active weapon slot (bSecondary)"),
			H.CheckpointSecondaries.Num() == 2 && H.CheckpointSecondaries[0] && H.CheckpointSecondaries[1]);
		TestEqual(TEXT("Close attempted immediately after checkpoint succeeded"), H.CloseCalls, 1);
		TestTrue(TEXT("Slot stays locked after failed close"), Q->IsSlotPending(3));
		TestTrue(TEXT("Retry timer scheduled for close"), H.Timers.Contains(3));

		TestTrue(TEXT("Fire close retry"), H.FireTimer(*Q, 3));
		TestEqual(TEXT("Close retried and confirmed"), H.CloseCalls, 2);
		TestFalse(TEXT("Slot unlocked only after close confirmed"), Q->IsSlotPending(3));
	}

	// 2. Indeterminate checkpoint retry hits stale sequence (newer/equal checkpoint already persisted):
	// must NOT overwrite newer checkpoint, must advance straight to Close and release slot.
	{
		FMockCloseHarness H;
		H.CheckpointScript = {
			MakeFailResult(TEXT("Database is busy")),
			MakeFailResult(TEXT("Stale checkpoint sequence: got 9, current 10"), true, 10),
		};
		H.CloseScript = { MakeOkResult() };

		TSharedPtr<FCalDetachedCloseQueue> Q = H.MakeQueue();
		FCalCheckpoint Cp;
		Cp.Sequence = 9;
		Q->Enqueue(4, FGuid::NewGuid(), true, Cp);

		TestTrue(TEXT("Slot locked during checkpoint retry"), Q->IsSlotPending(4));
		TestTrue(TEXT("Fire checkpoint retry into stale sequence"), H.FireTimer(*Q, 4));
		TestEqual(TEXT("Never retried checkpoint after stale detection"), H.CheckpointCalls, 2);
		TestTrue(TEXT("Sequence stayed 9 on retry (no stale overwrite)"),
			H.CheckpointSequences.Num() == 2 && H.CheckpointSequences[1] == int64(9));
		TestEqual(TEXT("Advanced directly to Close after stale checkpoint"), H.CloseCalls, 1);
		TestFalse(TEXT("Slot unlocked after Close confirmed"), Q->IsSlotPending(4));
	}

	// 3. Bounded retry exhaustion keeps slot locked (no premature unlock); later probe re-arms and unlocks on confirm.
	{
		FMockCloseHarness H;
		for (int32 i = 0; i < MaxPendingCloseAttempts; ++i)
		{
			H.CloseScript.Add(MakeFailResult(TEXT("Database is busy")));
		}
		H.CloseScript.Add(MakeOkResult());

		TSharedPtr<FCalDetachedCloseQueue> Q = H.MakeQueue();
		Q->Enqueue(5, FGuid::NewGuid(), false, FCalCheckpoint());

		for (int32 i = 1; i < MaxPendingCloseAttempts; ++i)
		{
			TestTrue(TEXT("Slot stays locked during bounded retries"), Q->IsSlotPending(5));
			TestTrue(TEXT("Scheduled retry fires"), H.FireTimer(*Q, 5));
		}

		TestTrue(TEXT("Reported exhaustion exactly once for the locked slot"),
			H.ExhaustedSlots.Num() == 1 && H.ExhaustedSlots[0] == 5);
		TestEqual(TEXT("Bounded attempts reached exact cap"), H.CloseCalls, MaxPendingCloseAttempts);
		TestFalse(TEXT("No infinite retry timer scheduled after exhaustion"), H.Timers.Contains(5));
		TestTrue(TEXT("Slot remains locked after exhaustion (never unlocked unconfirmed)"), Q->IsSlotPending(5));
		const FCalPendingSlotClose* State = Q->FindPending(5);
		TestTrue(TEXT("Pending entry marked Exhausted"), State != nullptr && State->Stage == ECalPendingCloseStage::Exhausted);

		// Immediate probe within cooldown does not spam retries.
		Q->OnSlotProbed(5);
		TestEqual(TEXT("Cooldown suppresses immediate re-arm"), H.CloseCalls, MaxPendingCloseAttempts);
		TestTrue(TEXT("Slot still locked"), Q->IsSlotPending(5));

		// Probe after cooldown re-arms, confirms Close, and unlocks slot.
		H.ClockSec += ExhaustedRetryCooldownSec + 0.5;
		Q->OnSlotProbed(5);
		TestEqual(TEXT("Demand probe retried Close"), H.CloseCalls, MaxPendingCloseAttempts + 1);
		TestFalse(TEXT("Slot unlocked after demand retry confirmed Close"), Q->IsSlotPending(5));
	}

	// 4. Expired/revoked session error from ProfileStore releases slot cleanly.
	{
		FMockCloseHarness H;
		H.CloseScript = { MakeFailResult(TEXT("Session is not active for this slot")) };

		TSharedPtr<FCalDetachedCloseQueue> Q = H.MakeQueue();
		Q->Enqueue(6, FGuid::NewGuid(), false, FCalCheckpoint());

		TestFalse(TEXT("Expired/revoked DB session releases slot lock"), Q->IsSlotPending(6));
		TestFalse(TEXT("No retry timer left behind"), H.Timers.Contains(6));
	}

	// 5. Orderly world shutdown drains in-flight Checkpoint by still queueing Close behind it and ignores late callbacks.
	{
		FMockCloseHarness H;
		H.bDeferCallbacks = true;
		H.CheckpointScript = { MakeOkResult() };

		TSharedPtr<FCalDetachedCloseQueue> Q = H.MakeQueue();
		FCalCheckpoint Cp;
		Cp.Sequence = 4;
		const FGuid Sess = FGuid::NewGuid();
		Q->Enqueue(7, Sess, true, Cp);

		TestEqual(TEXT("Checkpoint in flight"), H.CheckpointCalls, 1);
		TestEqual(TEXT("Close not yet queued"), H.CloseCalls, 0);

		int32 ShutdownCpCount = 0;
		int32 ShutdownCloseCount = 0;
		Q->ShutdownAndDrain(
			[&](int32, const FGuid&, const FCalCheckpoint&) { ++ShutdownCpCount; },
			[&](int32, const FGuid&) { ++ShutdownCloseCount; });

		TestEqual(TEXT("In-flight checkpoint not duplicated on shutdown"), ShutdownCpCount, 0);
		TestEqual(TEXT("Close queued behind in-flight checkpoint on shutdown"), ShutdownCloseCount, 1);
		TestEqual(TEXT("Pending map cleared after shutdown"), Q->NumPending(), 0);

		// Late callback arriving after shutdown must be ignored (must not trigger extra Close).
		H.FlushDeferred();
		TestEqual(TEXT("Late callback after shutdown ignored"), H.CloseCalls, 0);
	}

	// 6. Orderly world shutdown with a pending checkpoint retry timer cancels timer and queues both Checkpoint and Close.
	{
		FMockCloseHarness H;
		H.CheckpointScript = { MakeFailResult(TEXT("Database is busy")) };

		TSharedPtr<FCalDetachedCloseQueue> Q = H.MakeQueue();
		FCalCheckpoint Cp;
		Cp.Sequence = 12;
		Cp.bSecondary = true;
		Q->Enqueue(8, FGuid::NewGuid(), true, Cp);

		TestTrue(TEXT("Retry timer scheduled before shutdown"), H.Timers.Contains(8));
		TestTrue(TEXT("Slot locked before shutdown"), Q->IsSlotPending(8));

		int32 ShutdownCpCount = 0;
		int32 ShutdownCloseCount = 0;
		int64 ShutdownCpSeq = 0;
		bool bShutdownCpSecondary = false;
		Q->ShutdownAndDrain(
			[&](int32, const FGuid&, const FCalCheckpoint& OutCp) { ++ShutdownCpCount; ShutdownCpSeq = OutCp.Sequence; bShutdownCpSecondary = OutCp.bSecondary; },
			[&](int32, const FGuid&) { ++ShutdownCloseCount; });

		TestFalse(TEXT("Pending retry timer cancelled on shutdown"), H.Timers.Contains(8));
		TestEqual(TEXT("Waiting checkpoint queued on shutdown"), ShutdownCpCount, 1);
		TestEqual(TEXT("Shutdown checkpoint kept original sequence"), ShutdownCpSeq, int64(12));
		TestTrue(TEXT("Shutdown checkpoint kept active weapon slot (bSecondary)"), bShutdownCpSecondary);
		TestEqual(TEXT("Close queued behind checkpoint on shutdown"), ShutdownCloseCount, 1);
		TestEqual(TEXT("Pending map empty after shutdown"), Q->NumPending(), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
