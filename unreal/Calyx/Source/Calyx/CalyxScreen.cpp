#include "CalyxScreen.h"

#include "ComponentRecreateRenderStateContext.h"
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "RHI.h"
#include "Scalability.h"
#include "UnrealClient.h"
#include "UnrealEngine.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
constexpr int32 MinMode = 0; // Windowed
constexpr int32 MaxMode = 2; // Exclusive
constexpr int32 MinQuality = 0; // Low
constexpr int32 MaxQuality = 3; // Epic
constexpr int32 StartQuality = 2; // High
constexpr int32 TuningVersion = 1;
constexpr int32 MinResWidth = 800;
constexpr int32 MinResHeight = 600;
constexpr int32 MinChoiceWidth = 1280;
constexpr int32 MinChoiceHeight = 720;
constexpr int32 MaxResWidth = 15360;
constexpr int32 MaxResHeight = 8640;
constexpr int32 MaxFrameCap = 1000;
const TCHAR* const GraphicsSection = TEXT("Calyx.Graphics");
const TCHAR* const FrameCapKey = TEXT("FrameCap");

struct FSimulatedScreenState
{
	FCalScreen Active;
	FCalScreen Confirmed;
	bool bHasPending = false;
	bool bVSync = false;
};

struct FRealScreenRevertState
{
	bool bHasPending = false;
	EWindowMode::Type ConfirmedWindowMode = EWindowMode::Windowed;
	FIntPoint ConfirmedResolution = FIntPoint(1280, 720);
	Scalability::FQualityLevels ConfirmedScalability;
	int32 PendingQuality = 2;
	float ConfirmedFrameLimit = 0.f;
	int32 PendingFrameCap = 0;
};

FSimulatedScreenState& SimState()
{
	static FSimulatedScreenState State;
	return State;
}

FRealScreenRevertState& RealState()
{
	static FRealScreenRevertState State;
	return State;
}

bool HasCommandLineFlag(const TCHAR* CmdLine, const TCHAR* FlagPrefix)
{
	if (!CmdLine || !FlagPrefix)
	{
		return false;
	}
	const int32 Len = FCString::Strlen(FlagPrefix);
	const TCHAR* Cursor = CmdLine;
	while ((Cursor = FCString::Stristr(Cursor, FlagPrefix)) != nullptr)
	{
		const bool bAtStart = (Cursor == CmdLine) || FChar::IsWhitespace(Cursor[-1]);
		if (bAtStart)
		{
			const TCHAR Next = Cursor[Len];
			if (Next == TEXT('\0') || Next == TEXT('=') || FChar::IsWhitespace(Next))
			{
				return true;
			}
		}
		Cursor += Len;
	}
	return false;
}

EWindowMode::Type ModeToWindowMode(int32 Mode)
{
	switch (Mode)
	{
	case 1:  return EWindowMode::WindowedFullscreen;
	case 2:  return EWindowMode::Fullscreen;
	case 0:
	default: return EWindowMode::Windowed;
	}
}

int32 WindowModeToMode(EWindowMode::Type WindowMode)
{
	switch (WindowMode)
	{
	case EWindowMode::WindowedFullscreen: return 1;
	case EWindowMode::Fullscreen:         return 2;
	case EWindowMode::Windowed:
	default:                              return 0;
	}
}

bool EvaluateSimulatedInternal(
	const TCHAR* CmdLine,
	bool bDedicatedServer,
	bool bCommandlet,
	bool bCanEverRender,
	bool bAutomationTesting,
	bool bIsEditor,
	bool bHasLiveViewport)
{
	if (!CmdLine)
	{
		CmdLine = TEXT("");
	}

	if (bDedicatedServer || bCommandlet || !bCanEverRender || bAutomationTesting || bIsEditor || !bHasLiveViewport)
	{
		return true;
	}

	if (FParse::Param(CmdLine, TEXT("nullrhi"))
		|| FParse::Param(CmdLine, TEXT("RenderOffscreen"))
		|| FParse::Param(CmdLine, TEXT("CalyxTwoWindows"))
		|| FParse::Param(CmdLine, TEXT("HuntTest"))
		|| FParse::Param(CmdLine, TEXT("CalyxPilot"))
		|| HasCommandLineFlag(CmdLine, TEXT("-CalyxDesktopTest")))
	{
		return true;
	}

	return false;
}

