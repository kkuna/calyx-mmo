#include "CalyxPreferences.h"

#include "CoreGlobals.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace
{
constexpr int32 BindCount = int32(ECalBind::Count);
constexpr int32 PrefsFileVersion = 1;
constexpr int32 MaxDesktopTestIdLength = 48;
constexpr int64 MaxPrefsFileBytes = 256 * 1024;

constexpr float MinSensitivity = 0.2f;
constexpr float MaxSensitivity = 3.0f;
constexpr float MinHudScale = 0.75f;
constexpr float MaxHudScale = 1.5f;
constexpr float MinVolume = 0.0f;
constexpr float MaxVolume = 1.0f;

struct FBindSpec
{
	ECalBind Action;
	const TCHAR* ConfigKey;
	const TCHAR* DisplayLabel;
	const FKey* DefaultKey;
};

// Order matches ECalBind exactly. Defaults match CalyxWorld.cpp and CalyxProfilePanel.cpp.
const FBindSpec BindSpecs[] =
{
	{ ECalBind::Forward,   TEXT("Forward"),   TEXT("Forward"),     &EKeys::W },
	{ ECalBind::Back,      TEXT("Back"),      TEXT("Back"),        &EKeys::S },
	{ ECalBind::Left,      TEXT("Left"),      TEXT("Left"),        &EKeys::A },
	{ ECalBind::Right,     TEXT("Right"),     TEXT("Right"),       &EKeys::D },
	{ ECalBind::Walk,      TEXT("Walk"),      TEXT("Walk"),        &EKeys::X },
	{ ECalBind::Sprint,    TEXT("Sprint"),    TEXT("Sprint"),      &EKeys::LeftShift },
	{ ECalBind::Jump,      TEXT("Jump"),      TEXT("Jump"),        &EKeys::E },
	{ ECalBind::Dodge,     TEXT("Dodge"),     TEXT("Dodge"),       &EKeys::SpaceBar },
	{ ECalBind::Slide,     TEXT("Slide"),     TEXT("Slide"),       &EKeys::LeftControl },
	{ ECalBind::Primary,   TEXT("Primary"),   TEXT("Attack"),      &EKeys::LeftMouseButton },
	{ ECalBind::Aim,       TEXT("Aim"),       TEXT("Aim / Guard"), &EKeys::RightMouseButton },
	{ ECalBind::Swap,      TEXT("Swap"),      TEXT("Swap Weapon"), &EKeys::Q },
	{ ECalBind::First,     TEXT("First"),     TEXT("Skill 1"),     &EKeys::One },
	{ ECalBind::Second,    TEXT("Second"),    TEXT("Skill 2"),     &EKeys::Two },
	{ ECalBind::Third,     TEXT("Third"),     TEXT("Skill 3"),     &EKeys::Three },
	{ ECalBind::Fourth,    TEXT("Fourth"),    TEXT("Skill 4"),     &EKeys::Four },
	{ ECalBind::Salve,     TEXT("Salve"),     TEXT("Salve"),       &EKeys::Five },
	{ ECalBind::Interact,  TEXT("Interact"),  TEXT("Interact"),    &EKeys::F },
	{ ECalBind::Character, TEXT("Character"), TEXT("Character"),   &EKeys::C },
	{ ECalBind::Inventory, TEXT("Inventory"), TEXT("Inventory"),   &EKeys::I },
	{ ECalBind::Names,     TEXT("Names"),     TEXT("Nameplates"),  &EKeys::H },
	{ ECalBind::Journal,   TEXT("Journal"),   TEXT("Journal"),     &EKeys::J },
	{ ECalBind::Map,       TEXT("Map"),       TEXT("Map"),         &EKeys::M },
	{ ECalBind::Workshop,  TEXT("Workshop"),  TEXT("Workshop"),    &EKeys::B },
};

static_assert(UE_ARRAY_COUNT(BindSpecs) == BindCount, "BindSpecs must cover every ECalBind entry.");

struct FAllowedKeyEntry
{
	const FKey* Key;
	const TCHAR* ShortLabel;
};

// Windows desktop keyboard + mouse allowlist. Common reserved keys (Esc, Tab, Enter, Alt, Win,
// F1-F12, Home, Tilde, lock/system keys) and non-desktop inputs (gamepad, touch, axes) are excluded.
const FAllowedKeyEntry AllowedDesktopKeys[] =
{
	// Letters
	{ &EKeys::A, TEXT("A") }, { &EKeys::B, TEXT("B") }, { &EKeys::C, TEXT("C") }, { &EKeys::D, TEXT("D") },
	{ &EKeys::E, TEXT("E") }, { &EKeys::F, TEXT("F") }, { &EKeys::G, TEXT("G") }, { &EKeys::H, TEXT("H") },
	{ &EKeys::I, TEXT("I") }, { &EKeys::J, TEXT("J") }, { &EKeys::K, TEXT("K") }, { &EKeys::L, TEXT("L") },
	{ &EKeys::M, TEXT("M") }, { &EKeys::N, TEXT("N") }, { &EKeys::O, TEXT("O") },
	{ &EKeys::Q, TEXT("Q") }, { &EKeys::R, TEXT("R") }, { &EKeys::S, TEXT("S") }, { &EKeys::T, TEXT("T") },
	{ &EKeys::U, TEXT("U") }, { &EKeys::V, TEXT("V") }, { &EKeys::W, TEXT("W") }, { &EKeys::X, TEXT("X") },
	{ &EKeys::Y, TEXT("Y") }, { &EKeys::Z, TEXT("Z") },

	// Number row
	{ &EKeys::Zero,  TEXT("0") }, { &EKeys::One,   TEXT("1") }, { &EKeys::Two,   TEXT("2") },
	{ &EKeys::Three, TEXT("3") }, { &EKeys::Four,  TEXT("4") }, { &EKeys::Five,  TEXT("5") },
	{ &EKeys::Six,   TEXT("6") }, { &EKeys::Seven, TEXT("7") }, { &EKeys::Eight, TEXT("8") },
	{ &EKeys::Nine,  TEXT("9") },

	// Numpad digits
	{ &EKeys::NumPadZero,  TEXT("Num0") }, { &EKeys::NumPadOne,   TEXT("Num1") }, { &EKeys::NumPadTwo,   TEXT("Num2") },
	{ &EKeys::NumPadThree, TEXT("Num3") }, { &EKeys::NumPadFour,  TEXT("Num4") }, { &EKeys::NumPadFive,  TEXT("Num5") },
	{ &EKeys::NumPadSix,   TEXT("Num6") }, { &EKeys::NumPadSeven, TEXT("Num7") }, { &EKeys::NumPadEight, TEXT("Num8") },
	{ &EKeys::NumPadNine,  TEXT("Num9") },

	// Shift, Control, Space, Arrows
	{ &EKeys::LeftShift,    TEXT("LShift") },
	{ &EKeys::RightShift,   TEXT("RShift") },
	{ &EKeys::LeftControl,  TEXT("LCtrl") },
	{ &EKeys::RightControl, TEXT("RCtrl") },
	{ &EKeys::SpaceBar,     TEXT("Space") },
	{ &EKeys::Up,           TEXT("Up") },
	{ &EKeys::Down,         TEXT("Down") },
	{ &EKeys::Left,         TEXT("Left") },
	{ &EKeys::Right,        TEXT("Right") },

	// Standard desktop punctuation
	{ &EKeys::Comma,        TEXT(",") },
	{ &EKeys::Period,       TEXT(".") },
	{ &EKeys::Slash,        TEXT("/") },
	{ &EKeys::Semicolon,    TEXT(";") },
	{ &EKeys::Apostrophe,   TEXT("'") },
	{ &EKeys::LeftBracket,  TEXT("[") },
	{ &EKeys::RightBracket, TEXT("]") },
	{ &EKeys::Hyphen,       TEXT("-") },
	{ &EKeys::Equals,       TEXT("=") },
	{ &EKeys::Backslash,    TEXT("\\") },

	// Desktop mouse buttons including side buttons
	{ &EKeys::LeftMouseButton,   TEXT("LMB") },
	{ &EKeys::RightMouseButton,  TEXT("RMB") },
	{ &EKeys::MiddleMouseButton, TEXT("MMB") },
	{ &EKeys::ThumbMouseButton,  TEXT("MB4") },
	{ &EKeys::ThumbMouseButton2, TEXT("MB5") },
};

bool IsValidAction(ECalBind Action)
{
	const int32 Index = int32(Action);
	return Index >= 0 && Index < BindCount;
}

const FAllowedKeyEntry* FindAllowedKey(const FKey& Key)
{
	if (Key.GetFName().IsNone())
	{
		return nullptr;
	}
	for (const FAllowedKeyEntry& Entry : AllowedDesktopKeys)
	{
		if (*Entry.Key == Key)
		{
			return &Entry;
		}
	}
	return nullptr;
}

FString FormatConciseKey(const FKey& Key)
{
	if (const FAllowedKeyEntry* Entry = FindAllowedKey(Key))
	{
		return FString(Entry->ShortLabel);
	}
	if (Key.GetFName().IsNone())
	{
		return TEXT("Unbound");
	}
	return Key.GetDisplayName(false).ToString();
}

const TCHAR* ReservedKeyReason(const FKey& Key)
{
	if (Key == EKeys::Escape) return TEXT("Esc is reserved.");
	if (Key == EKeys::Tab) return TEXT("Tab is reserved.");
	if (Key == EKeys::P) return TEXT("P opens the party panel.");
	if (Key == EKeys::Enter) return TEXT("Enter is reserved.");
	if (Key == EKeys::LeftAlt || Key == EKeys::RightAlt) return TEXT("Alt is reserved.");
	if (Key == EKeys::LeftCommand || Key == EKeys::RightCommand) return TEXT("Windows key is reserved.");
	if (Key == EKeys::Home) return TEXT("Home is reserved.");
	if (Key == EKeys::Tilde) return TEXT("Console key is reserved.");
	if (Key == EKeys::Pause || Key == EKeys::CapsLock || Key == EKeys::NumLock || Key == EKeys::ScrollLock)
	{
		return TEXT("System key is reserved.");
	}
	if (Key == EKeys::F1 || Key == EKeys::F2 || Key == EKeys::F3 || Key == EKeys::F4
		|| Key == EKeys::F5 || Key == EKeys::F6 || Key == EKeys::F7 || Key == EKeys::F8
		|| Key == EKeys::F9 || Key == EKeys::F10 || Key == EKeys::F11 || Key == EKeys::F12)
	{
		return TEXT("Function keys are reserved.");
	}
	if (Key == EKeys::BackSpace || Key == EKeys::Delete || Key == EKeys::Insert
		|| Key == EKeys::PageUp || Key == EKeys::PageDown || Key == EKeys::End)
	{
		return TEXT("System navigation key is reserved.");
	}
	return nullptr;
}

float ClampFiniteFloat(float Value, float DefaultValue, float MinValue, float MaxValue)
{
	if (!FMath::IsFinite(Value))
	{
		return DefaultValue;
	}
	return FMath::Clamp(Value, MinValue, MaxValue);
}

bool TryParseStrictFloat(const FString& Raw, float& OutValue)
{
	const FString Trimmed = Raw.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Len() > 32)
	{
		return false;
	}
	if (!Trimmed.IsNumeric() || !Trimmed.GetCharArray().ContainsByPredicate([](TCHAR Char) { return FChar::IsDigit(Char); }))
	{
		return false;
	}
	const float AsFloat = FCString::Atof(*Trimmed);
	if (!FMath::IsFinite(AsFloat))
	{
		return false;
	}
	OutValue = AsFloat;
	return true;
}

