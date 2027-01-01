#include "CalyxDebugComponent.h"
#include "Calyx.h"
#include "BellowBull.h"
#include "CalyxCharacter.h"
#include "CalyxCombatComponent.h"
#include "CalyxDebugPanel.h"
#include "CalyxDebugProfile.h"
#include "CalyxMachineLevels.h"
#include "CalyxWorld.h"
#include "CalyxValley.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "HuntPlayerComponent.h"
#include "Net/UnrealNetwork.h"
#include "ReachMachine.h"
#include "ReachTraversal.h"
#include "ScrapHound.h"
#include "WestReach.h"

namespace
{
constexpr float FastScale = 3.f;
constexpr double TravelSearchCm = 6000.0;
const FName FastId(TEXT("world.fast"));
const FName DamageId(TEXT("character.damage"));
const FName StaminaId(TEXT("character.stamina"));
const FName CooldownsId(TEXT("character.cooldowns"));

template <class F>
void ForEachMachine(UWorld& World, F&& Do)
{
	for (TActorIterator<AScrapHound> It(&World); It; ++It) Do(**It, It->IsAsleep());
	for (TActorIterator<AReachMachine> It(&World); It; ++It) Do(**It, It->IsAsleep());
	for (TActorIterator<ABellowBull> It(&World); It; ++It) Do(**It, false);
}
}

UCalyxDebugComponent::UCalyxDebugComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

void UCalyxDebugComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UCalyxDebugComponent, bAllowed, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxDebugComponent, Values, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UCalyxDebugComponent, Rate, COND_OwnerOnly);
}

void UCalyxDebugComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Panel.Reset();
	Super::EndPlay(Reason);
}

UCalyxDebugComponent* UCalyxDebugComponent::Of(const AActor* Pawn)
{
	const APawn* As = Cast<APawn>(Pawn);
	const AActor* Holder = As ? As->GetController() : Pawn;
	return Holder ? Holder->FindComponentByClass<UCalyxDebugComponent>() : nullptr;
}

ACalyxController* UCalyxDebugComponent::Player() const { return Cast<ACalyxController>(GetOwner()); }

ACalyxCharacter* UCalyxDebugComponent::Seeker() const
{
	const ACalyxController* PC = Player();
	return PC ? Cast<ACalyxCharacter>(PC->GetPawn()) : nullptr;
}

float UCalyxDebugComponent::Value(FName Id) const
{
	const FCalyxDebugRegistry& All = FCalyxDebugRegistry::Get();
	const int32 At = All.IndexOf(Id);
	if (At == INDEX_NONE) return 0.f;
	const FCalDebugAction& Row = All.Rows()[At];
	// Without the row's own reader the server remembers what it was given, and answers from there at once.
	if (GetOwner() && GetOwner()->HasAuthority()) return Row.Read ? Row.Read(*this) : Remembered(Row);
	return Values.IsValidIndex(At) ? Values[At] : Row.Default;
}

float UCalyxDebugComponent::DamageScale() const
{
	static constexpr float Scales[] = { 1.f, 2.f, 5.f, 20.f };
	return Scales[FMath::Clamp(FMath::RoundToInt(Value(DamageId)), 0, int32(UE_ARRAY_COUNT(Scales)) - 1)];
}

FString UCalyxDebugComponent::MarkText() const
{
	FString Text;
	for (const FCalDebugAction& Row : FCalyxDebugRegistry::Get().Rows())
	{
		if (Row.Mark.IsEmpty()) continue;
		const float Now = Value(Row.Id);
		if (FMath::IsNearlyEqual(Now, Row.Default)) continue;
		if (!Text.IsEmpty()) Text += TEXT("  \u00b7  ");
		Text += Row.Kind == ECalDebugKind::Toggle || Row.Kind == ECalDebugKind::Button ? Row.Mark : Row.Mark + TEXT(" ") + Row.Text(Now);
	}
	return Text;
}