TArray<FIntPoint> DefaultDesktopChoices()
{
	return {
		FIntPoint(1280, 720),
		FIntPoint(1600, 900),
		FIntPoint(1920, 1080),
		FIntPoint(2560, 1440),
	};
}

FIntPoint QueryDesktopResolution(const UGameUserSettings* Settings)
{
	if (Settings)
	{
		const FIntPoint FromSettings = Settings->GetDesktopResolution();
		if (FromSettings.X >= MinResWidth && FromSettings.Y >= MinResHeight)
		{
			return FromSettings;
		}
	}
	FDisplayMetrics Metrics;
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().GetCachedDisplayMetrics(Metrics);
	}
	else if (FApp::CanEverRender())
	{
		FDisplayMetrics::RebuildDisplayMetrics(Metrics);
	}
	if (Metrics.PrimaryDisplayWidth >= MinResWidth && Metrics.PrimaryDisplayHeight >= MinResHeight)
	{
		return FIntPoint(Metrics.PrimaryDisplayWidth, Metrics.PrimaryDisplayHeight);
	}
	return FIntPoint::ZeroValue;
}

int32 InferQualityLevel(const UGameUserSettings& Settings)
{
	const int32 Overall = Settings.GetOverallScalabilityLevel();
	if (Overall >= MinQuality)
	{
		return FMath::Clamp(Overall, MinQuality, MaxQuality);
	}

	// Custom or mixed scalability levels: infer nearest desktop tier from core visual groups.
	const int32 Sum = Settings.GetShadowQuality()
		+ Settings.GetGlobalIlluminationQuality()
		+ Settings.GetFoliageQuality()
		+ Settings.GetPostProcessingQuality();
	return FMath::Clamp((Sum + 2) / 4, MinQuality, MaxQuality);
}

/** Each preset also picks how much of the screen is drawn before temporal upscaling fills in the rest. */
void SetPreset(Scalability::FQualityLevels& Levels, int32 Quality)
{
	static constexpr float DrawnPercent[] = { 50.f, 58.f, 67.f, 100.f };
	Quality = FMath::Clamp(Quality, MinQuality, MaxQuality);
	Levels.SetFromSingleQualityLevel(Quality);
	Levels.ResolutionQuality = DrawnPercent[Quality];
}

/** What the engine gives a new player: every group on Epic, all of the screen drawn. A new installation stores that as 0. */
bool IsUntouched(const Scalability::FQualityLevels& Levels)
{
	Scalability::FQualityLevels Epic;
	Epic.SetFromSingleQualityLevel(MaxQuality);
	Epic.ResolutionQuality = Levels.ResolutionQuality;
	return Levels == Epic && (Levels.ResolutionQuality <= 0.f || Levels.ResolutionQuality >= 99.5f);
}

/** The starting settings for an installation that still has the engine's. Anything a player picked stays. */
void Tune(Scalability::FQualityLevels& Levels, float& FrameLimit, bool bVSync, float DisplayRate)
{
	if (IsUntouched(Levels)) SetPreset(Levels, StartQuality);
	if (FrameLimit <= 0.f && !bVSync) FrameLimit = DisplayRate; // VSync already holds the rate, and a second limit beside it judders
}

/** The refresh rate the desktop is running at now, or 0 when the platform cannot say. */
uint32 DesktopRefreshRate()
{
#if PLATFORM_WINDOWS
	DEVMODEW Mode = {};
	Mode.dmSize = sizeof(Mode);
	if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &Mode) && Mode.dmDisplayFrequency > 1) return Mode.dmDisplayFrequency;
#endif
	return 0;
}

/**
 * Frames beyond the display's refresh are never seen. They only keep the graphics card at full load.
 * Three under the rate keeps a variable-refresh display inside its range, where it shows each frame whole.
 */
float DisplayFrameLimit(const FIntPoint& DesktopRes)
{
	uint32 Rate = DesktopRefreshRate();
	FScreenResolutionArray Supported;
	if (Rate == 0 && GDynamicRHI && RHIGetAvailableResolutions(Supported, /*bIgnoreRefreshRate=*/false))
	{
		for (const FScreenResolutionRHI& Entry : Supported)
		{
			if (int32(Entry.Width) == DesktopRes.X && int32(Entry.Height) == DesktopRes.Y)
			{
				Rate = FMath::Max(Rate, Entry.RefreshRate);
			}
		}
	}
	return Rate >= 50 ? float(Rate - 3) : 0.f;
}