bool TryParseStrictBool(const FString& Raw, bool& OutValue)
{
	const FString Trimmed = Raw.TrimStartAndEnd();
	if (Trimmed.Equals(TEXT("true"), ESearchCase::IgnoreCase)
		|| Trimmed.Equals(TEXT("1"))
		|| Trimmed.Equals(TEXT("yes"), ESearchCase::IgnoreCase)
		|| Trimmed.Equals(TEXT("on"), ESearchCase::IgnoreCase))
	{
		OutValue = true;
		return true;
	}
	if (Trimmed.Equals(TEXT("false"), ESearchCase::IgnoreCase)
		|| Trimmed.Equals(TEXT("0"))
		|| Trimmed.Equals(TEXT("no"), ESearchCase::IgnoreCase)
		|| Trimmed.Equals(TEXT("off"), ESearchCase::IgnoreCase))
	{
		OutValue = false;
		return true;
	}
	return false;
}

bool TryParseAllowedKeyName(const FString& Raw, FKey& OutKey)
{
	const FString Trimmed = Raw.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Len() > 64)
	{
		return false;
	}
	for (const FAllowedKeyEntry& Entry : AllowedDesktopKeys)
	{
		if (Trimmed.Equals(Entry.Key->GetFName().ToString(), ESearchCase::IgnoreCase))
		{
			OutKey = *Entry.Key;
			return true;
		}
	}
	return false;
}

