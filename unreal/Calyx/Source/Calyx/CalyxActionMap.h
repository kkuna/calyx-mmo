#pragma once

#include "CoreMinimal.h"
#include "CalyxPreferences.h"
#include "InputCoreTypes.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectPtr.h"

class APlayerController;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;
class FCalyxActionMap;

namespace CalyxActions
{
	// Built-in desktop keyboard/mouse default for each remappable gameplay binding.
	FKey DefaultKey(ECalBind Action);

	// True for valid desktop keyboard/mouse digital inputs (rejects gamepad, touch, gesture, analog axes, AnyKey).
	bool IsMappableKey(FKey Key);

	// Keys reserved for OS/desktop focus, menus, chat, social roster, HUD help, reconnect, or trail reset.
	// Recommended filter for FCalPreferences::Rebind so built-in shortcuts cannot be shadowed.
	bool IsReservedKey(FKey Key);

	// Unified query helpers. Use Enhanced Input via Map when active; otherwise fall back to Prefs/default raw keys.
	// Safe when Map == nullptr and/or Prefs == nullptr (exact virtual player pilot behavior).
	bool Down(const APlayerController& PC, const FCalyxActionMap* Map, const FCalPreferences* Prefs, ECalBind Action);
	bool Pressed(const APlayerController& PC, const FCalyxActionMap* Map, const FCalPreferences* Prefs, ECalBind Action);
	bool Released(const APlayerController& PC, const FCalyxActionMap* Map, const FCalPreferences* Prefs, ECalBind Action);
}

/**
 * Per-local-human-controller transient Enhanced Input layer driven by FCalPreferences.
 *
 * - Builds transient UInputAction assets and a single UInputMappingContext per human controller.
 * - Detects menu keybind changes in BeginFrame() with zero per-frame allocations.
 * - Latches Started/Triggered/Completed/Canceled into fixed bitmasks so ACalyxController::PostProcessInput
 *   and panels retain their exact modal priority order (Desktop -> Session -> Profile -> Social -> Fitting -> Gameplay).
 * - Falls back seamlessly to Prefs/raw APlayerController key queries for virtual pilots (-HuntTest, -CalyxPilot),
 *   dedicated servers, or any controller without Enhanced Input ready.
 */
class FCalyxActionMap : public FGCObject
{
public:
	static constexpr int32 ActionCount = static_cast<int32>(ECalBind::Count);
	static constexpr int32 MappingPriority = 0;

	static_assert(ActionCount <= 32, "FCalyxActionMap bitmasks support up to 32 ECalBind entries.");

	FCalyxActionMap();
	virtual ~FCalyxActionMap() override;

	FCalyxActionMap(const FCalyxActionMap&) = delete;
	FCalyxActionMap& operator=(const FCalyxActionMap&) = delete;
	FCalyxActionMap(FCalyxActionMap&&) = delete;
	FCalyxActionMap& operator=(FCalyxActionMap&&) = delete;

	// Initialize for a local human controller. Pass Desktop->Prefs when present, or nullptr for default keys.
	void Initialize(APlayerController& PC, const FCalPreferences* Prefs = nullptr);

	// Unregister the transient mapping context, remove input component bindings, and release transient UObjects.
	void Shutdown();

	// Call once per frame from ACalyxController::PreProcessInput (before PlayerInput::ProcessInputStack).
	// Clears per-frame press/release edges and rebuilds the mapping context only when Prefs keys changed.
	void BeginFrame(APlayerController& PC, const FCalPreferences* Prefs = nullptr);

	// Compare Prefs against applied keys and rebuild mappings only if changed. Returns true when rebuilt/updated.
	bool SyncBindings(APlayerController& PC, const FCalPreferences* Prefs = nullptr);

	// Clear latched Down/Pressed/Released state (call from ACalyxController::FlushPressedKeys / SetCursorFree).
	void ClearState();

	bool IsDown(const APlayerController& PC, ECalBind Action) const;
	bool WasPressed(const APlayerController& PC, ECalBind Action) const;
	bool WasReleased(const APlayerController& PC, ECalBind Action) const;

	// Unnormalized local movement axes: X = Forward - Back, Y = Right - Left.
	FVector2D MoveAxes(const APlayerController& PC) const;

	// Key currently applied to Action.
	FKey KeyFor(ECalBind Action) const;

	// True while transient Enhanced Input actions and mapping context are actively attached to PC.
	bool IsEnhancedActive() const { return bEnhancedActive; }

	// Diagnostics / testing accessors.
	const UInputMappingContext* GetMappingContext() const { return Context; }
	const UInputAction* GetInputAction(ECalBind Action) const;
	uint32 GetRebuildCount() const { return RebuildCount; }

	// FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;

private:
	static constexpr int32 EventsPerAction = 4; // Started, Triggered, Completed, Canceled
	static constexpr int32 TotalBindingSlots = ActionCount * EventsPerAction;

	bool ShouldUseEnhanced(const APlayerController& PC) const;
	bool EnsureTransientAssets();
	bool AttachEnhanced(APlayerController& PC, const FCalPreferences* Prefs);
	void DetachEnhanced();
	void UnbindInputComponent();
	bool HasKeyChanges(const FCalPreferences* Prefs) const;
	void CopyKeysFrom(const FCalPreferences* Prefs);
	void ApplyMappings(UEnhancedInputLocalPlayerSubsystem& Subsystem, bool bContextAlreadyAdded);

	void OnActionStarted(int32 Index);
	void OnActionTriggered(int32 Index);
	void OnActionCompleted(int32 Index);
	void OnActionCanceled(int32 Index);

	TWeakObjectPtr<APlayerController> OwnerController;
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> AppliedSubsystem;
	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;

	TObjectPtr<UInputMappingContext> Context = nullptr;
	TObjectPtr<UInputAction> Actions[ActionCount] = {};

	FKey AppliedKeys[ActionCount];
	uint32 BindingHandles[TotalBindingSlots] = {};

	uint32 DownMask = 0;
	uint32 PressedMask = 0;
	uint32 ReleasedMask = 0;
	uint32 RebuildCount = 0;

	bool bInitialized = false;
	bool bAllowEnhanced = false;
	bool bEnhancedActive = false;
	bool bContextAdded = false;
};