/** What the player chose. Settings from before the choice was stored hold only the engine's number. */
int32 FrameChoice(const FString& Ini, float SavedLimit, float DisplayRate)
{
	int32 Stored = 0;
	if (GConfig && GConfig->GetInt(GraphicsSection, FrameCapKey, Stored, Ini)) return Stored;
	const int32 Limit = FMath::RoundToInt(SavedLimit);
	if (Limit <= 0) return 0;
	return DisplayRate > 0.f && Limit == int32(DisplayRate) ? FCalScreen::FollowDisplay : Limit;
}

void StoreFrameChoice(const FString& Ini, int32 Choice)
{
	if (GConfig) GConfig->SetInt(GraphicsSection, FrameCapKey, Choice, Ini);
}

/** The number the engine is given for a choice. */
float FrameNumber(int32 Choice, float DisplayRate)
{
	return Choice == FCalScreen::FollowDisplay ? DisplayRate : float(FMath::Max(Choice, 0));
}

/** Only a different choice replaces the limit: F11 and a new preset must leave it be. */
void SetFrameLimit(UGameUserSettings& Settings, int32 Choice, int32 Before, float DisplayRate)
{
	if (Choice != Before && !Settings.IsVSyncEnabled()) Settings.SetFrameRateLimit(FrameNumber(Choice, DisplayRate));
}

/** Runs once per installation. The engine starts every player on Epic at full resolution without a frame limit. */
void TuneOnce()
{
	int32 Done = 0;
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings || !GConfig || FCalScreen::Simulated()) return;
	GConfig->GetInt(GraphicsSection, TEXT("Tuning"), Done, GGameUserSettingsIni);
	if (Done >= TuningVersion) return;

	const float Before = Settings->GetFrameRateLimit();
	float FrameLimit = Before;
	Tune(Settings->ScalabilityQuality, FrameLimit, Settings->IsVSyncEnabled(), DisplayFrameLimit(QueryDesktopResolution(Settings)));
	int32 Chosen = 0;
	if (!GConfig->GetInt(GraphicsSection, FrameCapKey, Chosen, GGameUserSettingsIni)) // a choice already made stays
	{
		Settings->SetFrameRateLimit(FrameLimit);
		if (FrameLimit != Before) StoreFrameChoice(GGameUserSettingsIni, FCalScreen::FollowDisplay);
	}
	{
		FGlobalComponentRecreateRenderStateContext RecreateContext;
		Settings->ApplyNonResolutionSettings(); // never the window or its resolution
	}
	GConfig->SetInt(GraphicsSection, TEXT("Tuning"), TuningVersion, GGameUserSettingsIni);
	Settings->SaveSettings();
}

/** "Display" means this screen's rate, which may not be the one it was when chosen. */
void FollowDisplayRate()
{
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	int32 Choice = 0;
	if (!Settings || !GConfig || FCalScreen::Simulated() || Settings->IsVSyncEnabled()
		|| !GConfig->GetInt(GraphicsSection, FrameCapKey, Choice, GGameUserSettingsIni) || Choice != FCalScreen::FollowDisplay) return;
	const float Limit = DisplayFrameLimit(QueryDesktopResolution(Settings));
	if (Limit <= 0.f || Limit == Settings->GetFrameRateLimit()) return;
	Settings->SetFrameRateLimit(Limit);
	{
		FGlobalComponentRecreateRenderStateContext RecreateContext;
		Settings->ApplyNonResolutionSettings();
	}
	Settings->SaveSettings();
}

const struct FTuneAtStart
{
	FTuneAtStart() { FCoreDelegates::OnFEngineLoopInitComplete.AddLambda([] { TuneOnce(); FollowDisplayRate(); }); }
} TuneAtStart;

EWindowMode::Type QueryLiveWindowMode(const UGameUserSettings& Settings)
{
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		return GEngine->GameViewport->Viewport->GetWindowMode();
	}
	return Settings.GetFullscreenMode();
}