// ---------------------------------------------------------------- requests

void UCalyxDebugComponent::ServerRun_Implementation(FName Id, float InValue) { Execute(CalyxDebug::Access(), Id, InValue); }

void UCalyxDebugComponent::ServerWatch_Implementation(bool bOpen) { bWatched = bOpen; NextShow = 0; }

void UCalyxDebugComponent::Execute(CalyxDebug::EAccess Access, FName Id, float InValue)
{
	ACalyxController* PC = Player();
	if (!PC || !PC->HasAuthority()) return;

	const auto Say = [Weak = TWeakObjectPtr<UCalyxDebugComponent>(this), Id](bool bOk, const FString& Text)
	{
		UCalyxDebugComponent* Self = Weak.Get();
		if (!Self) return;
		Self->Answer = Text;
		Self->bAnswerOk = bOk;
		if (bOk) UE_LOG(LogCalyx, Display, TEXT("Debug menu: %s: %s"), *Id.ToString(), *Text);
		Self->ShowValues();
		const AActor* Owner = Self->GetOwner();
		if (Self->GetIsReplicated() && Owner && Owner->GetWorld() && !Owner->GetWorld()->bIsTearingDown && Owner->HasActorBegunPlay()) Self->ClientAnswer(Id, bOk, Text);
	};

	// Who, then what, then the value. Nothing the client sent is used before all three have passed.
	if (!CalyxDebug::Admits(Access, *PC))
	{
		UE_LOG(LogCalyx, Warning, TEXT("Debug menu: refused %s. Debug is not on for this player."), *Id.ToString());
		Say(false, TEXT("Debug is not on for you."));
		return;
	}
	FString Error;
	const FCalDebugAction* Row = FCalyxDebugRegistry::Get().Check(Id, InValue, Error);
	if (!Row)
	{
		UE_LOG(LogCalyx, Warning, TEXT("Debug menu: refused %s. %s"), *Id.ToString(), *Error);
		Say(false, Error);
		return;
	}
	if (!Row->Run)
	{
		Remember(Id, InValue);
		Say(true, Row->Label + TEXT(": ") + Row->Text(InValue));
		return;
	}
	ACalyxCharacter* Who = Seeker();
	if (!Who)
	{
		Say(false, TEXT("You are not in the world yet."));
		return;
	}
	Row->Run(FCalDebugCall{ *this, *PC, *Who, InValue, Say });
}

void UCalyxDebugComponent::ClientAnswer_Implementation(FName Id, bool bOk, const FString& Text)
{
	Answer = Text;
	bAnswerOk = bOk;
	if (Panel) Panel->Answered(Id, bOk, Text);
}

void UCalyxDebugComponent::ShowValues()
{
	const TConstArrayView<FCalDebugAction> Rows = FCalyxDebugRegistry::Get().Rows();
	Values.SetNumZeroed(Rows.Num());
	for (int32 I = 0; I < Rows.Num(); ++I) Values[I] = Rows[I].Read ? Rows[I].Read(*this) : Remembered(Rows[I]);
}

// ---------------------------------------------------------------- what stays on

void UCalyxDebugComponent::TickComponent(float Dt, ELevelTick Type, FActorComponentTickFunction* Function)
{
	Super::TickComponent(Dt, Type, Function);
	const ACalyxController* PC = Player();
	const UWorld* World = GetWorld();
	if (!PC || !World) return;
	if (PC->HasAuthority() && World->GetTimeSeconds() >= NextShow)
	{
		NextShow = World->GetTimeSeconds() + (bWatched ? .25 : 1.);
		ShowValues();
	}
	if (ACalyxCharacter* Who = Seeker())
	{
		if (PC->HasAuthority()) KeepRefilled(*Who);
		KeepFast(*Who);
	}
}

