#include "CalyxActionMap.h"

#include "CoreGlobals.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreMisc.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	FORCEINLINE bool IsValidBindIndex(int32 Index)
	{
		return Index >= 0 && Index < FCalyxActionMap::ActionCount;
	}

	FORCEINLINE uint32 BindBit(int32 Index)
	{
		return 1u << static_cast<uint32>(Index);
	}

	FKey ResolveDesiredKey(const FCalPreferences* Prefs, ECalBind Action)
	{
		if (!Prefs)
		{
			return CalyxActions::DefaultKey(Action);
		}
		const FKey Configured = Prefs->Key(Action);
		return CalyxActions::IsMappableKey(Configured) ? Configured : FKey();
	}
}

namespace CalyxActions
{
	FKey DefaultKey(ECalBind Action)
	{
		switch (Action)
		{
		case ECalBind::Forward:   return EKeys::W;
		case ECalBind::Back:      return EKeys::S;
		case ECalBind::Left:      return EKeys::A;
		case ECalBind::Right:     return EKeys::D;
		case ECalBind::Walk:      return EKeys::X;
		case ECalBind::Sprint:    return EKeys::LeftShift;
		case ECalBind::Jump:      return EKeys::E;
		case ECalBind::Dodge:     return EKeys::SpaceBar;
		case ECalBind::Slide:     return EKeys::LeftControl;
		case ECalBind::Primary:   return EKeys::LeftMouseButton;
		case ECalBind::Aim:       return EKeys::RightMouseButton;
		case ECalBind::Swap:      return EKeys::Q;
		case ECalBind::First:     return EKeys::One;
		case ECalBind::Second:    return EKeys::Two;
		case ECalBind::Third:     return EKeys::Three;
		case ECalBind::Fourth:    return EKeys::Four;
		case ECalBind::Salve:     return EKeys::Five;
		case ECalBind::Interact:  return EKeys::F;
		case ECalBind::Character: return EKeys::C;
		case ECalBind::Inventory: return EKeys::I;
		case ECalBind::Names:     return EKeys::H;
		case ECalBind::Journal:   return EKeys::J;
		case ECalBind::Map:       return EKeys::M;
		case ECalBind::Workshop:  return EKeys::B;
		default:                  return FKey();
		}
	}

	bool IsMappableKey(FKey Key)
	{
		if (!Key.IsValid() || Key == EKeys::AnyKey)
		{
			return false;
		}
		// Desktop keyboard and mouse digital inputs only (excludes analog axes, gamepad, touch, gesture, virtual).
		if (!Key.IsDigital() || Key.IsGamepadKey() || Key.IsTouch() || Key.IsGesture() || Key.IsVirtual() || Key.IsDeprecated())
		{
			return false;
		}
		return Key.IsBindableToActions();
	}

	bool IsReservedKey(FKey Key)
	{
		if (!Key.IsValid())
		{
			return true;
		}
		return Key == EKeys::Escape
			|| Key == EKeys::Tab
			|| Key == EKeys::Enter
			|| Key == EKeys::LeftAlt
			|| Key == EKeys::RightAlt
			|| Key == EKeys::LeftCommand
			|| Key == EKeys::RightCommand
			|| Key == EKeys::P
			|| Key == EKeys::F1
			|| Key == EKeys::F4
			|| Key == EKeys::F5
			|| Key == EKeys::Home
			|| Key == EKeys::Pause
			|| Key == EKeys::CapsLock
			|| Key == EKeys::NumLock
			|| Key == EKeys::ScrollLock
			|| Key == EKeys::Tilde;
	}

	bool Down(const APlayerController& PC, const FCalyxActionMap* Map, const FCalPreferences* Prefs, ECalBind Action)
	{
		if (Map)
		{
			return Map->IsDown(PC, Action);
		}
		const FKey Key = ResolveDesiredKey(Prefs, Action);
		return Key.IsValid() && PC.IsInputKeyDown(Key);
	}

	bool Pressed(const APlayerController& PC, const FCalyxActionMap* Map, const FCalPreferences* Prefs, ECalBind Action)
	{
		if (Map)
		{
			return Map->WasPressed(PC, Action);
		}
		const FKey Key = ResolveDesiredKey(Prefs, Action);
		return Key.IsValid() && PC.WasInputKeyJustPressed(Key);
	}