FIntPoint QueryLiveResolution(const UGameUserSettings& Settings)
{
	if (GSystemResolution.ResX >= MinResWidth && GSystemResolution.ResY >= MinResHeight)
	{
		return FIntPoint(GSystemResolution.ResX, GSystemResolution.ResY);
	}
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		const FIntPoint ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
		if (ViewportSize.X >= MinResWidth && ViewportSize.Y >= MinResHeight)
		{
			return ViewportSize;
		}
	}
	const FIntPoint SavedRes = Settings.GetScreenResolution();
	if (SavedRes.X >= MinResWidth && SavedRes.Y >= MinResHeight)
	{
		return SavedRes;
	}
	return FIntPoint(1280, 720);
}

bool ValidateCandidate(const FCalScreen& Candidate, FString& Error)
{
	if (Candidate.Mode < MinMode || Candidate.Mode > MaxMode)
	{
		Error = TEXT("Unsupported display mode.");
		return false;
	}
	if (Candidate.Quality < MinQuality || Candidate.Quality > MaxQuality)
	{
		Error = TEXT("Unsupported graphics preset.");
		return false;
	}
	if (Candidate.Resolution.X < MinResWidth || Candidate.Resolution.Y < MinResHeight
		|| Candidate.Resolution.X > MaxResWidth || Candidate.Resolution.Y > MaxResHeight)
	{
		Error = TEXT("Unsupported display resolution.");
		return false;
	}
	if (Candidate.FrameCap < FCalScreen::FollowDisplay || Candidate.FrameCap > MaxFrameCap)
	{
		Error = TEXT("Unsupported frame limit.");
		return false;
	}
	return true;
}

bool IsExclusiveResolutionSupported(const FIntPoint& Resolution, const FIntPoint& DesktopRes)
{
	if (DesktopRes.X >= MinResWidth && DesktopRes.Y >= MinResHeight && Resolution == DesktopRes)
	{
		return true;
	}
	if (!GDynamicRHI)
	{
		return true;
	}
	FScreenResolutionArray Supported;
	if (!RHIGetAvailableResolutions(Supported, /*bIgnoreRefreshRate=*/true) || Supported.IsEmpty())
	{
		return true;
	}
	for (const FScreenResolutionRHI& Entry : Supported)
	{
		if (int32(Entry.Width) == Resolution.X && int32(Entry.Height) == Resolution.Y)
		{
			return true;
		}
	}
	return false;
}
} // namespace

int32 FCalScreen::DisplayCap()
{
	const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	return int32(DisplayFrameLimit(QueryDesktopResolution(Settings)));
}

bool FCalScreen::VSync()
{
	if (Simulated())
	{
		return SimState().bVSync;
	}
	const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	return Settings && Settings->IsVSyncEnabled();
}

bool FCalScreen::Simulated()
{
	const bool bHasLiveViewport = GEngine
		&& GEngine->GetGameUserSettings() != nullptr
		&& GEngine->GameViewport != nullptr
		&& GEngine->GameViewport->Viewport != nullptr;

	return EvaluateSimulatedInternal(
		FCommandLine::Get(),
		IsRunningDedicatedServer(),
		IsRunningCommandlet(),
		FApp::CanEverRender(),
		GIsAutomationTesting,
		GIsEditor,
		bHasLiveViewport);
}

FCalScreen FCalScreen::Current()
{
	if (Simulated())
	{
		return SimState().Active;
	}

	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		return FCalScreen();
	}

	FCalScreen Result;
	const FRealScreenRevertState& State = RealState();
	if (State.bHasPending)
	{
		Result.Mode = WindowModeToMode(Settings->GetFullscreenMode());
		const FIntPoint PendingRes = Settings->GetScreenResolution();
		Result.Resolution = (PendingRes.X >= MinResWidth && PendingRes.Y >= MinResHeight)
			? PendingRes
			: QueryLiveResolution(*Settings);
		Result.Quality = FMath::Clamp(State.PendingQuality, MinQuality, MaxQuality);
		Result.FrameCap = State.PendingFrameCap;
		return Result;
	}

	Result.Mode = WindowModeToMode(QueryLiveWindowMode(*Settings));
	Result.Resolution = QueryLiveResolution(*Settings);
	Result.Quality = InferQualityLevel(*Settings);
	Result.FrameCap = FrameChoice(GGameUserSettingsIni, Settings->GetFrameRateLimit(), float(DisplayCap()));
	return Result;
}

