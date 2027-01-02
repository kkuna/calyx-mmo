#include "CalyxPreferences.h"
#include "CalyxScreen.h"

#include "CoreGlobals.h"
#include "GameFramework/GameUserSettings.h"
#include "Misc/ConfigCacheIni.h"
#include "GenericPlatform/GenericWindow.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Scalability.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace CalyxPrefsInternal
{
	bool LoadFromFileForTest(FCalPreferences& OutPrefs, const FString& Path);
	bool SaveToFileForTest(const FCalPreferences& Prefs, const FString& Path);
	FString ResolveFilePathForTest(
		const TCHAR* CmdLine,
		bool bWithEditor,
		bool bDedicatedServer,
		bool bCommandlet,
		bool bCanEverRender,
		const FString& ProjectSavedDir,
		const FString& UserSettingsDir);
}

namespace CalyxScreenInternal
{
	void ResetSimulationForTest(const FCalScreen& Initial);
	bool EvaluateSimulatedForTest(
		const TCHAR* CmdLine,
		bool bDedicatedServer,
		bool bCommandlet,
		bool bCanEverRender,
		bool bAutomationTesting,
		bool bIsEditor,
		bool bHasLiveViewport);
	EWindowMode::Type ModeToWindowModeForTest(int32 Mode);
	int32 WindowModeToModeForTest(EWindowMode::Type WindowMode);
	void TuneForTest(Scalability::FQualityLevels& Levels, float& FrameLimit, bool bVSync, float DisplayRate);
	void SetPresetForTest(Scalability::FQualityLevels& Levels, int32 Quality);
	int32 FrameChoiceForTest(const FString& Ini, float SavedLimit, float DisplayRate);
	void StoreFrameChoiceForTest(const FString& Ini, int32 Choice);
	void SetFrameLimitForTest(UGameUserSettings& Settings, int32 Choice, int32 Before, float DisplayRate);
}

namespace
{
struct FTempSettingsFile
{
	FString Dir;
	FString Path;

	FTempSettingsFile()
	{
		Dir = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(
				FPaths::ProjectSavedDir(),
				TEXT("SettingsTests"),
				FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*Dir, true);
		Path = FPaths::Combine(Dir, TEXT("Preferences.ini"));
	}

	~FTempSettingsFile()
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
	}
};