void UCalyxDebugComponent::KeepRefilled(ACalyxCharacter& Who) const
{
	const bool bStamina = IsOn(StaminaId), bCooldowns = IsOn(CooldownsId);
	if ((bStamina || bCooldowns) && Who.Combat) FCalyxDebugAccess::Refill(*Who.Combat, bStamina, bCooldowns);
}

// The owner's own machine predicts movement, so both it and the server have to agree on the speed.
void UCalyxDebugComponent::KeepFast(ACalyxCharacter& Who)
{
	const bool bFast = IsOn(FastId);
	if (!bFast && !bFastApplied) return;
	// Dodges, lunges and shares of walking speed are set elsewhere. This only ever stretches the two plain speeds.
	Who.GetCharacterMovement()->MaxWalkSpeed = (Who.bSprinting ? 735.f : 550.f) * (bFast ? FastScale : 1.f);
	bFastApplied = bFast;
}

// ---------------------------------------------------------------- travel

bool UCalyxDebugComponent::TravelTo(const FTransform& Stand, FString& OutError)
{
	ACalyxCharacter* Who = Seeker();
	ACalyxController* PC = Player();
	if (!Who || !PC || !Who->CanAct() || Who->Hunt->IsDefeated())
	{
		OutError = TEXT("You are down. Refill your health first.");
		return false;
	}
	const FRotator Facing(0., Stand.Rotator().Yaw, 0.);
	Who->SetSprinting(false);
	Who->SetAiming(false);
	Who->StopJumping();
	Who->Combat->CancelInput();
	UCharacterMovementComponent* Move = Who->GetCharacterMovement();
	Move->StopMovementImmediately();
	if (!Who->TeleportTo(Stand.GetLocation(), Facing, false, false))
	{
		OutError = TEXT("Something is standing there.");
		return false;
	}
	Move->StopMovementImmediately();
	const FRotator View(-8., Facing.Yaw, 0.);
	PC->SetControlRotation(View);
	PC->ClientSetRotation(View);
	ClientArrived(View);
	return true;
}

bool UCalyxDebugComponent::Travel(const FVector2D& To, FString& OutError)
{
	const ACalyxCharacter* Who = Seeker();
	UWorld* World = GetWorld();
	if (!Who || !World)
	{
		OutError = TEXT("You are not in the world yet.");
		return false;
	}
	// A place on the plan is often the middle of a building or a lake. The roads are open by design, so arrive at the nearest point of one.
	TArray<FVector2D> Spots;
	for (const Valley::FRoad& Road : Valley::Roads())
	{
		for (int32 I = 0; I + 1 < Road.Points.Num(); ++I)
		{
			const FVector2D A = Road.Points[I], B = Road.Points[I + 1];
			const int32 Steps = FMath::Clamp(FMath::CeilToInt((B - A).Size() / 400.), 1, 64);
			for (int32 S = 0; S <= Steps; ++S)
			{
				const FVector2D P = FMath::Lerp(A, B, double(S) / Steps);
				if (FVector2D::DistSquared(P, To) < FMath::Square(TravelSearchCm)) Spots.Add(P);
			}
		}
	}
	for (int32 Ring = 0; Ring <= 12; ++Ring)
		for (int32 I = 0; I < (Ring ? 8 : 1); ++I) Spots.Add(To + FVector2D(FMath::Cos(I * UE_PI / 4), FMath::Sin(I * UE_PI / 4)) * Ring * 300.);
	Spots.Sort([&To](const FVector2D& A, const FVector2D& B) { return FVector2D::DistSquared(A, To) < FVector2D::DistSquared(B, To); });

	float Radius = 38.f, Half = 92.f;
	Who->GetCapsuleComponent()->GetScaledCapsuleSize(Radius, Half);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CalyxDebugTravel), false, Who);
	for (const FVector2D& P : Spots)
	{
		if (!Valley::Contains(P, 200.) && !WestReach::Contains(P, 200.)) continue;
		const double Ground = ReachTraversal::SurfaceZ(P);
		// The first thing under the open sky has to be the ground itself, not a roof, a tree or a ruin.
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, FVector(P, Ground + 4000.), FVector(P, Ground - 300.), ECC_Visibility, Query)
			|| FMath::Abs(Hit.ImpactPoint.Z - Ground) > 60. || Hit.ImpactNormal.Z < .8) continue;
		const FVector At = Hit.ImpactPoint + FVector(0, 0, Half + 4.);
		if (World->OverlapBlockingTestByChannel(At + FVector(0, 0, 20), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius + 20.f, Half), Query)) continue;
		const double Yaw = FVector2D::DistSquared(P, To) > 100. * 100. ? FMath::RadiansToDegrees(FMath::Atan2(To.Y - P.Y, To.X - P.X)) : Who->GetActorRotation().Yaw;
		if (TravelTo(FTransform(FRotator(0., Yaw, 0.), At), OutError)) return true;
		if (!Who->CanAct()) return false;
	}
	OutError = TEXT("There is no open ground there.");
	return false;
}