// These actions are also available inside the character and inventory tabs. Do not
// let a rebind displace navigation, orbit, confirmation or a fixed editing shortcut.
bool CompatibleWithSheet(ECalBind Action, const FKey& Key)
{
	if (Action != ECalBind::Character && Action != ECalBind::Inventory && Action != ECalBind::Salve) return true;
	return Key != EKeys::LeftControl && Key != EKeys::RightControl
		&& Key != EKeys::Left && Key != EKeys::Right && Key != EKeys::Up && Key != EKeys::Down
		&& Key != EKeys::A && Key != EKeys::D && Key != EKeys::V && Key != EKeys::H
		&& Key != EKeys::U && Key != EKeys::R && Key != EKeys::SpaceBar
		&& Key != EKeys::LeftMouseButton && Key != EKeys::RightMouseButton;
}

// Guarantees every action owns a unique, valid, non-reserved desktop key.
void RepairBindings(FKey (&Keys)[BindCount])
{
	FKey Desired[BindCount];
	for (int32 i = 0; i < BindCount; ++i)
	{
		const FAllowedKeyEntry* Entry = FindAllowedKey(Keys[i]);
		Desired[i] = Entry && CompatibleWithSheet(ECalBind(i), *Entry->Key) ? *Entry->Key : EKeys::Invalid;
		Keys[i] = EKeys::Invalid;
	}

	TSet<FKey> Used;
	Used.Reserve(BindCount);

	// 1. Honor valid unique requested bindings first.
	for (int32 i = 0; i < BindCount; ++i)
	{
		if (Desired[i].IsValid() && !Used.Contains(Desired[i]))
		{
			Keys[i] = Desired[i];
			Used.Add(Desired[i]);
		}
	}

	// 2. Restore an action's own default key whenever it is free.
	for (int32 i = 0; i < BindCount; ++i)
	{
		if (!Keys[i].IsValid())
		{
			const FKey DefaultKey = *BindSpecs[i].DefaultKey;
			if (!Used.Contains(DefaultKey))
			{
				Keys[i] = DefaultKey;
				Used.Add(DefaultKey);
			}
		}
	}

	// 3. Fill any remaining slot from freed default keys, then the desktop allowlist.
	for (int32 i = 0; i < BindCount; ++i)
	{
		if (Keys[i].IsValid())
		{
			continue;
		}
		for (const FBindSpec& Spec : BindSpecs)
		{
			const FKey Candidate = *Spec.DefaultKey;
			if (!Used.Contains(Candidate) && CompatibleWithSheet(ECalBind(i), Candidate))
			{
				Keys[i] = Candidate;
				Used.Add(Candidate);
				break;
			}
		}
		if (!Keys[i].IsValid())
		{
			for (const FAllowedKeyEntry& Entry : AllowedDesktopKeys)
			{
				if (!Used.Contains(*Entry.Key) && CompatibleWithSheet(ECalBind(i), *Entry.Key))
				{
					Keys[i] = *Entry.Key;
					Used.Add(*Entry.Key);
					break;
				}
			}
		}
	}
}