	bool Released(const APlayerController& PC, const FCalyxActionMap* Map, const FCalPreferences* Prefs, ECalBind Action)
	{
		if (Map)
		{
			return Map->WasReleased(PC, Action);
		}
		const FKey Key = ResolveDesiredKey(Prefs, Action);
		return Key.IsValid() && PC.WasInputKeyJustReleased(Key);
	}
}

FCalyxActionMap::FCalyxActionMap()
{
	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		AppliedKeys[Index] = CalyxActions::DefaultKey(static_cast<ECalBind>(Index));
	}
}

FCalyxActionMap::~FCalyxActionMap()
{
	Shutdown();
}

bool FCalyxActionMap::ShouldUseEnhanced(const APlayerController& PC) const
{
	if (!PC.IsLocalController() || PC.IsNetMode(NM_DedicatedServer) || IsRunningDedicatedServer())
	{
		return false;
	}
	const TCHAR* CmdLine = FCommandLine::Get();
	if (FParse::Param(CmdLine, TEXT("HuntTest")) || FParse::Param(CmdLine, TEXT("CalyxPilot")))
	{
		return false;
	}
	return true;
}

void FCalyxActionMap::Initialize(APlayerController& PC, const FCalPreferences* Prefs)
{
	if (bInitialized && OwnerController.Get() == &PC)
	{
		SyncBindings(PC, Prefs);
		return;
	}

	Shutdown();

	OwnerController = &PC;
	bInitialized = true;
	bAllowEnhanced = ShouldUseEnhanced(PC);
	CopyKeysFrom(Prefs);

	if (bAllowEnhanced)
	{
		AttachEnhanced(PC, Prefs);
	}
}

void FCalyxActionMap::Shutdown()
{
	DetachEnhanced();

	Context = nullptr;
	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		Actions[Index] = nullptr;
	}

	OwnerController.Reset();
	ClearState();
	bInitialized = false;
	bAllowEnhanced = false;
}

void FCalyxActionMap::BeginFrame(APlayerController& PC, const FCalPreferences* Prefs)
{
	// Always clear single-frame edge latches before PlayerInput::ProcessInputStack runs delegates.
	PressedMask = 0;
	ReleasedMask = 0;

	if (!bInitialized || OwnerController.Get() != &PC)
	{
		Initialize(PC, Prefs);
		return;
	}

	SyncBindings(PC, Prefs);
}

bool FCalyxActionMap::SyncBindings(APlayerController& PC, const FCalPreferences* Prefs)
{
	if (!bInitialized || OwnerController.Get() != &PC)
	{
		Initialize(PC, Prefs);
		return true;
	}

	if (!bAllowEnhanced)
	{
		if (HasKeyChanges(Prefs))
		{
			CopyKeysFrom(Prefs);
			ClearState();
			return true;
		}
		return false;
	}

	ULocalPlayer* LP = PC.GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	UEnhancedInputComponent* IC = Cast<UEnhancedInputComponent>(PC.InputComponent);
	UEnhancedPlayerInput* EPI = Cast<UEnhancedPlayerInput>(PC.PlayerInput);

	const bool bEnhancedReady = (Sub != nullptr) && (IC != nullptr) && (EPI != nullptr) && (Sub->GetPlayerInput() == EPI);
	if (!bEnhancedReady)
	{
		if (bEnhancedActive)
		{
			DetachEnhanced();
		}
		if (HasKeyChanges(Prefs))
		{
			CopyKeysFrom(Prefs);
			ClearState();
			return true;
		}
		return false;
	}

	// Re-attach if subsystem or input component changed (e.g. late ReceivedPlayer or travel).
	if (!bEnhancedActive || !bContextAdded || AppliedSubsystem.Get() != Sub || BoundInputComponent.Get() != IC)
	{
		return AttachEnhanced(PC, Prefs);
	}

	// Steady-state hot path: plain 20-key array check, zero allocations.
	if (!HasKeyChanges(Prefs))
	{
		return false;
	}

	CopyKeysFrom(Prefs);
	ApplyMappings(*Sub, /*bContextAlreadyAdded=*/true);
	ClearState();
	return true;
}

void FCalyxActionMap::ClearState()
{
	DownMask = 0;
	PressedMask = 0;
	ReleasedMask = 0;
}

bool FCalyxActionMap::IsDown(const APlayerController& PC, ECalBind Action) const
{
	const int32 Index = static_cast<int32>(Action);
	if (!IsValidBindIndex(Index))
	{
		return false;
	}
	if (bEnhancedActive)
	{
		return (DownMask & BindBit(Index)) != 0u;
	}
	const FKey& Key = AppliedKeys[Index];
	return Key.IsValid() && PC.IsInputKeyDown(Key);
}