void UCalyxDebugComponent::ClientArrived_Implementation(FRotator View)
{
	ACalyxCharacter* Who = Seeker();
	ACalyxController* PC = Player();
	if (!Who || !PC) return;
	Who->GetCharacterMovement()->StopMovementImmediately();
	PC->SetControlRotation(View);
	if (PC->PlayerCameraManager) PC->PlayerCameraManager->SetGameCameraCutThisFrame();
}

// ---------------------------------------------------------------- owning client

bool UCalyxDebugComponent::HandleInput(ACalyxController& Controller, float Dt, bool bOtherPanel)
{
	if (!Panel) Panel = MakeShared<FCalyxDebugPanel>(*this);
	return Panel->HandleInput(Controller, Dt, bOtherPanel);
}

bool UCalyxDebugComponent::IsMenuOpen() const { return Panel && Panel->IsOpen(); }

// ---------------------------------------------------------------- the world

bool UCalyxDebugSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return IsWanted(CalyxDebug::Access()) && Super::ShouldCreateSubsystem(Outer);
}

UCalyxDebugSubsystem* UCalyxDebugSubsystem::Get(const UActorComponent& Component)
{
	const UWorld* World = Component.GetWorld();
	return World ? World->GetSubsystem<UCalyxDebugSubsystem>() : nullptr;
}

void UCalyxDebugSubsystem::Tick(float Dt)
{
	Super::Tick(Dt);
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !World->HasBegunPlay()) return;

	const double Now = FPlatformTime::Seconds();
	++RateFrames;
	if (RateFrom == 0) { RateFrom = Now; RateFrames = 0; }
	else if (Now - RateFrom >= 1.)
	{
		Rate = float(RateFrames / (Now - RateFrom));
		RateFrom = Now;
		RateFrames = 0;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		ACalyxController* PC = Cast<ACalyxController>(It->Get());
		if (!PC || !PC->HasActorBegunPlay()) continue;
		UCalyxDebugComponent* Debug = PC->FindComponentByClass<UCalyxDebugComponent>();
		if (!Debug)
		{
			Debug = NewObject<UCalyxDebugComponent>(PC, TEXT("CalyxDebug"));
			Debug->SetAllowed(CalyxDebug::Admits(CalyxDebug::Access(), *PC));
			Debug->RegisterComponent();
			Debug->ShowValues();
			UE_LOG(LogCalyx, Display, TEXT("Debug menu: %s for %s"), Debug->IsAllowed() ? TEXT("on") : TEXT("refused"), *PC->GetName());
		}
		Debug->Rate = FMath::RoundToFloat(Rate);
	}
	if (bFrozen) HoldStill();
}