TArray<FIntPoint> FCalScreen::Choices()
{
	if (Simulated())
	{
		return DefaultDesktopChoices();
	}

	const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	const FIntPoint DesktopRes = QueryDesktopResolution(Settings);

	TArray<FIntPoint> Result;
	auto AddUniqueRes = [&Result](const FIntPoint& Res)
	{
		if (Res.X >= MinChoiceWidth && Res.Y >= MinChoiceHeight
			&& Res.X <= MaxResWidth && Res.Y <= MaxResHeight)
		{
			Result.AddUnique(Res);
		}
	};

	if (GDynamicRHI)
	{
		FScreenResolutionArray Supported;
		if (RHIGetAvailableResolutions(Supported, /*bIgnoreRefreshRate=*/true))
		{
			for (const FScreenResolutionRHI& Entry : Supported)
			{
				const FIntPoint Candidate(int32(Entry.Width), int32(Entry.Height));
				if (Candidate.X < Candidate.Y)
				{
					continue;
				}
				if (DesktopRes.X >= MinChoiceWidth && DesktopRes.Y >= MinChoiceHeight
					&& (Candidate.X > DesktopRes.X || Candidate.Y > DesktopRes.Y))
				{
					continue;
				}
				AddUniqueRes(Candidate);
			}
		}
	}

	AddUniqueRes(DesktopRes);
	if (Settings)
	{
		AddUniqueRes(QueryLiveResolution(*Settings));
	}

	if (Result.IsEmpty())
	{
		return DefaultDesktopChoices();
	}

	Result.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});
	return Result;
}

bool FCalScreen::TryApply(FString& Error) const
{
	Error.Reset();
	if (!ValidateCandidate(*this, Error))
	{
		return false;
	}

	if (Simulated())
	{
		FSimulatedScreenState& State = SimState();
		State.Active = *this;
		State.bHasPending = true;
		return true;
	}

	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		Error = TEXT("Display settings are unavailable.");
		return false;
	}

	const FIntPoint DesktopRes = QueryDesktopResolution(Settings);
	if (Mode == 2 && !IsExclusiveResolutionSupported(Resolution, DesktopRes))
	{
		Error = TEXT("Resolution is not supported for exclusive fullscreen.");
		return false;
	}

	FRealScreenRevertState& State = RealState();
	const float DisplayRate = float(DisplayCap());
	const int32 CapBefore = State.bHasPending ? State.PendingFrameCap : FrameChoice(GGameUserSettingsIni, Settings->GetFrameRateLimit(), DisplayRate);
	if (!State.bHasPending)
	{
		State.ConfirmedFrameLimit = Settings->GetFrameRateLimit();
		State.ConfirmedWindowMode = QueryLiveWindowMode(*Settings);
		State.ConfirmedResolution = QueryLiveResolution(*Settings);
		State.ConfirmedScalability = Scalability::GetQualityLevels();

		// Synchronize UGameUserSettings' confirmed baseline with the live window before applying.
		Settings->SetFullscreenMode(State.ConfirmedWindowMode);
		Settings->SetScreenResolution(State.ConfirmedResolution);
		Settings->ConfirmVideoMode();
		State.bHasPending = true;
	}

	const EWindowMode::Type TargetWindowMode = ModeToWindowMode(Mode);
	FIntPoint TargetRes = Resolution;
	if (Mode == 1 && DesktopRes.X >= MinResWidth && DesktopRes.Y >= MinResHeight)
	{
		TargetRes = DesktopRes;
	}

	// Changing the window makes the engine clamp the drawn resolution, so put the quality back afterwards.
	// Only a different preset replaces it: F11 must not undo settings a player tuned by hand.
	Scalability::FQualityLevels Levels = Settings->ScalabilityQuality;
	if (Quality != InferQualityLevel(*Settings)) SetPreset(Levels, Quality);
	Settings->SetFullscreenMode(TargetWindowMode);
	Settings->SetScreenResolution(TargetRes);
	Settings->ScalabilityQuality = Levels;
	State.PendingQuality = Quality;
	SetFrameLimit(*Settings, FrameCap, CapBefore, DisplayRate);
	State.PendingFrameCap = FrameCap;

	// Apply temporarily without SaveSettings(); Confirm() persists and Revert() restores.
	// Pass bCheckForCommandLineOverrides=false so launcher flags (e.g. -windowed -ResX=...)
	// do not block an explicit in-game display change.
	{
		FGlobalComponentRecreateRenderStateContext RecreateContext;
		Settings->ApplyResolutionSettings(/*bCheckForCommandLineOverrides=*/false);
		Settings->ApplyNonResolutionSettings();
	}
	Settings->RequestUIUpdate();
	return true;
}