void SanitizeInPlace(FCalPreferences& Prefs)
{
	Prefs.Sensitivity = ClampFiniteFloat(Prefs.Sensitivity, 1.f, MinSensitivity, MaxSensitivity);
	Prefs.Scale = ClampFiniteFloat(Prefs.Scale, 1.f, MinHudScale, MaxHudScale);
	Prefs.Master = ClampFiniteFloat(Prefs.Master, 1.f, MinVolume, MaxVolume);
	Prefs.Effects = ClampFiniteFloat(Prefs.Effects, 1.f, MinVolume, MaxVolume);
	Prefs.Ambience = ClampFiniteFloat(Prefs.Ambience, 1.f, MinVolume, MaxVolume);
	RepairBindings(Prefs.Keys);
}

bool IsStrictAsciiAlnum(const FString& Value)
{
	if (Value.IsEmpty() || Value.Len() > MaxDesktopTestIdLength)
	{
		return false;
	}
	for (const TCHAR Ch : Value)
	{
		const bool bAlphaNum = (Ch >= TEXT('a') && Ch <= TEXT('z'))
			|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
			|| (Ch >= TEXT('0') && Ch <= TEXT('9'));
		if (!bAlphaNum)
		{
			return false;
		}
	}
	return true;
}

bool TryExtractExactFlagValue(const TCHAR* CmdLine, const TCHAR* FlagWithEquals, FString& OutValue)
{
	OutValue.Reset();
	if (!CmdLine || !FlagWithEquals)
	{
		return false;
	}
	const int32 PrefixLen = FCString::Strlen(FlagWithEquals);
	const TCHAR* Cursor = CmdLine;
	while ((Cursor = FCString::Stristr(Cursor, FlagWithEquals)) != nullptr)
	{
		const bool bAtTokenStart = (Cursor == CmdLine) || FChar::IsWhitespace(Cursor[-1]);
		if (bAtTokenStart)
		{
			const TCHAR* ValStart = Cursor + PrefixLen;
			const TCHAR* ValEnd = ValStart;
			while (*ValEnd != TEXT('\0') && !FChar::IsWhitespace(*ValEnd))
			{
				++ValEnd;
			}
			OutValue = FString::ConstructFromPtrSize(ValStart, int32(ValEnd - ValStart));
			return true;
		}
		Cursor += PrefixLen;
	}
	return false;
}

