#include "CalyxProfileComponent.h"

#include "BellowBull.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxPassage.h"
#include "CalyxProfileStore.h"
#include "CalyxRescue.h"
#include "CalyxSocial.h"
#include "HuntPlayerComponent.h"
#include "ReachMachine.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "SeekerAppearanceComponent.h"
#include "WeaverWorkshop.h"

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
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"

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
} // namespace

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
		OutPath = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ProfileTests"), TestId, TEXT("Reach.sqlite")));
		return true;
	}
#endif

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

void UCalyxProfileWorldSubsystem::PruneStaleSlots()
{
	for (auto It = SlotLocks.CreateIterator(); It; ++It)
	{
		UCalyxProfileComponent* Comp = It.Value().Get();
		if (!IsValid(Comp) || !IsValid(Comp->GetOwner()) || Comp->GetOwner()->IsActorBeingDestroyed())
		{
			It.RemoveCurrent();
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
		}
	}
}

bool UCalyxProfileWorldSubsystem::OwnsSlot(int32 InSlot, const UCalyxProfileComponent* OwnerComp) const
{
	if (!OwnerComp || InSlot < MinProfileSlot || InSlot > MaxProfileSlot)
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

		for (UCalyxProfileComponent* Comp : ToClose)
		{
			Comp->ServerCloseForWorldShutdown();
		}

		SlotLocks.Reset();
		RegisteredComponents.Reset();
	}

	if (Store)
	{
		Store->Flush();
		Store.Reset();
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
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Phase, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Slot, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, State, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, Feedback, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxProfileComponent, bPending, COND_OwnerOnly);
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
			Slot = 0;
			State = FCalProgress();
			Outfit = FCalOutfit();
			bPending = false;
			bSigningOut = false;
			bSignOutCheckpointConfirmed = false;
			Session.Invalidate();
			CheckpointSequence = 0;
			LastSafeCheckpoint = MakeDefaultSafeCheckpoint();

			FString ConfigError;
			if (!Sub->EnsureConfigured(ConfigError))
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

FCalGearStats UCalyxProfileComponent::Stats(bool bBow) const
{
	if (!Playing())
	{
		return FCalGearStats();
	}
	return CalyxGear::Stats(State, bBow);
}

bool UCalyxProfileComponent::AllowsSkill(bool bBow, int32 SkillIndex) const
{
	if (!Enabled())
	{
		return true;
	}
	if (!Playing())
	{
		return false;
	}
	return CalyxGear::SkillUnlocked(bBow ? State.BowXP : State.SpearXP, SkillIndex);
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

bool UCalyxProfileComponent::ServerAward(const FString& Key, const FString& Kind, uint8 Parts, TFunction<void(bool)> Finished)
{
	if (!HasOwnerAuthority() || !Playing() || Busy())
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
	FCalyxProfileStore* Store = Sub->GetStore(StoreError);
	if (!Store)
	{
		Feedback = StoreError.IsEmpty() ? TEXT("Profile storage is unavailable.") : StoreError;
		ForceOwnerNetUpdate();
		return false;
	}

	FCalProgress Candidate = State;
	const bool bBow = (OwnerChar->Weapon == ECalyxWeapon::Bow);
	FString AwardError;
	if (!CalyxGear::Award(Candidate, Kind, Parts, bBow, AwardError))
	{
		Feedback = AwardError.IsEmpty() ? TEXT("Could not claim reward.") : AwardError;
		ForceOwnerNetUpdate();
		return false;
	}
	if (!CalyxGear::IsValid(Candidate))
	{
		Feedback = TEXT("Reward validation failed.");
		ForceOwnerNetUpdate();
		return false;
	}

	bPending = true;
	Feedback.Reset();
	const uint64 Token = ++OpGeneration;
	const int32 RequestSlot = Slot;
	const FGuid RequestSession = Session;
	ForceOwnerNetUpdate();

	TSharedPtr<TFunction<void(bool)>> CallbackBox = MakeShared<TFunction<void(bool)>>(MoveTemp(Finished));
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);

	Store->Commit(RequestSlot, RequestSession, Candidate, TEXT("award"), Key,
		[WeakSelf, Token, RequestSlot, RequestSession, CallbackBox](FCalSaveResult Result)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
			{
				if (Self && IsValid(Self->GetOwner()))
				{
					const UWorld* World = Self->GetWorld();
					if (World && !World->bIsTearingDown && *CallbackBox)
					{
						(*CallbackBox)(false);
					}
				}
				return;
			}

			Self->bPending = false;
			if (Result.bOk && CalyxGear::IsValid(Result.State))
			{
				// Update committed Progress() first; integration owner reads Progress().Salvage in Finished(true).
				Self->ApplyCommittedState(Result.State);
				Self->Feedback.Reset();
				Self->ForceOwnerNetUpdate();
				if (*CallbackBox)
				{
					(*CallbackBox)(true);
				}
			}
			else
			{
				Self->Feedback = Result.Error.IsEmpty() ? TEXT("Could not save reward.") : Result.Error;
				Self->ForceOwnerNetUpdate();
				if (*CallbackBox)
				{
					(*CallbackBox)(false);
				}
			}
		});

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

	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);
	CommitCandidate(Candidate, bWear ? TEXT("equip") : TEXT("unequip"), FString(),
		[WeakSelf](bool bCommitted)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!bCommitted || !Self)
			{
				return;
			}
			if (ACalyxCharacter* Char = Self->GetOwnerCharacter())
			{
				if (Char->Weapon == ECalyxWeapon::Bow && !CalyxGear::Worn(Self->State, ECalSlot::Bow)
					&& CalyxGear::Worn(Self->State, ECalSlot::Spear))
				{
					Char->Weapon = ECalyxWeapon::Spear;
				}
				else if (Char->Weapon == ECalyxWeapon::Spear && !CalyxGear::Worn(Self->State, ECalSlot::Spear)
					&& CalyxGear::Worn(Self->State, ECalSlot::Bow))
				{
					Char->Weapon = ECalyxWeapon::Bow;
				}
			}
		});
}

