#include "CalyxTwoWindows.h"

#include "Calyx.h"
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Parse.h"
#include "Scalability.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
	struct FIntCVarLimit
	{
		const TCHAR* Name;
		int32 Value;
	};

	struct FFloatCVarLimit
	{
		const TCHAR* Name;
		float Value;
	};

	// Applied before RHIInit() in monolithic Shipping (via PreRHIInit) and before LoadMap in modular Editor -game.
	// Overrides ProjectSettings / SystemSettings / Scalability / ConsoleVariables without touching saved user INIs.
	constexpr FIntCVarLimit RuntimeIntLimits[] =
	{
		// Skip speculative Shipping PSO precaching so DX12 compiles only the Low-preset PSOs actually drawn.
		{ TEXT("r.PSOPrecaching"), 0 },
		{ TEXT("r.PSOPrecache.GlobalShaders"), 0 },
		{ TEXT("r.PSOPrecache.Components"), 0 },
		{ TEXT("r.PSOPrecache.KeepInMemoryForActiveMaterials"), 0 },
		{ TEXT("r.PSOPrecache.KeepInMemoryUntilUsed"), 0 },
		{ TEXT("D3D12.PSOPrecache.KeepLowLevel"), 0 },
		{ TEXT("D3D12.PSO.KeepUsedPSOsInLowLevelCache"), 0 },

		// Disable Lumen GI/Reflections and Distance Field passes cleanly via standard runtime/scalability toggles.
		{ TEXT("r.Lumen.DiffuseIndirect.Allow"), 0 },
		{ TEXT("r.Lumen.Reflections.Allow"), 0 },
		{ TEXT("r.DistanceFieldAO"), 0 },
		{ TEXT("r.DistanceFieldShadowing"), 0 },
		{ TEXT("r.AOGlobalDistanceField"), 0 },
		{ TEXT("r.MeshCardRepresentation.SkeletalMesh"), 0 },
		{ TEXT("r.LumenScene.SurfaceCache.AtlasSize"), 1024 },
		{ TEXT("r.GlobalDistanceField.ClipmapCount"), 2 },
		{ TEXT("r.LumenScene.GlobalSDF.Resolution"), 128 },

		// Disable Virtual Shadow Map physical page pool; paired with ShadowQuality@0.
		{ TEXT("r.Shadow.Virtual.Enable"), 0 },
		{ TEXT("r.Shadow.Virtual.MaxPhysicalPages"), 256 },
		{ TEXT("r.Shadow.Virtual.DynamicHZB"), 0 },

		// Bound Nanite streaming pool and initial root pages (DynamicallyGrowAllocations remains enabled).
		{ TEXT("r.Nanite.Streaming.StreamingPoolSize"), 64 },
		{ TEXT("r.Nanite.Streaming.NumInitialRootPages"), 256 },
		{ TEXT("r.Nanite.Streaming.MaxPendingPages"), 32 },
		{ TEXT("r.Nanite.Streaming.MaxPageInstallsPerFrame"), 32 },

		// Bound texture streaming and render target pools while keeping 960x540 crisp and avoiding @0 MipBias=16 blur.
		{ TEXT("r.Streaming.PoolSize"), 256 },
		{ TEXT("r.Streaming.LimitPoolSizeToVRAM"), 1 },
		{ TEXT("r.Streaming.UsePerTextureBias"), 1 },
		{ TEXT("r.Streaming.MaxNumTexturesToStreamPerFrame"), 0 },
		{ TEXT("r.Streaming.MaxTempMemoryAllowed"), 16 },
		{ TEXT("r.RenderTargetPoolMin"), 128 },

		// Avoid temporal history buffers (FXAA), volumetrics, and software VRS shading-rate images.
		{ TEXT("r.AntiAliasingMethod"), 1 },
		{ TEXT("r.TSR.History.ScreenPercentage"), 100 },
		{ TEXT("r.VolumetricFog"), 0 },
		{ TEXT("r.VolumetricCloud"), 0 },
		{ TEXT("r.VRS.EnableSoftware"), 0 },
		{ TEXT("r.SceneColorFormat"), 3 },
	};

	constexpr FFloatCVarLimit RuntimeFloatLimits[] =
	{
		{ TEXT("r.ScreenPercentage"), 75.0f },
		{ TEXT("r.Streaming.MipBias"), 1.0f },
		{ TEXT("r.Streaming.Boost"), 0.5f },
	};

	// Read-only D3D12 allocator & descriptor heap caps — applied only before RHIInit() (GDynamicRHI == nullptr).
	// Preserves D3D12Device.cpp invariant: OnlineDescriptorHeapSize <= GlobalResourceDescriptorHeapSize.
	constexpr FIntCVarLimit PreRHID3D12IntLimits[] =
	{
		{ TEXT("d3d12.UploadHeap.PoolAllocationStrategy"), 0 },
		{ TEXT("d3d12.UploadHeap.BigBlock.PoolSize"), 8 * 1024 * 1024 },
		{ TEXT("d3d12.DefaultBuffer.PoolAllocationStrategy"), 0 },
		{ TEXT("d3d12.PoolAllocator.ReadOnlyTextureVRAMPoolSize"), 16 * 1024 * 1024 },
		{ TEXT("d3d12.VRAMBufferPoolDefrag"), 0 },
		{ TEXT("d3d12.VRAMTexturePoolDefrag"), 0 },
		{ TEXT("D3D12.ZeroBufferSizeInMB"), 1 },
		{ TEXT("D3D12.GlobalResourceDescriptorHeapSize"), 262144 },
		{ TEXT("D3D12.LocalViewHeapSize"), 131072 },
		{ TEXT("D3D12.OnlineDescriptorHeapSize"), 131072 },
		{ TEXT("D3D12.BindlessOnlineDescriptorHeapSize"), 131072 },
	};

	void ApplyIntCVar(const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByCode);
		}
	}

	void ApplyFloatCVar(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByCode);
		}
	}
}