void FCalScreen::Confirm() const
{
	if (Simulated())
	{
		FSimulatedScreenState& State = SimState();
		State.Confirmed = State.Active;
		State.bHasPending = false;
		return;
	}

	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		return;
	}

	Settings->ConfirmVideoMode();
	StoreFrameChoice(GGameUserSettingsIni, FrameCap);
	Settings->SaveSettings();

	FRealScreenRevertState& State = RealState();
	State.ConfirmedFrameLimit = Settings->GetFrameRateLimit();
	State.ConfirmedWindowMode = Settings->GetFullscreenMode();
	State.ConfirmedResolution = Settings->GetScreenResolution();
	State.ConfirmedScalability = Settings->ScalabilityQuality;
	State.bHasPending = false;
}

void FCalScreen::Revert() const
{
	if (Simulated())
	{
		FSimulatedScreenState& State = SimState();
		State.Active = State.Confirmed;
		State.bHasPending = false;
		return;
	}

	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		return;
	}

	FRealScreenRevertState& State = RealState();
	if (!State.bHasPending)
	{
		return;
	}

	Settings->RevertVideoMode();
	Settings->SetFullscreenMode(State.ConfirmedWindowMode);
	Settings->SetScreenResolution(State.ConfirmedResolution);
	Settings->ScalabilityQuality = State.ConfirmedScalability;
	Settings->SetFrameRateLimit(State.ConfirmedFrameLimit);

	{
		FGlobalComponentRecreateRenderStateContext RecreateContext;
		Settings->ApplyResolutionSettings(/*bCheckForCommandLineOverrides=*/false);
		Settings->ApplyNonResolutionSettings();
	}
	Settings->RequestUIUpdate();
	State.bHasPending = false;
}

#if WITH_DEV_AUTOMATION_TESTS
namespace CalyxScreenInternal
{
void ResetSimulationForTest(const FCalScreen& Initial)
{
	FSimulatedScreenState& State = SimState();
	State.Active = Initial;
	State.Confirmed = Initial;
	State.bHasPending = false;
	State.bVSync = false;
}

void SimulateVSyncForTest(bool bOn)
{
	SimState().bVSync = bOn;
}

int32 FrameChoiceForTest(const FString& Ini, float SavedLimit, float DisplayRate)
{
	return FrameChoice(Ini, SavedLimit, DisplayRate);
}

void StoreFrameChoiceForTest(const FString& Ini, int32 Choice)
{
	StoreFrameChoice(Ini, Choice);
}

void SetFrameLimitForTest(UGameUserSettings& Settings, int32 Choice, int32 Before, float DisplayRate)
{
	SetFrameLimit(Settings, Choice, Before, DisplayRate);
}

bool EvaluateSimulatedForTest(
	const TCHAR* CmdLine,
	bool bDedicatedServer,
	bool bCommandlet,
	bool bCanEverRender,
	bool bAutomationTesting,
	bool bIsEditor,
	bool bHasLiveViewport)
{
	return EvaluateSimulatedInternal(
		CmdLine,
		bDedicatedServer,
		bCommandlet,
		bCanEverRender,
		bAutomationTesting,
		bIsEditor,
		bHasLiveViewport);
}

EWindowMode::Type ModeToWindowModeForTest(int32 Mode)
{
	return ModeToWindowMode(Mode);
}

int32 WindowModeToModeForTest(EWindowMode::Type WindowMode)
{
	return WindowModeToMode(WindowMode);
}

void TuneForTest(Scalability::FQualityLevels& Levels, float& FrameLimit, bool bVSync, float DisplayRate)
{
	Tune(Levels, FrameLimit, bVSync, DisplayRate);
}

void SetPresetForTest(Scalability::FQualityLevels& Levels, int32 Quality)
{
	SetPreset(Levels, Quality);
}
} // namespace CalyxScreenInternal
#endif