bool FCalyxActionMap::WasPressed(const APlayerController& PC, ECalBind Action) const
{
	const int32 Index = static_cast<int32>(Action);
	if (!IsValidBindIndex(Index))
	{
		return false;
	}
	if (bEnhancedActive)
	{
		return (PressedMask & BindBit(Index)) != 0u;
	}
	const FKey& Key = AppliedKeys[Index];
	return Key.IsValid() && PC.WasInputKeyJustPressed(Key);
}

bool FCalyxActionMap::WasReleased(const APlayerController& PC, ECalBind Action) const
{
	const int32 Index = static_cast<int32>(Action);
	if (!IsValidBindIndex(Index))
	{
		return false;
	}
	if (bEnhancedActive)
	{
		return (ReleasedMask & BindBit(Index)) != 0u;
	}
	const FKey& Key = AppliedKeys[Index];
	return Key.IsValid() && PC.WasInputKeyJustReleased(Key);
}

FVector2D FCalyxActionMap::MoveAxes(const APlayerController& PC) const
{
	const double Forward = (IsDown(PC, ECalBind::Forward) ? 1.0 : 0.0) - (IsDown(PC, ECalBind::Back) ? 1.0 : 0.0);
	const double Right = (IsDown(PC, ECalBind::Right) ? 1.0 : 0.0) - (IsDown(PC, ECalBind::Left) ? 1.0 : 0.0);
	return FVector2D(Forward, Right);
}

FKey FCalyxActionMap::KeyFor(ECalBind Action) const
{
	const int32 Index = static_cast<int32>(Action);
	return IsValidBindIndex(Index) ? AppliedKeys[Index] : FKey();
}

const UInputAction* FCalyxActionMap::GetInputAction(ECalBind Action) const
{
	const int32 Index = static_cast<int32>(Action);
	return IsValidBindIndex(Index) ? Actions[Index].Get() : nullptr;
}

void FCalyxActionMap::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Context);
	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		Collector.AddReferencedObject(Actions[Index]);
	}
}

FString FCalyxActionMap::GetReferencerName() const
{
	return TEXT("FCalyxActionMap");
}

bool FCalyxActionMap::EnsureTransientAssets()
{
	UPackage* TransientPkg = GetTransientPackage();
	if (!TransientPkg)
	{
		return false;
	}

	if (!IsValid(Context))
	{
		Context = NewObject<UInputMappingContext>(TransientPkg, NAME_None, RF_Transient);
		if (!Context)
		{
			return false;
		}
	}

	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		if (!IsValid(Actions[Index]))
		{
			UInputAction* Act = NewObject<UInputAction>(TransientPkg, NAME_None, RF_Transient);
			if (!Act)
			{
				return false;
			}
			Act->ValueType = EInputActionValueType::Boolean;
			Act->bConsumeInput = true;
			Act->bConsumesActionAndAxisMappings = false;
			Act->bTriggerWhenPaused = false;
			Actions[Index] = Act;
		}
	}

	return true;
}

bool FCalyxActionMap::AttachEnhanced(APlayerController& PC, const FCalPreferences* Prefs)
{
	DetachEnhanced();

	ULocalPlayer* LP = PC.GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	UEnhancedInputComponent* IC = Cast<UEnhancedInputComponent>(PC.InputComponent);
	UEnhancedPlayerInput* EPI = Cast<UEnhancedPlayerInput>(PC.PlayerInput);

	if (!Sub || !IC || !EPI || Sub->GetPlayerInput() != EPI)
	{
		return false;
	}

	if (!EnsureTransientAssets())
	{
		return false;
	}

	CopyKeysFrom(Prefs);

	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		const UInputAction* Action = Actions[Index].Get();
		const int32 BaseSlot = Index * EventsPerAction;

		BindingHandles[BaseSlot + 0] = IC->BindActionValueLambda(
			Action,
			ETriggerEvent::Started,
			[this, Index](const FInputActionValue&) { OnActionStarted(Index); }).GetHandle();

		BindingHandles[BaseSlot + 1] = IC->BindActionValueLambda(
			Action,
			ETriggerEvent::Triggered,
			[this, Index](const FInputActionValue&) { OnActionTriggered(Index); }).GetHandle();

		BindingHandles[BaseSlot + 2] = IC->BindActionValueLambda(
			Action,
			ETriggerEvent::Completed,
			[this, Index](const FInputActionValue&) { OnActionCompleted(Index); }).GetHandle();

		BindingHandles[BaseSlot + 3] = IC->BindActionValueLambda(
			Action,
			ETriggerEvent::Canceled,
			[this, Index](const FInputActionValue&) { OnActionCanceled(Index); }).GetHandle();
	}

	BoundInputComponent = IC;
	AppliedSubsystem = Sub;
	ApplyMappings(*Sub, /*bContextAlreadyAdded=*/false);
	bContextAdded = true;
	bEnhancedActive = true;
	ClearState();
	return true;
}

