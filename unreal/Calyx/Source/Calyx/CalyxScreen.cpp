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
#include "Misc/Parse.h"
#include "RHI.h"
#include "Scalability.h"
#include "UnrealClient.h"
#include "UnrealEngine.h"

namespace
{
constexpr int32 MinMode = 0; // Windowed
constexpr int32 MaxMode = 2; // Exclusive
constexpr int32 MinQuality = 0; // Low
constexpr int32 MaxQuality = 3; // Epic
constexpr int32 MinResWidth = 800;
constexpr int32 MinResHeight = 600;
constexpr int32 MinChoiceWidth = 1280;
constexpr int32 MinChoiceHeight = 720;
constexpr int32 MaxResWidth = 15360;
constexpr int32 MaxResHeight = 8640;

struct FSimulatedScreenState
{
	FCalScreen Active;
	FCalScreen Confirmed;
	bool bHasPending = false;
};

struct FRealScreenRevertState
{
	bool bHasPending = false;
	EWindowMode::Type ConfirmedWindowMode = EWindowMode::Windowed;
	FIntPoint ConfirmedResolution = FIntPoint(1280, 720);
	Scalability::FQualityLevels ConfirmedScalability;
	int32 PendingQuality = 2;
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
		return Result;
	}

	Result.Mode = WindowModeToMode(QueryLiveWindowMode(*Settings));
	Result.Resolution = QueryLiveResolution(*Settings);
	Result.Quality = InferQualityLevel(*Settings);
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
	if (!State.bHasPending)
	{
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

	// Set video mode/resolution before overall scalability so UpdateResolutionQuality() does not
	// overwrite the preset's scalability resolution scale.
	Settings->SetFullscreenMode(TargetWindowMode);
	Settings->SetScreenResolution(TargetRes);
	Settings->SetOverallScalabilityLevel(Quality);
	State.PendingQuality = Quality;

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
	Settings->SaveSettings();

	FRealScreenRevertState& State = RealState();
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
} // namespace CalyxScreenInternal
#endif
