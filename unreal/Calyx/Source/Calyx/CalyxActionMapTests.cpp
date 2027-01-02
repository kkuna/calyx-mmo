#include "CalyxActionMap.h"

#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/PlatformTime.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CalyxActionMapTestHelpers
{
	void InjectKey(UPlayerInput& Input, FKey Key, bool bDown)
	{
		const FInputKeyEventArgs Args(
			nullptr,
			UInputDeviceLibrary::GetDefaultInputDevice(),
			Key,
			bDown ? IE_Pressed : IE_Released,
			bDown ? 1.0f : 0.0f,
			false,
			FPlatformTime::Cycles64());
		Input.InputKey(Args);
	}

	void StepFallbackFrame(APlayerController& PC, FCalyxActionMap* Map, const FCalPreferences* Prefs)
	{
		if (Map)
		{
			Map->BeginFrame(PC, Prefs);
		}
		TArray<UInputComponent*> EmptyStack;
		PC.PlayerInput->ProcessInputStack(EmptyStack, 1.0f / 60.0f, false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxActionMapDefaultsAndKeyRulesTest,
	"Calyx.ActionMap.DefaultsAndKeyRules",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxActionMapDefaultsAndKeyRulesTest::RunTest(const FString& Parameters)
{
	EKeys::Initialize();

	// Every ECalBind default key must be valid, distinct, desktop-mappable, and non-reserved.
	TSet<FKey> SeenDefaults;
	for (int32 Index = 0; Index < FCalyxActionMap::ActionCount; ++Index)
	{
		const ECalBind Bind = static_cast<ECalBind>(Index);
		const FKey Key = CalyxActions::DefaultKey(Bind);
		TestTrue(FString::Printf(TEXT("Bind %d default key is valid"), Index), Key.IsValid());
		TestTrue(FString::Printf(TEXT("Bind %d default key is mappable"), Index), CalyxActions::IsMappableKey(Key));
		TestFalse(FString::Printf(TEXT("Bind %d default key is not reserved"), Index), CalyxActions::IsReservedKey(Key));
		TestFalse(FString::Printf(TEXT("Bind %d default key is unique"), Index), SeenDefaults.Contains(Key));
		SeenDefaults.Add(Key);
	}

	// Spot-check key gameplay defaults against docs/02 and CalyxWorld.cpp.
	TestEqual(TEXT("Forward default"), CalyxActions::DefaultKey(ECalBind::Forward), EKeys::W);
	TestEqual(TEXT("Walk default"), CalyxActions::DefaultKey(ECalBind::Walk), EKeys::X);
	TestEqual(TEXT("Sprint default"), CalyxActions::DefaultKey(ECalBind::Sprint), EKeys::LeftShift);
	TestEqual(TEXT("Jump default"), CalyxActions::DefaultKey(ECalBind::Jump), EKeys::E);
	TestEqual(TEXT("Dodge default"), CalyxActions::DefaultKey(ECalBind::Dodge), EKeys::SpaceBar);
	TestEqual(TEXT("Slide default"), CalyxActions::DefaultKey(ECalBind::Slide), EKeys::LeftControl);
	TestEqual(TEXT("Primary default"), CalyxActions::DefaultKey(ECalBind::Primary), EKeys::LeftMouseButton);
	TestEqual(TEXT("Aim default"), CalyxActions::DefaultKey(ECalBind::Aim), EKeys::RightMouseButton);
	TestEqual(TEXT("Swap default"), CalyxActions::DefaultKey(ECalBind::Swap), EKeys::Q);
	TestEqual(TEXT("Salve default"), CalyxActions::DefaultKey(ECalBind::Salve), EKeys::Five);
	TestEqual(TEXT("Interact default"), CalyxActions::DefaultKey(ECalBind::Interact), EKeys::F);
	TestEqual(TEXT("Character default"), CalyxActions::DefaultKey(ECalBind::Character), EKeys::C);
	TestEqual(TEXT("Inventory default"), CalyxActions::DefaultKey(ECalBind::Inventory), EKeys::I);
	TestEqual(TEXT("Names default"), CalyxActions::DefaultKey(ECalBind::Names), EKeys::H);

	// Desktop keyboard/mouse digital inputs are mappable (including arrows, extra mouse buttons, mouse wheel, Ctrl).
	const FKey ValidDesktopKeys[] = {
		EKeys::R, EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right,
		EKeys::LeftControl, EKeys::RightShift, EKeys::LeftMouseButton, EKeys::RightMouseButton,
		EKeys::MiddleMouseButton, EKeys::ThumbMouseButton, EKeys::ThumbMouseButton2,
		EKeys::MouseScrollUp, EKeys::MouseScrollDown
	};
	for (const FKey& Key : ValidDesktopKeys)
	{
		TestTrue(FString::Printf(TEXT("Desktop key %s is mappable"), *Key.ToString()), CalyxActions::IsMappableKey(Key));
	}

	// Analog axes, AnyKey, gamepad, touch, gesture, and virtual keys are rejected.
	const FKey InvalidDesktopKeys[] = {
		FKey(), EKeys::AnyKey, EKeys::MouseX, EKeys::MouseY, EKeys::Mouse2D, EKeys::MouseWheelAxis,
		EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_LeftX, EKeys::TouchKeys[0], EKeys::Gesture_Pinch,
		EKeys::Virtual_Gamepad_Accept.GetVirtualKey()
	};
	for (const FKey& Key : InvalidDesktopKeys)
	{
		TestFalse(FString::Printf(TEXT("Non-desktop/analog key %s is rejected"), *Key.ToString()), CalyxActions::IsMappableKey(Key));
	}

	// Built-in desktop/menu/social/HUD shortcuts are flagged as reserved.
	const FKey ReservedKeys[] = {
		EKeys::Escape, EKeys::Tab, EKeys::Enter, EKeys::LeftAlt, EKeys::RightAlt,
		EKeys::LeftCommand, EKeys::RightCommand, EKeys::P, EKeys::F1, EKeys::F4,
		EKeys::F5, EKeys::Home, EKeys::Pause, EKeys::CapsLock, EKeys::NumLock,
		EKeys::ScrollLock, EKeys::Tilde
	};
	for (const FKey& Key : ReservedKeys)
	{
		TestTrue(FString::Printf(TEXT("Built-in key %s is reserved"), *Key.ToString()), CalyxActions::IsReservedKey(Key));
	}
	TestFalse(TEXT("Arrow Up is not globally reserved (menus own arrows only while open)"), CalyxActions::IsReservedKey(EKeys::Up));
	TestFalse(TEXT("LeftControl is not globally reserved"), CalyxActions::IsReservedKey(EKeys::LeftControl));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxActionMapFallbackAndRemapTest,
	"Calyx.ActionMap.FallbackPressHoldReleaseAndRemap",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxActionMapFallbackAndRemapTest::RunTest(const FString& Parameters)
{
	EKeys::Initialize();

	// Transient world + controller with plain UPlayerInput and no ULocalPlayer exercises the exact fallback path
	// while keeping UPlayerInput::InputKey's GetWorld() check valid.
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::None, /*bInformEngineOfWorld=*/false, NAME_None, nullptr, /*bAddToRoot=*/false);
	TestNotNull(TEXT("Transient test world created"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		TestWorld->DestroyWorld(false);
	};

	APlayerController* PC = NewObject<APlayerController>(TestWorld->GetCurrentLevel(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Transient controller created"), PC);
	if (!PC)
	{
		return false;
	}
	PC->PlayerInput = NewObject<UPlayerInput>(PC, NAME_None, RF_Transient);
	TestNotNull(TEXT("Transient PlayerInput created"), PC->PlayerInput.Get());
	if (!PC->PlayerInput)
	{
		return false;
	}

	FCalPreferences Prefs;
	Prefs.Keys[static_cast<int32>(ECalBind::Jump)] = EKeys::R;
	Prefs.Keys[static_cast<int32>(ECalBind::Forward)] = EKeys::Up;

	FCalyxActionMap Map;
	Map.Initialize(*PC, &Prefs);
	TestFalse(TEXT("No LocalPlayer/Subsystem -> fallback mode"), Map.IsEnhancedActive());
	TestEqual(TEXT("Remapped Jump key stored"), Map.KeyFor(ECalBind::Jump), EKeys::R);
	TestEqual(TEXT("Remapped Forward key stored"), Map.KeyFor(ECalBind::Forward), EKeys::Up);

	// Frame 1: Press remapped Jump (R) and Forward (Up). Old default Jump (E) must not fire Jump.
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::R, true);
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::Up, true);
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::E, true);
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, &Map, &Prefs);

	TestTrue(TEXT("Jump WasPressed on press frame"), Map.WasPressed(*PC, ECalBind::Jump));
	TestTrue(TEXT("Jump IsDown on press frame"), Map.IsDown(*PC, ECalBind::Jump));
	TestFalse(TEXT("Jump WasReleased false on press frame"), Map.WasReleased(*PC, ECalBind::Jump));
	TestEqual(TEXT("MoveAxes.X == +1 on Forward press"), Map.MoveAxes(*PC).X, 1.0);

	// Frame 2: Held (no new events).
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, &Map, &Prefs);
	TestFalse(TEXT("Jump WasPressed false on hold frame"), Map.WasPressed(*PC, ECalBind::Jump));
	TestTrue(TEXT("Jump IsDown true on hold frame"), Map.IsDown(*PC, ECalBind::Jump));
	TestFalse(TEXT("Jump WasReleased false on hold frame"), Map.WasReleased(*PC, ECalBind::Jump));

	// Frame 3: Release Jump (R) and Forward (Up).
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::R, false);
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::Up, false);
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::E, false);
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, &Map, &Prefs);
	TestFalse(TEXT("Jump WasPressed false on release frame"), Map.WasPressed(*PC, ECalBind::Jump));
	TestFalse(TEXT("Jump IsDown false on release frame"), Map.IsDown(*PC, ECalBind::Jump));
	TestTrue(TEXT("Jump WasReleased true on release frame"), Map.WasReleased(*PC, ECalBind::Jump));
	TestEqual(TEXT("MoveAxes.X == 0 after release"), Map.MoveAxes(*PC).X, 0.0);

	// Live menu remap detection: change Jump from R -> G with zero manual callback.
	Prefs.Keys[static_cast<int32>(ECalBind::Jump)] = EKeys::G;
	TestTrue(TEXT("SyncBindings detects key change"), Map.SyncBindings(*PC, &Prefs));
	TestFalse(TEXT("SyncBindings is a no-op when unchanged"), Map.SyncBindings(*PC, &Prefs));
	TestEqual(TEXT("Jump key updated to G"), Map.KeyFor(ECalBind::Jump), EKeys::G);

	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::G, true);
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, &Map, &Prefs);
	TestTrue(TEXT("New Jump key G triggers Jump"), Map.WasPressed(*PC, ECalBind::Jump));
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::G, false);
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, &Map, &Prefs);

	// Virtual pilot path (Map == nullptr, Prefs == nullptr) reads raw default keys identically.
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::SpaceBar, true);
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, nullptr, nullptr);
	TestTrue(TEXT("Pilot fallback SpaceBar -> Dodge pressed"), CalyxActions::Pressed(*PC, nullptr, nullptr, ECalBind::Dodge));
	TestTrue(TEXT("Pilot fallback SpaceBar -> Dodge down"), CalyxActions::Down(*PC, nullptr, nullptr, ECalBind::Dodge));
	CalyxActionMapTestHelpers::InjectKey(*PC->PlayerInput, EKeys::SpaceBar, false);
	CalyxActionMapTestHelpers::StepFallbackFrame(*PC, nullptr, nullptr);
	TestTrue(TEXT("Pilot fallback SpaceBar -> Dodge released"), CalyxActions::Released(*PC, nullptr, nullptr, ECalBind::Dodge));

	Map.Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