FString ResolveFilePathInternal(
	const TCHAR* CmdLine,
	bool bWithEditor,
	bool bDedicatedServer,
	bool bCommandlet,
	bool bCanEverRender,
	const FString& ProjectSavedDir,
	const FString& UserSettingsDir)
{
	if (!CmdLine)
	{
		CmdLine = TEXT("");
	}

	// Headless servers, commandlets, NullRHI, and automated pilots never read or write user prefs.
	if (bDedicatedServer || bCommandlet || !bCanEverRender
		|| FParse::Param(CmdLine, TEXT("nullrhi"))
		|| FParse::Param(CmdLine, TEXT("HuntTest"))
		|| FParse::Param(CmdLine, TEXT("CalyxPilot")))
	{
		return FString();
	}

	if (FParse::Param(CmdLine, TEXT("RenderOffscreen")))
	{
		if (!bWithEditor)
		{
			return FString();
		}
		FString TestId;
		if (!TryExtractExactFlagValue(CmdLine, TEXT("-CalyxDesktopTest="), TestId)
			|| !IsStrictAsciiAlnum(TestId)
			|| ProjectSavedDir.IsEmpty())
		{
			return FString();
		}
		return FPaths::ConvertRelativePathToFull(
			FPaths::Combine(ProjectSavedDir, TEXT("DesktopTests"), TestId, TEXT("Preferences.ini")));
	}

	if (UserSettingsDir.IsEmpty())
	{
		return FString();
	}
	return FPaths::ConvertRelativePathToFull(
		FPaths::Combine(UserSettingsDir, TEXT("Calyx"), TEXT("Preferences.ini")));
}