void UCalyxProfileComponent::ServerSocket_Implementation(FGuid Host, FGuid Coil)
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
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

void UCalyxProfileComponent::ServerUseSalve_Implementation()
{
	FString BaseError;
	if (!ValidateServerRpc(BaseError))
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
			const bool bBow = (Char->Weapon == ECalyxWeapon::Bow);
			const FCalGearStats GearStats = Self->Stats(bBow);
			const float HealScale = FMath::Max(0.1f, GearStats.HealingScale);
			const int32 HealAmount = FMath::Max(1, FMath::RoundToInt(static_cast<float>(CalyxGear::SalveHeal) * HealScale));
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
		Store->Checkpoint(RequestSlot, RequestSession, FinalCp,
			[WeakSelf, Token, RequestSlot, RequestSession, RunConfirmedClose = MoveTemp(RunConfirmedClose)](FCalSaveResult CpResult)
			{
				UCalyxProfileComponent* Self = WeakSelf.Get();
				if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
				{
					return;
				}

				if (!CpResult.bOk)
				{
					if (CpResult.Checkpoint.Sequence > Self->CheckpointSequence)
					{
						Self->CheckpointSequence = CpResult.Checkpoint.Sequence;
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

			if (!CloseResult.bOk)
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
	bSigningOut = false;
	bSignOutCheckpointConfirmed = false;
	bPending = false;
	Session.Invalidate();

	Phase = ECalProfileStep::Choose;
	Slot = 0;
	State = FCalProgress();
	Outfit = FCalOutfit();
	Feedback.Reset();
	CheckpointSequence = 0;
	LastSafeCheckpoint = MakeDefaultSafeCheckpoint();

	if (ACalyxCharacter* OwnerChar = GetOwnerCharacter(); IsValid(OwnerChar))
	{
		if (OwnerChar->Hunt)
		{
			OwnerChar->Hunt->ServerCancelRescue(TEXT("signout"));
			OwnerChar->Hunt->Salvage = 0;
			// Phase is now Choose and Slot is 0, so ServerRefreshRights clears slot-specific rights cleanly.
			OwnerChar->Hunt->ServerRefreshRights();
		}
		if (OwnerChar->Combat)
		{
			OwnerChar->Combat->ServerResetCombat();
		}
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
	Cp.bBow = false;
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
	Clean.bBow = Loaded.bBow;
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
			LastSafeCheckpoint.bBow = (OwnerChar->Weapon == ECalyxWeapon::Bow);
		}
		else if (bAlive && !CalyxRescue::IsInFoundry(Loc))
		{
			// Keep LastSafeCheckpoint.At untouched, only refresh held weapon & positive HP in Reach.
			LastSafeCheckpoint.bBow = (OwnerChar->Weapon == ECalyxWeapon::Bow);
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

	const FVector PriorLocation = OwnerChar->GetActorLocation();
	const FRotator PriorRotation = OwnerChar->GetActorRotation();

	for (const FVector2D& CandidateXY : Candidates)
	{
		FVector Resolved = FVector::ZeroVector;
		if (!ResolveSafeGround(CandidateXY, Radius, HalfHeight, Resolved))
		{
			continue;
		}

		const FRotator Facing = FacingForSafeRestore(Resolved);
		if (!OwnerChar->TeleportTo(Resolved, Facing, /*bIsATest=*/false, /*bNoCheck=*/false))
		{
			continue;
		}

		const FVector Landed = OwnerChar->GetActorLocation();
		if (!IsSafeReachLocation(Landed, Radius) || FVector::DistSquared2D(Landed, Resolved) > 150.0 * 150.0)
		{
			OwnerChar->TeleportTo(PriorLocation, PriorRotation, /*bIsATest=*/false, /*bNoCheck=*/true);
			continue;
		}

		OutLocation = Landed;
		OutRotation = Facing;
		return true;
	}

	return false;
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
	FCalOutfit NextOutfit = CalyxGear::Outfit(State);
	NextOutfit.bActive = true;
	Outfit = NextOutfit;
	if (!IsNetMode(NM_DedicatedServer))
	{
		bPreview = false;
		ApplyConfirmedOutfit();
	}
}

void UCalyxProfileComponent::CommitCandidate(const FCalProgress& Candidate, const FString& Action, const FString& GrantKey, TFunction<void(bool)> OnResolved)
{
	UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem();
	FString StoreError;
	FCalyxProfileStore* Store = Sub ? Sub->GetStore(StoreError) : nullptr;
	if (!Store || !Sub->OwnsSlot(Slot, this) || !Session.IsValid())
	{
		Feedback = StoreError.IsEmpty() ? TEXT("Profile storage is unavailable.") : StoreError;
		ForceOwnerNetUpdate();
		if (OnResolved)
		{
			OnResolved(false);
		}
		return;
	}

	bPending = true;
	Feedback.Reset();
	const uint64 Token = ++OpGeneration;
	const int32 RequestSlot = Slot;
	const FGuid RequestSession = Session;
	ForceOwnerNetUpdate();

	TSharedPtr<TFunction<void(bool)>> CallbackBox;
	if (OnResolved) CallbackBox = MakeShared<TFunction<void(bool)>>(MoveTemp(OnResolved));
	TWeakObjectPtr<UCalyxProfileComponent> WeakSelf(this);

	Store->Commit(RequestSlot, RequestSession, Candidate, Action, GrantKey,
		[WeakSelf, Token, RequestSlot, RequestSession, CallbackBox](FCalSaveResult Result)
		{
			UCalyxProfileComponent* Self = WeakSelf.Get();
			if (!Self || !Self->IsCallbackCurrent(Token, RequestSlot, RequestSession))
			{
				return;
			}

			Self->bPending = false;
			if (Result.bOk && CalyxGear::IsValid(Result.State))
			{
				Self->ApplyCommittedState(Result.State);
				Self->Feedback.Reset();
				if (CallbackBox && *CallbackBox)
				{
					(*CallbackBox)(true);
				}
				Self->ForceOwnerNetUpdate();
			}
			else
			{
				Self->Feedback = Result.Error.IsEmpty() ? TEXT("Could not save change.") : Result.Error;
				if (CallbackBox && *CallbackBox)
				{
					(*CallbackBox)(false);
				}
				Self->ForceOwnerNetUpdate();
			}
		});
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

	// Restore active weapon & sensible vitals from the validated checkpoint.
	const bool bHasBow = (CalyxGear::Worn(State, ECalSlot::Bow) != nullptr);
	const bool bHasSpear = (CalyxGear::Worn(State, ECalSlot::Spear) != nullptr);
	const bool bUseBow = LastSafeCheckpoint.bBow ? bHasBow : !bHasSpear && bHasBow;
	OwnerChar->Weapon = bUseBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear;

	// Publish Playing before refreshing hunt rights so ACalyxCharacter::HuntGuestId() uses the active slot ID.
	Phase = ECalProfileStep::Playing;
	Feedback.Reset();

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
	++OpGeneration;
	bPending = false;

	const int32 ClosingSlot = Slot;
	const FGuid ClosingSession = Session;
	const bool bWasPlaying = (Phase == ECalProfileStep::Playing);
	const bool bNeedCheckpoint = bSaveFinalCheckpoint && bWasPlaying && !bSignOutCheckpointConfirmed;

	bSigningOut = false;
	bSignOutCheckpointConfirmed = false;
	Session.Invalidate();

	if (ClosingSlot >= MinProfileSlot && ClosingSlot <= MaxProfileSlot)
	{
		if (UCalyxProfileWorldSubsystem* Sub = GetProfileSubsystem())
		{
			if (ClosingSession.IsValid())
			{
				FString StoreError;
				if (FCalyxProfileStore* Store = Sub->GetStore(StoreError))
				{
					if (bNeedCheckpoint)
					{
						const FCalCheckpoint FinalCp = BuildCheckpointForSave();
						Store->Checkpoint(ClosingSlot, ClosingSession, FinalCp);
					}
					Store->Close(ClosingSlot, ClosingSession);
				}
			}
			Sub->ReleaseSlot(ClosingSlot, this);
		}
	}
}

void UCalyxProfileComponent::ServerCloseForWorldShutdown()
{
	StopCheckpointTimer();
	++OpGeneration;
	bPending = false;

	const int32 ClosingSlot = Slot;
	const FGuid ClosingSession = Session;
	const bool bWasPlaying = (Phase == ECalProfileStep::Playing);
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
					const FCalCheckpoint FinalCp = BuildCheckpointForSave();
					Store->Checkpoint(ClosingSlot, ClosingSession, FinalCp);
				}
				Store->Close(ClosingSlot, ClosingSession);
			}
		}
	}
}