namespace CalyxTwoWindows
{
	bool IsEnabledForCommandLine(const TCHAR* CmdLine, bool bDedicatedServer, bool bCommandlet)
	{
		if (!CmdLine || bDedicatedServer || bCommandlet)
		{
			return false;
		}
		if (FParse::Param(CmdLine, TEXT("nullrhi")))
		{
			return false;
		}
		return FParse::Param(CmdLine, TEXT("CalyxTwoWindows"));
	}

	bool IsEnabled()
	{
		return FApp::CanEverRender()
			&& IsEnabledForCommandLine(FCommandLine::Get(), IsRunningDedicatedServer(), IsRunningCommandlet());
	}

	void ApplyEarlyLimits()
	{
		static bool bApplied = false;
		if (bApplied || !IsEnabled())
		{
			return;
		}
		bApplied = true;

		// Use UE's built-in temporary scalability override so GScalabilityBackupQualityLevels keeps the
		// player's real saved quality and UGameEngine::PreExit()->SaveSettings() never persists Low.
		Scalability::FQualityLevels LowLevels;
		LowLevels.SetFromSingleQualityLevel(0);
		LowLevels.ResolutionQuality = 75.0f;
		Scalability::ToggleTemporaryQualityLevels(true, LowLevels);
		Scalability::SetQualityLevels(LowLevels, /*bForce=*/true);

		if (GDynamicRHI == nullptr)
		{
			for (const FIntCVarLimit& Limit : PreRHID3D12IntLimits)
			{
				ApplyIntCVar(Limit.Name, Limit.Value);
			}
		}

		for (const FIntCVarLimit& Limit : RuntimeIntLimits)
		{
			ApplyIntCVar(Limit.Name, Limit.Value);
		}
		for (const FFloatCVarLimit& Limit : RuntimeFloatLimits)
		{
			ApplyFloatCVar(Limit.Name, Limit.Value);
		}

		UE_LOG(LogCalyx, Display, TEXT("Two-window low-memory limits active (PreRHI=%d, temporary Low scalability; user preferences untouched)."),
			GDynamicRHI == nullptr ? 1 : 0);
	}
}

#if IS_MONOLITHIC
// In monolithic Shipping builds, FDelayedAutoRegisterHelper runs on the main thread right after
// Scalability::LoadState() + LoadConsoleVariablesFromINI() and before RHIInit() / PipelineStateCache::Init().
// Modular Editor builds call ApplyEarlyLimits() from FCalyxModule::StartupModule() outside DllMain.
static FDelayedAutoRegisterHelper GCalyxTwoWindowsPreRHI(
	EDelayedRegisterRunPhase::PreRHIInit,
	[]()
	{
		CalyxTwoWindows::ApplyEarlyLimits();
	});
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxTwoWindowsGateTest,
	"Calyx.Runtime.TwoWindowsGate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTwoWindowsGateTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("Off by default on normal client"),
		CalyxTwoWindows::IsEnabledForCommandLine(TEXT("-windowed -ResX=1600 -ResY=900"), false, false));
	TestTrue(TEXT("Enabled when -CalyxTwoWindows is opted in on rendered client"),
		CalyxTwoWindows::IsEnabledForCommandLine(TEXT("-CalyxLocalGuests -CalyxTwoWindows -ResX=960 -ResY=540"), false, false));
	TestFalse(TEXT("Never enabled on dedicated server"),
		CalyxTwoWindows::IsEnabledForCommandLine(TEXT("-server -CalyxTwoWindows"), true, false));
	TestFalse(TEXT("Never enabled on commandlet"),
		CalyxTwoWindows::IsEnabledForCommandLine(TEXT("-run=Cook -CalyxTwoWindows"), false, true));
	TestFalse(TEXT("Never enabled with -nullrhi"),
		CalyxTwoWindows::IsEnabledForCommandLine(TEXT("-nullrhi -CalyxTwoWindows"), false, false));
	TestFalse(TEXT("Null command line safe"),
		CalyxTwoWindows::IsEnabledForCommandLine(nullptr, false, false));
	return true;
}
#endif