FString SerializeIni(const FCalPreferences& RawPrefs)
{
	FCalPreferences Clean = RawPrefs;
	SanitizeInPlace(Clean);

	FString Out;
	Out.Reserve(1024);
	Out += TEXT("[Calyx.Preferences]\n");
	Out += FString::Printf(TEXT("Version=%d\n"), PrefsFileVersion);
	Out += FString::Printf(TEXT("Sensitivity=%.4f\n"), Clean.Sensitivity);
	Out += FString::Printf(TEXT("InvertY=%s\n"), Clean.bInvertY ? TEXT("true") : TEXT("false"));
	Out += FString::Printf(TEXT("ReduceShake=%s\n"), Clean.bReduceShake ? TEXT("true") : TEXT("false"));
	Out += FString::Printf(TEXT("Numbers=%s\n"), Clean.bNumbers ? TEXT("true") : TEXT("false"));
	Out += FString::Printf(TEXT("Nameplates=%s\n"), Clean.bNameplates ? TEXT("true") : TEXT("false"));
	Out += FString::Printf(TEXT("Compass=%s\n"), Clean.bCompass ? TEXT("true") : TEXT("false"));
	Out += FString::Printf(TEXT("Log=%s\n"), Clean.bLog ? TEXT("true") : TEXT("false"));
	Out += FString::Printf(TEXT("Scale=%.4f\n"), Clean.Scale);
	Out += FString::Printf(TEXT("Master=%.4f\n"), Clean.Master);
	Out += FString::Printf(TEXT("Effects=%.4f\n"), Clean.Effects);
	Out += FString::Printf(TEXT("Ambience=%.4f\n"), Clean.Ambience);
	Out += TEXT("\n[Calyx.Bindings]\n");
	for (int32 i = 0; i < BindCount; ++i)
	{
		Out += FString::Printf(TEXT("%s=%s\n"), BindSpecs[i].ConfigKey, *Clean.Keys[i].GetFName().ToString());
	}
	return Out;
}