void FCalyxActionMap::DetachEnhanced()
{
	UnbindInputComponent();

	if (!GExitPurge && bContextAdded && IsValid(Context))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Sub = AppliedSubsystem.Get())
		{
			FModifyContextOptions Opts;
			Opts.bIgnoreAllPressedKeysUntilRelease = true;
			Opts.bForceImmediately = true;
			Opts.bNotifyUserSettings = false;
			Sub->RemoveMappingContext(Context, Opts);
		}
	}

	AppliedSubsystem.Reset();
	bContextAdded = false;
	bEnhancedActive = false;
	ClearState();
}

void FCalyxActionMap::UnbindInputComponent()
{
	if (!GExitPurge)
	{
		if (UEnhancedInputComponent* IC = BoundInputComponent.Get())
		{
			for (int32 Slot = 0; Slot < TotalBindingSlots; ++Slot)
			{
				if (BindingHandles[Slot] != 0u)
				{
					IC->RemoveBindingByHandle(BindingHandles[Slot]);
				}
			}
		}
	}

	for (int32 Slot = 0; Slot < TotalBindingSlots; ++Slot)
	{
		BindingHandles[Slot] = 0u;
	}
	BoundInputComponent.Reset();
}

bool FCalyxActionMap::HasKeyChanges(const FCalPreferences* Prefs) const
{
	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		const FKey Desired = ResolveDesiredKey(Prefs, static_cast<ECalBind>(Index));
		if (AppliedKeys[Index] != Desired)
		{
			return true;
		}
	}
	return false;
}

void FCalyxActionMap::CopyKeysFrom(const FCalPreferences* Prefs)
{
	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		AppliedKeys[Index] = ResolveDesiredKey(Prefs, static_cast<ECalBind>(Index));
	}
}

void FCalyxActionMap::ApplyMappings(UEnhancedInputLocalPlayerSubsystem& Subsystem, bool bContextAlreadyAdded)
{
	if (!IsValid(Context))
	{
		return;
	}

	Context->UnmapAll();
	for (int32 Index = 0; Index < ActionCount; ++Index)
	{
		if (IsValid(Actions[Index]) && CalyxActions::IsMappableKey(AppliedKeys[Index]))
		{
			Context->MapKey(Actions[Index].Get(), AppliedKeys[Index]);
		}
	}

	FModifyContextOptions Opts;
	Opts.bIgnoreAllPressedKeysUntilRelease = true;
	Opts.bForceImmediately = true;
	Opts.bNotifyUserSettings = false;

	if (!bContextAlreadyAdded)
	{
		Subsystem.AddMappingContext(Context, MappingPriority, Opts);
	}
	else
	{
		// Use standard Rebuild (not RebuildWithFlush) so UE 5.9 preserves bIgnoreAllPressedKeysUntilRelease for new mappings.
		Subsystem.RequestRebuildControlMappings(Opts, EInputMappingRebuildType::Rebuild);
	}

	++RebuildCount;
}

void FCalyxActionMap::OnActionStarted(int32 Index)
{
	const uint32 Bit = BindBit(Index);
	PressedMask |= Bit;
	DownMask |= Bit;
}

void FCalyxActionMap::OnActionTriggered(int32 Index)
{
	DownMask |= BindBit(Index);
}

void FCalyxActionMap::OnActionCompleted(int32 Index)
{
	const uint32 Bit = BindBit(Index);
	// Only emit a release edge if the action was actively down (prevents phantom releases after FlushPressedKeys / ClearState).
	if ((DownMask & Bit) != 0u)
	{
		DownMask &= ~Bit;
		ReleasedMask |= Bit;
	}
}

void FCalyxActionMap::OnActionCanceled(int32 Index)
{
	DownMask &= ~BindBit(Index);
}