bool AreAllBindingsValidAndUnique(const FCalPreferences& Prefs)
{
	TSet<FKey> Seen;
	for (int32 i = 0; i < int32(ECalBind::Count); ++i)
	{
		const FKey K = Prefs.Key(ECalBind(i));
		if (!K.IsValid() || Seen.Contains(K))
		{
			return false;
		}
		Seen.Add(K);
	}
	return Seen.Num() == int32(ECalBind::Count);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsDefaultsAndLabelsTest,
	"Calyx.Settings.DefaultsAndLabels",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsDefaultsAndLabelsTest::RunTest(const FString& Parameters)
{
	FCalPreferences Prefs;

	// Numeric & toggle defaults.
	TestEqual(TEXT("Default Sensitivity"), Prefs.Sensitivity, 1.f, 1e-5f);
	TestFalse(TEXT("Default bInvertY"), Prefs.bInvertY);
	TestFalse(TEXT("Default bReduceShake"), Prefs.bReduceShake);
	TestTrue(TEXT("Default bNumbers"), Prefs.bNumbers);
	TestTrue(TEXT("Default bNameplates"), Prefs.bNameplates);
	TestTrue(TEXT("Default bCompass"), Prefs.bCompass);
	TestFalse(TEXT("Default bLog"), Prefs.bLog);
	TestEqual(TEXT("Default Scale"), Prefs.Scale, 1.f, 1e-5f);
	TestEqual(TEXT("Default Master"), Prefs.Master, 1.f, 1e-5f);
	TestEqual(TEXT("Default Effects"), Prefs.Effects, 1.f, 1e-5f);
	TestEqual(TEXT("Default Ambience"), Prefs.Ambience, 1.f, 1e-5f);

	// Default keybinds match CalyxWorld.cpp and CalyxProfilePanel.cpp.
	TestEqual(TEXT("Forward=W"), Prefs.Key(ECalBind::Forward), EKeys::W);
	TestEqual(TEXT("Back=S"), Prefs.Key(ECalBind::Back), EKeys::S);
	TestEqual(TEXT("Left=A"), Prefs.Key(ECalBind::Left), EKeys::A);
	TestEqual(TEXT("Right=D"), Prefs.Key(ECalBind::Right), EKeys::D);
	TestEqual(TEXT("Walk=X"), Prefs.Key(ECalBind::Walk), EKeys::X);
	TestEqual(TEXT("Sprint=LeftShift"), Prefs.Key(ECalBind::Sprint), EKeys::LeftShift);
	TestEqual(TEXT("Jump=E"), Prefs.Key(ECalBind::Jump), EKeys::E);
	TestEqual(TEXT("Dodge=SpaceBar"), Prefs.Key(ECalBind::Dodge), EKeys::SpaceBar);
	TestEqual(TEXT("Slide=LeftControl"), Prefs.Key(ECalBind::Slide), EKeys::LeftControl);
	TestEqual(TEXT("Primary=LMB"), Prefs.Key(ECalBind::Primary), EKeys::LeftMouseButton);
	TestEqual(TEXT("Aim=RMB"), Prefs.Key(ECalBind::Aim), EKeys::RightMouseButton);
	TestEqual(TEXT("Swap=Q"), Prefs.Key(ECalBind::Swap), EKeys::Q);
	TestEqual(TEXT("First=One"), Prefs.Key(ECalBind::First), EKeys::One);
	TestEqual(TEXT("Second=Two"), Prefs.Key(ECalBind::Second), EKeys::Two);
	TestEqual(TEXT("Third=Three"), Prefs.Key(ECalBind::Third), EKeys::Three);
	TestEqual(TEXT("Fourth=Four"), Prefs.Key(ECalBind::Fourth), EKeys::Four);
	TestEqual(TEXT("Salve=Five"), Prefs.Key(ECalBind::Salve), EKeys::Five);
	TestEqual(TEXT("Interact=F"), Prefs.Key(ECalBind::Interact), EKeys::F);
	TestEqual(TEXT("Character=C"), Prefs.Key(ECalBind::Character), EKeys::C);
	TestEqual(TEXT("Inventory=I"), Prefs.Key(ECalBind::Inventory), EKeys::I);
	TestEqual(TEXT("Names=H"), Prefs.Key(ECalBind::Names), EKeys::H);
	TestTrue(TEXT("All default bindings valid and unique"), AreAllBindingsValidAndUnique(Prefs));

	// Concise action and key labels.
	for (int32 i = 0; i < int32(ECalBind::Count); ++i)
	{
		const FString ActionLbl = FCalPreferences::Label(ECalBind(i));
		const FString KeyLbl = Prefs.KeyLabel(ECalBind(i));
		TestTrue(TEXT("Action label non-empty"), !ActionLbl.IsEmpty());
		TestTrue(TEXT("Key label non-empty and concise"), !KeyLbl.IsEmpty() && KeyLbl.Len() <= 8);
	}
	TestEqual(TEXT("Primary concise label"), Prefs.KeyLabel(ECalBind::Primary), FString(TEXT("LMB")));
	TestEqual(TEXT("Aim concise label"), Prefs.KeyLabel(ECalBind::Aim), FString(TEXT("RMB")));
	TestEqual(TEXT("Sprint concise label"), Prefs.KeyLabel(ECalBind::Sprint), FString(TEXT("LShift")));
	TestEqual(TEXT("Dodge concise label"), Prefs.KeyLabel(ECalBind::Dodge), FString(TEXT("Space")));
	TestEqual(TEXT("First concise label"), Prefs.KeyLabel(ECalBind::First), FString(TEXT("1")));
	TestEqual(TEXT("Invalid enum Label safe"), FString(FCalPreferences::Label(ECalBind::Count)), FString());
	TestEqual(TEXT("Invalid enum KeyLabel safe"), Prefs.KeyLabel(ECalBind::Count), FString());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsRebindAndReservedTest,
	"Calyx.Settings.RebindSwapAndReserved",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsRebindAndReservedTest::RunTest(const FString& Parameters)
{
	FCalPreferences Prefs;
	FString Feedback;

	// Letters, numbers, shift, and mouse buttons including side buttons are supported.
	TestTrue(TEXT("Rebind Interact to letter R"), Prefs.Rebind(ECalBind::Interact, EKeys::R, Feedback));
	TestEqual(TEXT("Interact is R"), Prefs.Key(ECalBind::Interact), EKeys::R);
	TestEqual(TEXT("Interact label R"), Prefs.KeyLabel(ECalBind::Interact), FString(TEXT("R")));

	TestTrue(TEXT("Rebind Salve to number Six"), Prefs.Rebind(ECalBind::Salve, EKeys::Six, Feedback));
	TestEqual(TEXT("Salve is Six"), Prefs.Key(ECalBind::Salve), EKeys::Six);
	TestEqual(TEXT("Salve label 6"), Prefs.KeyLabel(ECalBind::Salve), FString(TEXT("6")));

	TestTrue(TEXT("Rebind Sprint to RightShift"), Prefs.Rebind(ECalBind::Sprint, EKeys::RightShift, Feedback));
	TestEqual(TEXT("Sprint is RightShift"), Prefs.Key(ECalBind::Sprint), EKeys::RightShift);
	TestEqual(TEXT("Sprint label RShift"), Prefs.KeyLabel(ECalBind::Sprint), FString(TEXT("RShift")));

	TestTrue(TEXT("Rebind Dodge to ThumbMouseButton (MB4)"), Prefs.Rebind(ECalBind::Dodge, EKeys::ThumbMouseButton, Feedback));
	TestEqual(TEXT("Dodge is MB4"), Prefs.Key(ECalBind::Dodge), EKeys::ThumbMouseButton);
	TestEqual(TEXT("Dodge label MB4"), Prefs.KeyLabel(ECalBind::Dodge), FString(TEXT("MB4")));

	TestTrue(TEXT("Rebind Swap to ThumbMouseButton2 (MB5)"), Prefs.Rebind(ECalBind::Swap, EKeys::ThumbMouseButton2, Feedback));
	TestEqual(TEXT("Swap is MB5"), Prefs.Key(ECalBind::Swap), EKeys::ThumbMouseButton2);
	TestEqual(TEXT("Swap label MB5"), Prefs.KeyLabel(ECalBind::Swap), FString(TEXT("MB5")));

	TestTrue(TEXT("Rebind Walk to MiddleMouseButton (MMB)"), Prefs.Rebind(ECalBind::Walk, EKeys::MiddleMouseButton, Feedback));
	TestEqual(TEXT("Walk label MMB"), Prefs.KeyLabel(ECalBind::Walk), FString(TEXT("MMB")));

	// Transactional conflict swap: Jump (E) <-> Dodge (MB4).
	TestTrue(TEXT("Conflict swap Jump onto MB4"), Prefs.Rebind(ECalBind::Jump, EKeys::ThumbMouseButton, Feedback));
	TestEqual(TEXT("Jump took MB4"), Prefs.Key(ECalBind::Jump), EKeys::ThumbMouseButton);
	TestEqual(TEXT("Dodge received old Jump key E"), Prefs.Key(ECalBind::Dodge), EKeys::E);
	TestTrue(TEXT("Feedback mentions swap"), Feedback.Contains(TEXT("swapped")));
	TestTrue(TEXT("All bindings remain unique after swap"), AreAllBindingsValidAndUnique(Prefs));

	// Rebinding to same key succeeds cleanly without modifying anything.
	TestTrue(TEXT("Same-key rebind succeeds"), Prefs.Rebind(ECalBind::Jump, EKeys::ThumbMouseButton, Feedback));
	TestEqual(TEXT("Jump unchanged"), Prefs.Key(ECalBind::Jump), EKeys::ThumbMouseButton);

	// Common reserved and non-desktop keys must fail and leave all bindings intact.
	const FKey BlockedKeys[] =
	{
		EKeys::Invalid,
		EKeys::AnyKey,
		EKeys::Escape,
		EKeys::Tab,
		EKeys::P,
		EKeys::Enter,
		EKeys::LeftAlt,
		EKeys::RightAlt,
		EKeys::LeftCommand,
		EKeys::RightCommand,
		EKeys::F1,
		EKeys::F4,
		EKeys::F5,
		EKeys::F11,
		EKeys::F12,
		EKeys::Home,
		EKeys::Tilde,
		EKeys::CapsLock,
		EKeys::Pause,
		EKeys::MouseX,
		EKeys::MouseY,
		EKeys::MouseScrollUp,
		EKeys::Gamepad_FaceButton_Bottom,
		EKeys::TouchKeys[0],
	};

	const FCalPreferences Snapshot = Prefs;
	for (const FKey& BadKey : BlockedKeys)
	{
		Feedback.Reset();
		TestFalse(
			FString::Printf(TEXT("Rejected blocked key %s"), *BadKey.GetFName().ToString()),
			Prefs.Rebind(ECalBind::Forward, BadKey, Feedback));
		TestFalse(TEXT("Rejection returns feedback"), Feedback.IsEmpty());
		for (int32 i = 0; i < int32(ECalBind::Count); ++i)
		{
			TestEqual(TEXT("Binding untouched on failed rebind"), Prefs.Key(ECalBind(i)), Snapshot.Key(ECalBind(i)));
		}
	}

	// Invalid action rejected cleanly.
	Feedback.Reset();
	FCalPreferences Sheet;
	TestFalse(TEXT("Ctrl cannot strand an inventory binding"), Sheet.Rebind(ECalBind::Inventory, EKeys::LeftControl, Feedback));
	TestFalse(TEXT("Helmet shortcut remains available"), Sheet.Rebind(ECalBind::Character, EKeys::H, Feedback));
	TestFalse(TEXT("Swaps cannot put helmet shortcut on the inventory"), Sheet.Rebind(ECalBind::Names, EKeys::I, Feedback));
	TestFalse(TEXT("Arrows cannot consume salves while navigating"), Sheet.Rebind(ECalBind::Salve, EKeys::Right, Feedback));
	TestEqual(TEXT("Inventory remains on I"), Sheet.Key(ECalBind::Inventory), EKeys::I);
	TestEqual(TEXT("Names remain on H"), Sheet.Key(ECalBind::Names), EKeys::H);
	TestTrue(TEXT("Movement may use arrows"), Sheet.Rebind(ECalBind::Forward, EKeys::Up, Feedback));
	TestFalse(TEXT("Out-of-range action rejected"), Prefs.Rebind(ECalBind::Count, EKeys::G, Feedback));
	TestFalse(TEXT("Out-of-range action gives feedback"), Feedback.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsPersistenceAndClampingTest,
	"Calyx.Settings.PersistenceValidationAndClamping",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsPersistenceAndClampingTest::RunTest(const FString& Parameters)
{
	FTempSettingsFile Temp;

	// 1. Save and reload customized preferences cleanly.
	FCalPreferences Saved;
	Saved.Sensitivity = 1.65f;
	Saved.bInvertY = true;
	Saved.bReduceShake = true;
	Saved.bNumbers = false;
	Saved.bNameplates = false;
	Saved.bCompass = false;
	Saved.bLog = true;
	Saved.Scale = 1.25f;
	Saved.Master = 0.8f;
	Saved.Effects = 0.6f;
	Saved.Ambience = 0.35f;

	FString Feedback;
	TestTrue(TEXT("Swap Forward and Back"), Saved.Rebind(ECalBind::Forward, EKeys::S, Feedback));
	TestTrue(TEXT("Bind Dodge to MB4"), Saved.Rebind(ECalBind::Dodge, EKeys::ThumbMouseButton, Feedback));
	TestTrue(TEXT("Bind Sprint to RightShift"), Saved.Rebind(ECalBind::Sprint, EKeys::RightShift, Feedback));
	TestTrue(TEXT("Save to isolated temp file"), CalyxPrefsInternal::SaveToFileForTest(Saved, Temp.Path));

	// Verify saved file contains no secrets or sensitive tokens.
	FString RawIni;
	TestTrue(TEXT("Read saved INI text"), FFileHelper::LoadFileToString(RawIni, *Temp.Path));
	TestFalse(TEXT("No token key in INI"), RawIni.Contains(TEXT("token")));
	TestFalse(TEXT("No secret key in INI"), RawIni.Contains(TEXT("secret")));
	TestFalse(TEXT("No api key in INI"), RawIni.Contains(TEXT("GEMINI")));

	FCalPreferences Loaded;
	TestTrue(TEXT("Load from isolated temp file"), CalyxPrefsInternal::LoadFromFileForTest(Loaded, Temp.Path));
	TestEqual(TEXT("Sensitivity round-trip"), Loaded.Sensitivity, Saved.Sensitivity, 1e-3f);
	TestEqual(TEXT("bInvertY round-trip"), Loaded.bInvertY, Saved.bInvertY);
	TestEqual(TEXT("bReduceShake round-trip"), Loaded.bReduceShake, Saved.bReduceShake);
	TestEqual(TEXT("bNumbers round-trip"), Loaded.bNumbers, Saved.bNumbers);
	TestEqual(TEXT("bNameplates round-trip"), Loaded.bNameplates, Saved.bNameplates);
	TestEqual(TEXT("bCompass round-trip"), Loaded.bCompass, Saved.bCompass);
	TestEqual(TEXT("bLog round-trip"), Loaded.bLog, Saved.bLog);
	TestEqual(TEXT("Scale round-trip"), Loaded.Scale, Saved.Scale, 1e-3f);
	TestEqual(TEXT("Master round-trip"), Loaded.Master, Saved.Master, 1e-3f);
	TestEqual(TEXT("Effects round-trip"), Loaded.Effects, Saved.Effects, 1e-3f);
	TestEqual(TEXT("Ambience round-trip"), Loaded.Ambience, Saved.Ambience, 1e-3f);
	for (int32 i = 0; i < int32(ECalBind::Count); ++i)
	{
		TestEqual(TEXT("Keybind round-trip"), Loaded.Key(ECalBind(i)), Saved.Key(ECalBind(i)));
	}

	// 2. Malformed, out-of-range, reserved, and duplicate INI values are clamped/repaired safely.
	const FString MalformedIni =
		TEXT("[Calyx.Preferences]\n")
		TEXT("Sensitivity=99.5\n")
		TEXT("InvertY=notabool\n")
		TEXT("ReduceShake=1\n")
		TEXT("Numbers=0\n")
		TEXT("Scale=-5.0\n")
		TEXT("Master=NaN\n")
		TEXT("Effects=2.75\n")
		TEXT("Ambience=-0.4\n")
		TEXT("UnknownKey=Ignored\n")
		TEXT("\n[Calyx.Bindings]\n")
		TEXT("Forward=S\n")                      // valid (takes Back's default)
		TEXT("Back=Escape\n")                    // reserved -> must recover without duplicating Forward
		TEXT("Jump=Gamepad_FaceButton_Bottom\n") // gamepad -> rejected
		TEXT("Dodge=S\n")                        // duplicate of Forward -> rejected
		TEXT("Primary=TotallyBogusKey\n")        // garbage -> rejected
		TEXT("Swap=thumbmousebutton2\n");        // case-insensitive canonical desktop mouse side button

	TestTrue(TEXT("Write malformed INI fixture"), FFileHelper::SaveStringToFile(MalformedIni, *Temp.Path));

	FCalPreferences Repaired;
	TestTrue(TEXT("Malformed INI loads safely"), CalyxPrefsInternal::LoadFromFileForTest(Repaired, Temp.Path));
	TestEqual(TEXT("Sensitivity clamped to max 3.0"), Repaired.Sensitivity, 3.0f, 1e-4f);
	TestFalse(TEXT("Invalid bool keeps default false"), Repaired.bInvertY);
	TestTrue(TEXT("ReduceShake=1 parsed true"), Repaired.bReduceShake);
	TestFalse(TEXT("Numbers=0 parsed false"), Repaired.bNumbers);
	TestEqual(TEXT("Scale clamped to min 0.75"), Repaired.Scale, 0.75f, 1e-4f);
	TestEqual(TEXT("NaN Master falls back to default 1.0"), Repaired.Master, 1.0f, 1e-4f);
	TestEqual(TEXT("Effects clamped to max 1.0"), Repaired.Effects, 1.0f, 1e-4f);
	TestEqual(TEXT("Ambience clamped to min 0.0"), Repaired.Ambience, 0.0f, 1e-4f);
	TestEqual(TEXT("Valid Forward=S preserved"), Repaired.Key(ECalBind::Forward), EKeys::S);
	TestEqual(TEXT("Case-insensitive MB5 preserved"), Repaired.Key(ECalBind::Swap), EKeys::ThumbMouseButton2);
	TestNotEqual(TEXT("Reserved Back=Escape rejected"), Repaired.Key(ECalBind::Back), EKeys::Escape);
	TestNotEqual(TEXT("Gamepad Jump rejected"), Repaired.Key(ECalBind::Jump), EKeys::Gamepad_FaceButton_Bottom);
	TestNotEqual(TEXT("Duplicate Dodge=S rejected"), Repaired.Key(ECalBind::Dodge), EKeys::S);
	TestTrue(TEXT("All 20 bindings valid and strictly unique after repair"), AreAllBindingsValidAndUnique(Repaired));

	// 3. Out-of-range/NaN in-memory floats are sanitized on Save().
	FCalPreferences Dirty;
	Dirty.Sensitivity = std::numeric_limits<float>::quiet_NaN();
	Dirty.Scale = 999.f;
	Dirty.Master = -3.f;
	TestTrue(TEXT("Save dirty in-memory prefs"), CalyxPrefsInternal::SaveToFileForTest(Dirty, Temp.Path));
	FCalPreferences ReloadedDirty;
	TestTrue(TEXT("Reload sanitized dirty prefs"), CalyxPrefsInternal::LoadFromFileForTest(ReloadedDirty, Temp.Path));
	TestEqual(TEXT("NaN Sensitivity sanitized to default 1.0"), ReloadedDirty.Sensitivity, 1.0f, 1e-4f);
	TestEqual(TEXT("Overflow Scale clamped to 1.5"), ReloadedDirty.Scale, 1.5f, 1e-4f);
	TestEqual(TEXT("Negative Master clamped to 0.0"), ReloadedDirty.Master, 0.0f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsRuntimePathIsolationTest,
	"Calyx.Settings.RuntimePathIsolation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsRuntimePathIsolationTest::RunTest(const FString& Parameters)
{
	// In automation under -nullrhi, live FilePath() must stay empty and never read/write user prefs.
	if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) || IsRunningDedicatedServer())
	{
		TestTrue(TEXT("NullRHI FilePath is empty"), FCalPreferences::FilePath().IsEmpty());
		FCalPreferences Prefs;
		Prefs.Sensitivity = 2.0f;
		TestFalse(TEXT("NullRHI Save does not write"), Prefs.Save());
		Prefs.Load();
		TestEqual(TEXT("NullRHI Load resets to defaults without reading disk"), Prefs.Sensitivity, 1.0f, 1e-5f);
	}

	const FString SavedDir = TEXT("C:/FakeProject/Saved");
	const FString UserDir = TEXT("C:/FakeUser/AppData/Local");

	// Normal desktop client (both editor -game and packaged) uses physical user settings dir.
	const FString PackagedPath = CalyxPrefsInternal::ResolveFilePathForTest(
		TEXT("-windowed -ResX=1600 -ResY=900"),
		/*bWithEditor=*/false, false, false, true, SavedDir, UserDir);
	TestTrue(TEXT("Packaged desktop uses UserSettingsDir"), PackagedPath.EndsWith(TEXT("Calyx/Preferences.ini")));
	TestTrue(TEXT("Packaged path rooted in UserDir"), PackagedPath.StartsWith(TEXT("C:/FakeUser/AppData/Local")));

	// Isolated offscreen test INI ONLY when WITH_EDITOR + -RenderOffscreen + -CalyxDesktopTest=Alnum.
	const FString IsolatedPath = CalyxPrefsInternal::ResolveFilePathForTest(
		TEXT("-game -RenderOffscreen -CalyxDesktopTest=Part7Check01"),
		/*bWithEditor=*/true, false, false, true, SavedDir, UserDir);
	TestTrue(TEXT("Isolated offscreen test uses Saved/DesktopTests/<id>/Preferences.ini"),
		IsolatedPath.EndsWith(TEXT("Saved/DesktopTests/Part7Check01/Preferences.ini")));

	// Packaged build ignores -CalyxDesktopTest under -RenderOffscreen and never reads/writes.
	TestTrue(TEXT("Packaged offscreen never uses test flag"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT("-RenderOffscreen -CalyxDesktopTest=Part7Check01"),
			/*bWithEditor=*/false, false, false, true, SavedDir, UserDir).IsEmpty());

	// Other offscreen pilots without -CalyxDesktopTest never read/write user prefs.
	TestTrue(TEXT("Plain -RenderOffscreen returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT("-game -RenderOffscreen -CalyxOpeningOnly"),
			/*bWithEditor=*/true, false, false, true, SavedDir, UserDir).IsEmpty());

	// Invalid / traversal / non-alnum test identifiers are rejected.
	const TCHAR* BadTestFlags[] =
	{
		TEXT("-RenderOffscreen -CalyxDesktopTest="),
		TEXT("-RenderOffscreen -CalyxDesktopTest=../escape"),
		TEXT("-RenderOffscreen -CalyxDesktopTest=foo/bar"),
		TEXT("-RenderOffscreen -CalyxDesktopTest=foo_bar"),
		TEXT("-RenderOffscreen -CalyxDesktopTest=foo-bar"),
		TEXT("-RenderOffscreen -FakeCalyxDesktopTest=Valid123"),
	};
	for (const TCHAR* BadCmd : BadTestFlags)
	{
		TestTrue(
			FString::Printf(TEXT("Rejected invalid desktop test cmd: %s"), BadCmd),
			CalyxPrefsInternal::ResolveFilePathForTest(
				BadCmd, /*bWithEditor=*/true, false, false, true, SavedDir, UserDir).IsEmpty());
	}

	// NullRHI, dedicated server, commandlet, HuntTest, CalyxPilot never touch user prefs.
	TestTrue(TEXT("NullRHI even with desktop test flag returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT("-nullrhi -RenderOffscreen -CalyxDesktopTest=Valid1"),
			/*bWithEditor=*/true, false, false, true, SavedDir, UserDir).IsEmpty());
	TestTrue(TEXT("Dedicated server returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT(""), /*bWithEditor=*/true, /*bDedicatedServer=*/true, false, true, SavedDir, UserDir).IsEmpty());
	TestTrue(TEXT("Commandlet returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT(""), /*bWithEditor=*/true, false, /*bCommandlet=*/true, true, SavedDir, UserDir).IsEmpty());
	TestTrue(TEXT("CanEverRender=false returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT(""), /*bWithEditor=*/true, false, false, /*bCanEverRender=*/false, SavedDir, UserDir).IsEmpty());
	TestTrue(TEXT("HuntTest pilot returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT("-HuntTest"), /*bWithEditor=*/true, false, false, true, SavedDir, UserDir).IsEmpty());
	TestTrue(TEXT("CalyxPilot returns empty"),
		CalyxPrefsInternal::ResolveFilePathForTest(
			TEXT("-CalyxPilot"), /*bWithEditor=*/true, false, false, true, SavedDir, UserDir).IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsScreenSimulationTest,
	"Calyx.Settings.ScreenSimulationConfirmRevert",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsScreenSimulationTest::RunTest(const FString& Parameters)
{
	// Automation / NullRHI must always run in safe simulation mode.
	TestTrue(TEXT("Automation runs FCalScreen in simulated mode"), FCalScreen::Simulated());

	// Verify simulation gating across runtime modes.
	TestFalse(TEXT("Live desktop client is not simulated"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT("-windowed -ResX=1600 -ResY=900"),
			false, false, true, false, false, true));
	TestTrue(TEXT("RenderOffscreen is simulated"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT("-RenderOffscreen -CalyxDesktopTest=Run01"),
			false, false, true, false, false, true));
	TestTrue(TEXT("NullRHI is simulated"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT("-nullrhi"),
			false, false, true, false, false, true));
	TestTrue(TEXT("HuntTest is simulated"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT("-HuntTest"),
			false, false, true, false, false, true));
	TestTrue(TEXT("Paired display changes never alter the saved mode"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT("-CalyxLocalGuests -CalyxTwoWindows -windowed -ResX=960 -ResY=540"),
			false, false, true, false, false, true));
	TestTrue(TEXT("AutomationTesting flag is simulated"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT(""),
			false, false, true, /*bAutomationTesting=*/true, false, true));
	TestTrue(TEXT("Missing live viewport is simulated"),
		CalyxScreenInternal::EvaluateSimulatedForTest(
			TEXT(""),
			false, false, true, false, false, /*bHasLiveViewport=*/false));

	// Verify Mode <-> EWindowMode mapping (0=windowed, 1=borderless, 2=exclusive).
	TestEqual(TEXT("Mode 0 -> Windowed"), CalyxScreenInternal::ModeToWindowModeForTest(0), EWindowMode::Windowed);
	TestEqual(TEXT("Mode 1 -> WindowedFullscreen"), CalyxScreenInternal::ModeToWindowModeForTest(1), EWindowMode::WindowedFullscreen);
	TestEqual(TEXT("Mode 2 -> Fullscreen"), CalyxScreenInternal::ModeToWindowModeForTest(2), EWindowMode::Fullscreen);
	TestEqual(TEXT("Windowed -> Mode 0"), CalyxScreenInternal::WindowModeToModeForTest(EWindowMode::Windowed), 0);
	TestEqual(TEXT("WindowedFullscreen -> Mode 1"), CalyxScreenInternal::WindowModeToModeForTest(EWindowMode::WindowedFullscreen), 1);
	TestEqual(TEXT("Fullscreen -> Mode 2"), CalyxScreenInternal::WindowModeToModeForTest(EWindowMode::Fullscreen), 2);

	// Verify deterministic desktop resolution choices.
	const TArray<FIntPoint> Choices = FCalScreen::Choices();
	TestTrue(TEXT("Choices non-empty"), Choices.Num() >= 4);
	TestTrue(TEXT("Choices includes 1280x720"), Choices.Contains(FIntPoint(1280, 720)));
	TestTrue(TEXT("Choices includes 1600x900"), Choices.Contains(FIntPoint(1600, 900)));
	TestTrue(TEXT("Choices includes 1920x1080"), Choices.Contains(FIntPoint(1920, 1080)));
	TestTrue(TEXT("Choices includes 2560x1440"), Choices.Contains(FIntPoint(2560, 1440)));

	// Reset simulation baseline and test TryApply + Revert + Confirm separation.
	FCalScreen Baseline;
	Baseline.Mode = 0;
	Baseline.Quality = 2;
	Baseline.Resolution = FIntPoint(1280, 720);
	CalyxScreenInternal::ResetSimulationForTest(Baseline);

	FString Error;
	FCalScreen Candidate1;
	Candidate1.Mode = 1;
	Candidate1.Quality = 0; // Low
	Candidate1.Resolution = FIntPoint(1920, 1080);
	TestTrue(TEXT("TryApply borderless Low 1080p"), Candidate1.TryApply(Error));
	TestTrue(TEXT("No error on valid TryApply"), Error.IsEmpty());
	TestEqual(TEXT("Current reflects pending Mode"), FCalScreen::Current().Mode, 1);
	TestEqual(TEXT("Current reflects pending Quality"), FCalScreen::Current().Quality, 0);
	TestEqual(TEXT("Current reflects pending Resolution"), FCalScreen::Current().Resolution, FIntPoint(1920, 1080));

	// Second unconfirmed apply before Revert still reverts all the way back to Baseline.
	FCalScreen Candidate2;
	Candidate2.Mode = 2;
	Candidate2.Quality = 3; // Epic
	Candidate2.Resolution = FIntPoint(2560, 1440);
	TestTrue(TEXT("TryApply exclusive Epic 1440p"), Candidate2.TryApply(Error));
	TestEqual(TEXT("Current reflects second pending preset"), FCalScreen::Current().Quality, 3);

	Candidate2.Revert();
	TestEqual(TEXT("Revert restores baseline Mode"), FCalScreen::Current().Mode, 0);
	TestEqual(TEXT("Revert restores baseline Quality"), FCalScreen::Current().Quality, 2);
	TestEqual(TEXT("Revert restores baseline Resolution"), FCalScreen::Current().Resolution, FIntPoint(1280, 720));

	// Confirm promotes pending state; subsequent unconfirmed apply + Revert returns to newly confirmed state.
	FCalScreen ConfirmedTarget;
	ConfirmedTarget.Mode = 1;
	ConfirmedTarget.Quality = 1; // Medium
	ConfirmedTarget.Resolution = FIntPoint(1600, 900);
	TestTrue(TEXT("TryApply Medium 900p borderless"), ConfirmedTarget.TryApply(Error));
	ConfirmedTarget.Confirm();

	FCalScreen UnconfirmedNext;
	UnconfirmedNext.Mode = 2;
	UnconfirmedNext.Quality = 3;
	UnconfirmedNext.Resolution = FIntPoint(1920, 1080);
	TestTrue(TEXT("TryApply unconfirmed Epic"), UnconfirmedNext.TryApply(Error));
	UnconfirmedNext.Revert();
	TestEqual(TEXT("Revert restores newly confirmed Mode"), FCalScreen::Current().Mode, 1);
	TestEqual(TEXT("Revert restores newly confirmed Quality"), FCalScreen::Current().Quality, 1);
	TestEqual(TEXT("Revert restores newly confirmed Resolution"), FCalScreen::Current().Resolution, FIntPoint(1600, 900));

	// Invalid candidates rejected without mutating simulated state.
	const FCalScreen BeforeInvalid = FCalScreen::Current();
	FCalScreen BadMode = BeforeInvalid;
	BadMode.Mode = 3;
	TestFalse(TEXT("Invalid Mode=3 rejected"), BadMode.TryApply(Error));
	TestFalse(TEXT("Invalid Mode returns error"), Error.IsEmpty());

	FCalScreen BadQuality = BeforeInvalid;
	BadQuality.Quality = 4;
	TestFalse(TEXT("Invalid Quality=4 rejected"), BadQuality.TryApply(Error));
	TestFalse(TEXT("Invalid Quality returns error"), Error.IsEmpty());

	FCalScreen BadRes = BeforeInvalid;
	BadRes.Resolution = FIntPoint(320, 240);
	TestFalse(TEXT("Invalid Resolution 320x240 rejected"), BadRes.TryApply(Error));
	TestFalse(TEXT("Invalid Resolution returns error"), Error.IsEmpty());

	TestEqual(TEXT("State unchanged after invalid Mode"), FCalScreen::Current().Mode, BeforeInvalid.Mode);
	TestEqual(TEXT("State unchanged after invalid Quality"), FCalScreen::Current().Quality, BeforeInvalid.Quality);
	TestEqual(TEXT("State unchanged after invalid Resolution"), FCalScreen::Current().Resolution, BeforeInvalid.Resolution);

	// Restore clean default state before exiting test.
	CalyxScreenInternal::ResetSimulationForTest(Baseline);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsStartingGraphicsTest,
	"Calyx.Settings.StartingGraphics",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsStartingGraphicsTest::RunTest(const FString& Parameters)
{
	using Scalability::FQualityLevels;
	auto Levels = [](int32 Quality, float Drawn) { FQualityLevels Out; Out.SetFromSingleQualityLevel(Quality); Out.ResolutionQuality = Drawn; return Out; };
	FQualityLevels Start;
	CalyxScreenInternal::SetPresetForTest(Start, 2);

	// The presets cover every group, draw less the lower they go, and survive a level that does not exist.
	float Before = 0.f;
	for (int32 Quality = 0; Quality < 4; ++Quality)
	{
		FQualityLevels Preset;
		CalyxScreenInternal::SetPresetForTest(Preset, Quality);
		TestTrue(TEXT("Every group takes the preset"), Preset == Levels(Quality, Preset.ResolutionQuality));
		TestTrue(TEXT("A higher preset draws more"), Preset.ResolutionQuality > Before);
		Before = Preset.ResolutionQuality;
	}
	TestEqual(TEXT("Epic draws everything"), Before, 100.f);
	FQualityLevels Odd;
	CalyxScreenInternal::SetPresetForTest(Odd, 9);
	TestTrue(TEXT("Too high means Epic"), Odd == Levels(3, 100.f));

	// The engine's own start moves, whether saved as 100 or still unset on a new installation.
	for (const float Drawn : { 100.f, 0.f })
	{
		FQualityLevels Now = Levels(3, Drawn);
		float Limit = 0.f;
		CalyxScreenInternal::TuneForTest(Now, Limit, false, 165.f);
		TestTrue(TEXT("The engine's start becomes ours"), Now == Start);
		TestEqual(TEXT("Frames stop at the display's rate"), Limit, 165.f);
	}

	// Anything a player picked stays: a preset, a drawn resolution, or a single group.
	FQualityLevels OneGroup = Levels(3, 100.f);
	OneGroup.SetPostProcessQuality(2);
	for (const FQualityLevels& Picked : { Levels(0, 50.f), Levels(1, 100.f), Levels(2, 100.f), Levels(3, 80.f), OneGroup })
	{
		FQualityLevels Now = Picked;
		float Limit = 90.f;
		CalyxScreenInternal::TuneForTest(Now, Limit, false, 165.f);
		TestTrue(TEXT("A player's quality stays"), Now == Picked);
		TestEqual(TEXT("A player's frame limit stays"), Limit, 90.f);
	}

	FQualityLevels Now = Levels(3, 100.f);
	float Limit = 0.f;
	CalyxScreenInternal::TuneForTest(Now, Limit, true, 165.f);
	TestEqual(TEXT("VSync needs no second limit"), Limit, 0.f);
	CalyxScreenInternal::TuneForTest(Now, Limit, false, 0.f);
	TestEqual(TEXT("An unknown display sets no limit"), Limit, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSettingsFrameLimitTest,
	"Calyx.Settings.FrameLimit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSettingsFrameLimitTest::RunTest(const FString& Parameters)
{
	constexpr int32 Display = FCalScreen::FollowDisplay;

	// The choice is tried, kept or taken back like the other display rows, and F11 carries it along.
	FCalScreen Start;
	Start.FrameCap = 60;
	CalyxScreenInternal::ResetSimulationForTest(Start);
	FString Error;
	FCalScreen Next = Start;
	Next.FrameCap = 30;
	TestTrue(TEXT("30 can be tried"), Next.TryApply(Error));
	TestEqual(TEXT("30 is what runs"), FCalScreen::Current().FrameCap, 30);
	Next.Revert();
	TestEqual(TEXT("Taken back"), FCalScreen::Current().FrameCap, 60);
	Next.FrameCap = Display;
	TestTrue(TEXT("Display can be tried"), Next.TryApply(Error));
	Next.Confirm();
	FCalScreen Toggled = FCalScreen::Current();
	Toggled.Mode = 1;
	TestTrue(TEXT("Fullscreen toggles"), Toggled.TryApply(Error));
	Toggled.Confirm();
	TestEqual(TEXT("F11 leaves the choice"), FCalScreen::Current().FrameCap, Display);
	FCalScreen Bad = Toggled;
	Bad.FrameCap = -2;
	TestFalse(TEXT("A limit below the choices is refused"), Bad.TryApply(Error));
	CalyxScreenInternal::ResetSimulationForTest(Start);

	// What the engine is told, on a settings object of our own.
	UGameUserSettings* Settings = NewObject<UGameUserSettings>();
	Settings->SetVSyncEnabled(false);
	Settings->SetFrameRateLimit(0.f);
	CalyxScreenInternal::SetFrameLimitForTest(*Settings, 60, 0, 162.f);
	TestEqual(TEXT("60"), Settings->GetFrameRateLimit(), 60.f);
	CalyxScreenInternal::SetFrameLimitForTest(*Settings, Display, 60, 162.f);
	TestEqual(TEXT("Display"), Settings->GetFrameRateLimit(), 162.f);
	CalyxScreenInternal::SetFrameLimitForTest(*Settings, 0, Display, 162.f);
	TestEqual(TEXT("Off"), Settings->GetFrameRateLimit(), 0.f);
	Settings->SetFrameRateLimit(90.f);
	CalyxScreenInternal::SetFrameLimitForTest(*Settings, 90, 90, 162.f);
	TestEqual(TEXT("An unchanged choice leaves the number"), Settings->GetFrameRateLimit(), 90.f);
	Settings->SetVSyncEnabled(true);
	Settings->SetFrameRateLimit(0.f);
	CalyxScreenInternal::SetFrameLimitForTest(*Settings, 30, 0, 162.f);
	TestEqual(TEXT("No second limit beside VSync"), Settings->GetFrameRateLimit(), 0.f);

	// The choice survives a restart: written to a private file, dropped from memory, read again.
	const FTempSettingsFile Temp;
	const FString Ini = FConfigCacheIni::NormalizeConfigIniPath(Temp.Dir / TEXT("GameUserSettings.ini"));
	GConfig->Add(Ini, FConfigFile());
	TestEqual(TEXT("Nothing stored, none set"), CalyxScreenInternal::FrameChoiceForTest(Ini, 0.f, 162.f), 0);
	TestEqual(TEXT("The first launch's limit reads as Display"), CalyxScreenInternal::FrameChoiceForTest(Ini, 162.f, 162.f), Display);
	TestEqual(TEXT("A limit set by hand stays a number"), CalyxScreenInternal::FrameChoiceForTest(Ini, 90.f, 162.f), 90);
	for (const int32 Choice : { Display, 0, 120 })
	{
		GConfig->Add(Ini, FConfigFile()); // a file read back from disk is not written again
		CalyxScreenInternal::StoreFrameChoiceForTest(Ini, Choice);
		GConfig->Flush(true, Ini);
		FString Written;
		TestTrue(TEXT("On disk"), FFileHelper::LoadFileToString(Written, *Ini) && Written.Contains(FString::Printf(TEXT("FrameCap=%d"), Choice)));
		TestEqual(TEXT("Read back after a restart"), CalyxScreenInternal::FrameChoiceForTest(Ini, 162.f, 162.f), Choice);
	}
	GConfig->Flush(true, Ini);
	return true;
}

#endif