bool LoadPreferencesFromPath(FCalPreferences& OutPrefs, const FString& Path)
{
	OutPrefs = FCalPreferences();
	if (Path.IsEmpty())
	{
		return false;
	}

	IFileManager& FileManager = IFileManager::Get();
	const int64 Size = FileManager.FileSize(*Path);
	if (Size <= 0 || Size > MaxPrefsFileBytes)
	{
		return false;
	}

	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *Path))
	{
		return false;
	}

	// Strip UTF-8 BOM if present.
	if (!Content.IsEmpty() && Content[0] == TCHAR(0xFEFF))
	{
		Content.RightChopInline(1, EAllowShrinking::No);
	}

	enum class ESection : uint8
	{
		None,
		Preferences,
		Bindings,
	};

	ESection Section = ESection::None;
	FKey ParsedKeys[BindCount];
	for (int32 i = 0; i < BindCount; ++i)
	{
		ParsedKeys[i] = EKeys::Invalid;
	}

	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines, /*bCullEmpty=*/true);
	for (FString& Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line[0] == TEXT(';') || Line[0] == TEXT('#'))
		{
			continue;
		}
		if (Line[0] == TEXT('[') && Line[Line.Len() - 1] == TEXT(']'))
		{
			const FString Header = Line.Mid(1, Line.Len() - 2).TrimStartAndEnd();
			if (Header.Equals(TEXT("Calyx.Preferences"), ESearchCase::IgnoreCase))
			{
				Section = ESection::Preferences;
			}
			else if (Header.Equals(TEXT("Calyx.Bindings"), ESearchCase::IgnoreCase))
			{
				Section = ESection::Bindings;
			}
			else
			{
				Section = ESection::None;
			}
			continue;
		}

		int32 EqIndex = INDEX_NONE;
		if (!Line.FindChar(TEXT('='), EqIndex) || EqIndex <= 0)
		{
			continue;
		}

		const FString Key = Line.Left(EqIndex).TrimStartAndEnd();
		const FString Value = Line.Mid(EqIndex + 1).TrimStartAndEnd();

		if (Section == ESection::Preferences)
		{
			float FloatVal = 0.f;
			bool BoolVal = false;
			if (Key.Equals(TEXT("Sensitivity"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictFloat(Value, FloatVal))
				{
					OutPrefs.Sensitivity = ClampFiniteFloat(FloatVal, OutPrefs.Sensitivity, MinSensitivity, MaxSensitivity);
				}
			}
			else if (Key.Equals(TEXT("InvertY"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictBool(Value, BoolVal)) OutPrefs.bInvertY = BoolVal;
			}
			else if (Key.Equals(TEXT("ReduceShake"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictBool(Value, BoolVal)) OutPrefs.bReduceShake = BoolVal;
			}
			else if (Key.Equals(TEXT("Numbers"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictBool(Value, BoolVal)) OutPrefs.bNumbers = BoolVal;
			}
			else if (Key.Equals(TEXT("Nameplates"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictBool(Value, BoolVal)) OutPrefs.bNameplates = BoolVal;
			}
			else if (Key.Equals(TEXT("Compass"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictBool(Value, BoolVal)) OutPrefs.bCompass = BoolVal;
			}
			else if (Key.Equals(TEXT("Log"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictBool(Value, BoolVal)) OutPrefs.bLog = BoolVal;
			}
			else if (Key.Equals(TEXT("Scale"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictFloat(Value, FloatVal))
				{
					OutPrefs.Scale = ClampFiniteFloat(FloatVal, OutPrefs.Scale, MinHudScale, MaxHudScale);
				}
			}
			else if (Key.Equals(TEXT("Master"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictFloat(Value, FloatVal))
				{
					OutPrefs.Master = ClampFiniteFloat(FloatVal, OutPrefs.Master, MinVolume, MaxVolume);
				}
			}
			else if (Key.Equals(TEXT("Effects"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictFloat(Value, FloatVal))
				{
					OutPrefs.Effects = ClampFiniteFloat(FloatVal, OutPrefs.Effects, MinVolume, MaxVolume);
				}
			}
			else if (Key.Equals(TEXT("Ambience"), ESearchCase::IgnoreCase))
			{
				if (TryParseStrictFloat(Value, FloatVal))
				{
					OutPrefs.Ambience = ClampFiniteFloat(FloatVal, OutPrefs.Ambience, MinVolume, MaxVolume);
				}
			}
		}
		else if (Section == ESection::Bindings)
		{
			for (int32 i = 0; i < BindCount; ++i)
			{
				if (Key.Equals(BindSpecs[i].ConfigKey, ESearchCase::IgnoreCase))
				{
					FKey Candidate;
					if (TryParseAllowedKeyName(Value, Candidate))
					{
						ParsedKeys[i] = Candidate;
					}
					break;
				}
			}
		}
	}

	for (int32 i = 0; i < BindCount; ++i)
	{
		OutPrefs.Keys[i] = ParsedKeys[i];
	}
	SanitizeInPlace(OutPrefs);
	return true;
}

bool SavePreferencesToPath(const FCalPreferences& Prefs, const FString& Path)
{
	if (Path.IsEmpty())
	{
		return false;
	}

	IFileManager& FileManager = IFileManager::Get();
	const FString Directory = FPaths::GetPath(Path);
	if (!Directory.IsEmpty() && !FileManager.MakeDirectory(*Directory, /*Tree=*/true))
	{
		return false;
	}

	const FString Payload = SerializeIni(Prefs);
	const FString TempPath = Path + TEXT(".tmp.") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (!FFileHelper::SaveStringToFile(
			Payload,
			*TempPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		FileManager.Delete(*TempPath, false, true, true);
		return false;
	}

	if (!FileManager.Move(*Path, *TempPath, /*Replace=*/true, /*EvenIfReadOnly=*/true, /*Attributes=*/false, /*bDoNotRetryOrError=*/true))
	{
		FileManager.Delete(*TempPath, false, true, true);
		return false;
	}

	return true;
}
} // namespace

FCalPreferences::FCalPreferences()
{
	for (int32 i = 0; i < BindCount; ++i)
	{
		Keys[i] = *BindSpecs[i].DefaultKey;
	}
}

bool FCalPreferences::Rebind(ECalBind Action, FKey NewKey, FString& Feedback)
{
	Feedback.Reset();
	if (!IsValidAction(Action))
	{
		Feedback = TEXT("Invalid action.");
		return false;
	}

	if (NewKey.GetFName().IsNone() || NewKey == EKeys::AnyKey)
	{
		Feedback = TEXT("Unsupported input.");
		return false;
	}

	if (const TCHAR* Reason = ReservedKeyReason(NewKey))
	{
		Feedback = Reason;
		return false;
	}

	const FAllowedKeyEntry* Allowed = FindAllowedKey(NewKey);
	if (!Allowed)
	{
		Feedback = TEXT("Use a keyboard key or mouse button.");
		return false;
	}

	const FKey CanonicalKey = *Allowed->Key;
	if (!CompatibleWithSheet(Action, CanonicalKey))
	{
		Feedback = TEXT("Choose a key that is free in the character sheet.");
		return false;
	}
	const int32 TargetIndex = int32(Action);
	const FKey PreviousKey = Keys[TargetIndex];

	if (PreviousKey == CanonicalKey)
	{
		Feedback = FString::Printf(TEXT("%s is already %s."), Label(Action), Allowed->ShortLabel);
		return true;
	}

	int32 ConflictIndex = INDEX_NONE;
	for (int32 i = 0; i < BindCount; ++i)
	{
		if (i != TargetIndex && Keys[i] == CanonicalKey)
		{
			ConflictIndex = i;
			break;
		}
	}

	if (ConflictIndex != INDEX_NONE)
	{
		if (!FindAllowedKey(PreviousKey) || !CompatibleWithSheet(ECalBind(ConflictIndex), PreviousKey))
		{
			Feedback = TEXT("Current binding cannot be swapped.");
			return false;
		}
		Keys[TargetIndex] = CanonicalKey;
		Keys[ConflictIndex] = PreviousKey;
		Feedback = FString::Printf(
			TEXT("%s set to %s (swapped with %s)."),
			Label(Action),
			Allowed->ShortLabel,
			Label(ECalBind(ConflictIndex)));
		return true;
	}

	Keys[TargetIndex] = CanonicalKey;
	Feedback = FString::Printf(TEXT("%s set to %s."), Label(Action), Allowed->ShortLabel);
	return true;
}

const TCHAR* FCalPreferences::Label(ECalBind Action)
{
	if (!IsValidAction(Action))
	{
		return TEXT("");
	}
	return BindSpecs[int32(Action)].DisplayLabel;
}

FString FCalPreferences::KeyLabel(ECalBind Action) const
{
	if (!IsValidAction(Action))
	{
		return TEXT("");
	}
	return FormatConciseKey(Keys[int32(Action)]);
}

FString FCalPreferences::FilePath()
{
	const bool bWithEditor =
#if WITH_EDITOR
		true;
#else
		false;
#endif
	return ResolveFilePathInternal(
		FCommandLine::Get(),
		bWithEditor,
		IsRunningDedicatedServer(),
		IsRunningCommandlet(),
		FApp::CanEverRender(),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Saved")), // for checks only, wherever -UserDir puts the rest
		FPlatformProcess::UserSettingsDir());
}

void FCalPreferences::Load()
{
	const FString Path = FilePath();
	LoadPreferencesFromPath(*this, Path);
}

bool FCalPreferences::Save() const
{
	// Paired windows have no unique owner for the desktop preferences.
	if (FParse::Param(FCommandLine::Get(), TEXT("CalyxTwoWindows"))) return true;
	const FString Path = FilePath();
	return SavePreferencesToPath(*this, Path);
}

#if WITH_DEV_AUTOMATION_TESTS
namespace CalyxPrefsInternal
{
bool LoadFromFileForTest(FCalPreferences& OutPrefs, const FString& Path)
{
	return LoadPreferencesFromPath(OutPrefs, Path);
}

bool SaveToFileForTest(const FCalPreferences& Prefs, const FString& Path)
{
	return SavePreferencesToPath(Prefs, Path);
}

FString ResolveFilePathForTest(
	const TCHAR* CmdLine,
	bool bWithEditor,
	bool bDedicatedServer,
	bool bCommandlet,
	bool bCanEverRender,
	const FString& ProjectSavedDir,
	const FString& UserSettingsDir)
{
	return ResolveFilePathInternal(
		CmdLine,
		bWithEditor,
		bDedicatedServer,
		bCommandlet,
		bCanEverRender,
		ProjectSavedDir,
		UserSettingsDir);
}
} // namespace CalyxPrefsInternal
#endif