void UCalyxDebugSubsystem::Freeze(bool bNow)
{
	bFrozen = bNow;
	if (bFrozen) HoldStill();
	else ForEachMachine(*GetWorld(), [](AActor& Machine, bool bAsleep) { Machine.SetActorTickEnabled(!bAsleep); });
}

// The valley wakes a machine whenever somebody comes near, so this is asked again every frame.
void UCalyxDebugSubsystem::HoldStill()
{
	ForEachMachine(*GetWorld(), [](AActor& Machine, bool) { if (Machine.IsActorTickEnabled()) Machine.SetActorTickEnabled(false); });
}

AActor* UCalyxDebugSubsystem::SpawnMachine(const ACalyxCharacter& By, int32 Kind, int32 Level, int32 Tier, FString& OutError)
{
	UWorld* World = GetWorld();
	Spawned.RemoveAll([](const TWeakObjectPtr<AActor>& It) { return !It.IsValid(); });
	if (Spawned.Num() >= MaxSpawned)
	{
		OutError = FString::Printf(TEXT("%d machines from this menu are out already. Remove some first."), MaxSpawned);
		return nullptr;
	}
	FCalMachineSetup Setup;
	Setup.Kind = ECalMachine(Kind);
	Setup.Level = Level;
	Setup.Tier = ECalTier(Tier);
	const float Body = (Setup.Kind == ECalMachine::Fanear ? 108.f : 120.f) * CalyxMachines::Tier(Setup.Tier).Size;
	const double Yaw = By.GetControlRotation().Yaw;
	const FVector2D Me(By.GetActorLocation());
	for (const double Ahead : { 700., 900., 1100., 1400. })
	{
		for (const double Aside : { 0., 25., -25., 50., -50. })
		{
			const double Turn = FMath::DegreesToRadians(Yaw + Aside);
			const FVector At = WestReach::Feet(Me + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * Ahead);
			// Near the Seeker's own height too: in the Foundry and indoors the valley's ground is somewhere else.
			if (FMath::Abs(At.Z + 92. - By.GetActorLocation().Z) > 500.) continue;
			if (World->OverlapBlockingTestByChannel(At + FVector(0, 0, Body + 32.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(Body))) continue;
			const FTransform Stand(FRotator(0, Yaw + 180., 0), At);
			const auto Make = [&]<class T>(T*) -> AActor*
			{
				T* Machine = World->SpawnActorDeferred<T>(T::StaticClass(), Stand, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				if (!Machine) return nullptr;
				Machine->Configure(Setup);
				Machine->FinishSpawning(Stand);
				return Machine;
			};
			AActor* Made = Setup.Kind == ECalMachine::Hound ? Make(static_cast<AScrapHound*>(nullptr)) : Make(static_cast<AReachMachine*>(nullptr));
			if (Made) Spawned.Add(Made);
			else OutError = TEXT("The machine did not spawn.");
			return Made;
		}
	}
	OutError = TEXT("There is no open ground in front of you.");
	return nullptr;
}

int32 UCalyxDebugSubsystem::RemoveMachines(const FVector& Around, float RadiusCm)
{
	TArray<AActor*> Near;
	ForEachMachine(*GetWorld(), [&](AActor& Machine, bool)
	{
		if (!Machine.IsA<ABellowBull>() && FVector::DistSquared2D(Machine.GetActorLocation(), Around) <= FMath::Square(RadiusCm)) Near.Add(&Machine);
	});
	for (AActor* Machine : Near) Machine->Destroy();
	return Near.Num();
}

int32 UCalyxDebugSubsystem::ResetMachines()
{
	int32 Count = 0;
	for (TActorIterator<AScrapHound> It(GetWorld()); It; ++It, ++Count) It->ServerResetEncounter();
	for (TActorIterator<AReachMachine> It(GetWorld()); It; ++It, ++Count) It->ServerResetEncounter();
	for (TActorIterator<ABellowBull> It(GetWorld()); It; ++It, ++Count) It->ServerResetEncounter();
	return Count;
}
