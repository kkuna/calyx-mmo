// Development only. -CalyxPerf measures one real session: each view in turn, and each set of console variables against the first.
//   -CalyxPerfViews="name@x,y,yaw[,turn|walk|move];..."   a still camera, one that sweeps, one that walks out and back, or both
//   -CalyxPerfSets="name@r.A=1,sg.ShadowQuality=2;..."    the first may be "base@". sg.All sets every group.
//   -CalyxPerfSeconds=8    the measuring window
//   -CalyxPerfShots=<dir>  also keep one picture of each still view and set
//   -CalyxPerfPitch=-6    where the camera looks, in degrees over level. For pictures only: keep the default when measuring
//   -CalyxPerfRead=r.A,r.B report what these are under each set
//   -CalyxPerfOut=<file>   results, one line each
// scripts/check_perf.py drives it. It measures a Shipping build, whose engine opens no trace port: it turns
// CALYX_PERF_IN_SHIPPING on for that one private build and always turns it off again. Never commit it as 1.
#include "Calyx.h"

#define CALYX_PERF_IN_SHIPPING 0
#if !UE_BUILD_SHIPPING || CALYX_PERF_IN_SHIPPING

#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GPUProfiler.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "ReachTraversal.h"
#include "RenderTimer.h"
#include "RHIStats.h"
#include "Scalability.h"
#include "UnrealClient.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

namespace
{
	constexpr float HitchMs = 25.f;

	/** Meshes whose name contains this redraw their sun shadow every frame (calyx.ShadowLive) or keep the cached one (calyx.ShadowCached). */
	void ApplyShadowCaching();
	TAutoConsoleVariable<FString> ShadowLive(TEXT("calyx.ShadowLive"), TEXT(""), TEXT("Measuring only."), FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { ApplyShadowCaching(); }));
	TAutoConsoleVariable<FString> ShadowCached(TEXT("calyx.ShadowCached"), TEXT(""), TEXT("Measuring only."), FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { ApplyShadowCaching(); }));
	void ApplyShadowCaching()
	{
		static TMap<TWeakObjectPtr<UStaticMeshComponent>, EShadowCacheInvalidationBehavior> Shipped;
		const FString Live = ShadowLive.GetValueOnGameThread(), Cached = ShadowCached.GetValueOnGameThread();
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		{
			if (!It->IsRegistered() || !It->GetStaticMesh()) continue;
			const FString Name = It->GetStaticMesh()->GetName();
			const EShadowCacheInvalidationBehavior Was = Shipped.FindOrAdd(*It, It->ShadowCacheInvalidationBehavior);
			const EShadowCacheInvalidationBehavior Want = !Live.IsEmpty() && Name.Contains(Live) ? EShadowCacheInvalidationBehavior::Auto
				: !Cached.IsEmpty() && Name.Contains(Cached) ? EShadowCacheInvalidationBehavior::Rigid : Was;
			if (It->ShadowCacheInvalidationBehavior == Want) continue;
			It->ShadowCacheInvalidationBehavior = Want;
			It->MarkRenderStateDirty();
		}
	}

	struct FPerfSet { FString Name; TArray<TPair<FString, FString>> Vars; };
	struct FPerfView { FString Name; FVector2D At = FVector2D::ZeroVector; float Yaw = 0.f; bool bTurn = false, bWalk = false; };
	struct FPerfFrame { float Ms, Game, Render, Rhi; double At; };

	class FPerfRun
	{
		float Pitch = -6.f;
	public:
		FPerfRun()
		{
			FString Raw;
			TArray<FString> Parts;
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfPitch="), Pitch);
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfViews="), Raw, false);
			Raw.ParseIntoArray(Parts, TEXT(";"));
			for (const FString& Part : Parts)
			{
				FPerfView& View = Views.AddDefaulted_GetRef();
				FString Where;
				Part.Split(TEXT("@"), &View.Name, &Where);
				TArray<FString> N;
				Where.ParseIntoArray(N, TEXT(","));
				if (N.Num() >= 3) { View.At = FVector2D(FCString::Atod(*N[0]), FCString::Atod(*N[1])); View.Yaw = FCString::Atof(*N[2]); }
				if (N.Num() >= 4) { View.bTurn = N[3] != TEXT("walk"); View.bWalk = N[3] != TEXT("turn"); }
			}
			if (!Views.Num()) Views.AddDefaulted_GetRef().Name = TEXT("origin");
			Raw.Reset();
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfSets="), Raw, false);
			Raw.ParseIntoArray(Parts, TEXT(";"));
			for (const FString& Part : Parts)
			{
				FPerfSet& Set = Sets.AddDefaulted_GetRef();
				FString Vars;
				Part.Split(TEXT("@"), &Set.Name, &Vars);
				TArray<FString> Each;
				Vars.ParseIntoArray(Each, TEXT(","));
				for (const FString& One : Each)
				{
					FString K, V;
					if (!One.Split(TEXT("="), &K, &V)) continue;
					if (K != TEXT("sg.All")) { Set.Vars.Emplace(K, V); continue; }
					for (const TCHAR* Group : { TEXT("ViewDistance"), TEXT("AntiAliasing"), TEXT("Shadow"), TEXT("GlobalIllumination"), TEXT("Reflection"),
						TEXT("PostProcess"), TEXT("Texture"), TEXT("Effects"), TEXT("Foliage"), TEXT("Shading"), TEXT("Landscape") })
						Set.Vars.Emplace(FString::Printf(TEXT("sg.%sQuality"), Group), V);
				}
			}
			if (!Sets.Num()) Sets.Add({ TEXT("base"), {} });
			Raw.Reset();
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfRead="), Raw, false);
			Raw.ParseIntoArray(Reads, TEXT(","));
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfOut="), OutFile);
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfShots="), ShotDir);
			FParse::Value(FCommandLine::Get(), TEXT("-CalyxPerfSeconds="), Measure);
			FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddLambda([this]() { ++Collections; });
		}

		bool Tick(float)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
				if (Context.WorldType == EWorldType::Game) World = Context.World();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ACharacter* Pawn = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
			const double Now = FPlatformTime::Seconds();
			if (!Pawn) return true;
			if (Until == 0.0)
			{
				Until = Now + 20.0;
				Scalability::FQualityLevels Levels;
				Levels.SetFromSingleQualityLevel(3);
				Levels.ResolutionQuality = 100.f;
				Scalability::SetQualityLevels(Levels, true);
				for (const TCHAR* Off : { TEXT("r.VSync"), TEXT("t.MaxFPS"), TEXT("t.IdleWhenNotForeground") })
					if (IConsoleVariable* Found = IConsoleManager::Get().FindConsoleVariable(Off)) Found->Set(0, ECVF_SetByCode);
				return true;
			} // shaders, textures and navigation settle
			if (Step == INDEX_NONE)
			{
				if (Now < Until) return true;
				Step = 0;
				if (GEngine->GameViewport && GEngine->GameViewport->Viewport)
				{
					const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
					Say(FString::Printf(TEXT("CALYXPERF screen=%dx%d window=%.1fs"), Size.X, Size.Y, Measure));
				}
				Begin(*PC, *Pawn, Now);
				return true;
			}
			const FPerfView& View = Views[Step / Sets.Num()];
			if (bShooting)
			{
				PC->SetControlRotation(FRotator(Pitch, View.Yaw, 0.f));
				if (FScreenshotRequest::IsScreenshotRequested() || Now < Until) return true;
				return Next(*PC, *Pawn, Now);
			}
			Drive(*PC, *Pawn, View, Now - (Until - Measure));
			uint64 Cycles = 0;
			if (Now < Until - Measure) // still settling: throw away what the last set left behind
			{
				while (GpuFrames.PopFrameCycles(Cycles) != FRHIGPUFrameTimeHistory::EResult::Empty) {}
				LastTick = Now;
				Collections = 0;
				return true;
			}
			if (Now < Until)
			{
				Frames.Add({ float((Now - LastTick) * 1000.0), FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
					FPlatformTime::ToMilliseconds(GRHIThreadTime), Now - (Until - Measure) });
				while (GpuFrames.PopFrameCycles(Cycles) != FRHIGPUFrameTimeHistory::EResult::Empty)
				{
					Gpu.Add(float(FPlatformTime::ToMilliseconds64(Cycles)));
					GpuAt.Add(Frames.Num() - 1);
				}
				Draws.Add(float(GNumDrawCallsRHI[0]));
				LastTick = Now;
				return true;
			}
			Report(View, Sets[Step % Sets.Num()]);
			if (!ShotDir.IsEmpty() && !View.bTurn && !View.bWalk)
			{
				FScreenshotRequest::RequestScreenshot(ShotDir / FString::Printf(TEXT("%s-%s.png"), *View.Name, *Sets[Step % Sets.Num()].Name), false, false);
				bShooting = true;
				Until = Now + 0.5;
				return true;
			}
			return Next(*PC, *Pawn, Now);
		}

	private:
		void Say(const FString& Line)
		{
			UE_LOG(LogCalyx, Display, TEXT("%s"), *Line);
			if (!OutFile.IsEmpty()) FFileHelper::SaveStringToFile(Line + LINE_TERMINATOR, *OutFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		}

		/** The same path every time: two sweeps of 80 degrees each way and two short walks out and back in eight seconds. */
		void Drive(APlayerController& PC, ACharacter& Pawn, const FPerfView& View, double Time)
		{
			float Yaw = View.Yaw;
			if (Time >= 0.0 && View.bTurn) Yaw += 80.f * FMath::Sin(float(Time * UE_TWO_PI / 4.0));
			PC.SetControlRotation(FRotator(Pitch, Yaw, 0.f));
			if (Time >= 0.0 && View.bWalk)
				Pawn.AddMovementInput(FRotator(0.f, View.Yaw, 0.f).Vector(), FMath::Fmod(Time, 4.0) < 2.0 ? 1.f : -1.f, true);
		}

		void Report(const FPerfView& View, const FPerfSet& Set)
		{
			auto At = [](TArray<float> Values, float Part) { Values.Sort(); return Values.Num() ? Values[FMath::Min(Values.Num() - 1, int32(Values.Num() * Part))] : 0.f; };
			TArray<float> Ms, Game, Render, Rhi;
			int32 Hitches = 0;
			for (const FPerfFrame& F : Frames) { Ms.Add(F.Ms); Game.Add(F.Game); Render.Add(F.Render); Rhi.Add(F.Rhi); Hitches += F.Ms > HitchMs; }
			Say(FString::Printf(TEXT("CALYXPERF view=%s set=%s frames=%d frame=%.2f p99=%.2f max=%.1f gpu=%.2f gpu99=%.2f gpumax=%.1f hitches=%d game=%.2f game99=%.2f render=%.2f render99=%.2f rhi=%.2f rhi99=%.2f draws=%.0f gc=%d ended=%s"),
				*View.Name, *Set.Name, Ms.Num(), At(Ms, .5f), At(Ms, .99f), At(Ms, 1.f), At(Gpu, .5f), At(Gpu, .99f), At(Gpu, 1.f), Hitches,
				At(Game, .5f), At(Game, .99f), At(Render, .5f), At(Render, .99f), At(Rhi, .5f), At(Rhi, .99f), At(Draws, .5f), Collections, *FDateTime::Now().ToString(TEXT("%H:%M:%S"))));
			// The worst few frames, and who was late. A frame's GPU time arrives up to a few frames after it.
			TArray<int32> Worst;
			for (int32 I = 0; I < Frames.Num(); ++I) Worst.Add(I);
			Worst.Sort([this](int32 A, int32 B) { return Frames[A].Ms > Frames[B].Ms; });
			for (int32 I = 0; I < FMath::Min(3, Worst.Num()); ++I)
			{
				const FPerfFrame& F = Frames[Worst[I]];
				float Near = 0.f;
				for (int32 G = 0; G < Gpu.Num(); ++G) if (FMath::Abs(GpuAt[G] - Worst[I]) <= 3) Near = FMath::Max(Near, Gpu[G]);
				Say(FString::Printf(TEXT("CALYXPERF worst view=%s set=%s at=%.2fs frame=%.1f game=%.1f render=%.1f rhi=%.1f gpu=%.1f"), *View.Name, *Set.Name, F.At, F.Ms, F.Game, F.Render, F.Rhi, Near));
			}
#if !UE_BUILD_SHIPPING
			if (Step % Sets.Num() == 0) GEngine->Exec(GEngine->GetCurrentPlayWorld(), TEXT("ProfileGPU"));
#endif
		}

		bool Next(APlayerController& PC, ACharacter& Pawn, double Now)
		{
			bShooting = false;
			if (++Step >= Views.Num() * Sets.Num()) { FPlatformMisc::RequestExit(false); return false; }
			Begin(PC, Pawn, Now);
			return true;
		}

		void Begin(APlayerController& PC, ACharacter& Pawn, double Now)
		{
			// Groups only reapply their variables when set, so they go back by value. A single variable drops its console
			// value instead, which leaves it free to follow its group again in a later set.
			for (const TPair<IConsoleVariable*, FString>& Old : Changed)
				if (Old.Value.IsEmpty()) Old.Key->Unset(ECVF_SetByConsole);
				else Old.Key->Set(*Old.Value, ECVF_SetByScalability);
			Changed.Reset();
			const FPerfSet& Set = Sets[Step % Sets.Num()];
			bool bGroups = false;
			for (const TPair<FString, FString>& Var : Set.Vars)
				if (IConsoleVariable* Found = IConsoleManager::Get().FindConsoleVariable(*Var.Key))
				{
					const bool bGroup = Var.Key.StartsWith(TEXT("sg."));
					bGroups |= bGroup;
					Changed.Emplace(Found, bGroup ? Found->GetString() : FString());
					Found->Set(*Var.Value, bGroup ? ECVF_SetByScalability : ECVF_SetByConsole);
					if (FCString::IsNumeric(*Var.Value) && !FMath::IsNearlyEqual(Found->GetFloat(), FCString::Atof(*Var.Value), 0.001f))
						Say(FString::Printf(TEXT("CALYXPERF set=%s could not change %s from %s"), *Set.Name, *Var.Key, *Found->GetString()));
				}
				else Say(FString::Printf(TEXT("CALYXPERF unknown variable %s"), *Var.Key));
			if (Step < Sets.Num() && Reads.Num())
			{
				FString Line = TEXT("CALYXPERF values set=") + Set.Name;
				for (const FString& Name : Reads)
					if (IConsoleVariable* Found = IConsoleManager::Get().FindConsoleVariable(*Name)) Line += TEXT(" ") + Name + TEXT("=") + Found->GetString();
				Say(Line);
			}
			const FPerfView& View = Views[Step / Sets.Num()];
			const bool bArrived = Step % Sets.Num() == 0;
			if (bArrived || View.bWalk)
			{
				Pawn.GetCharacterMovement()->StopMovementImmediately();
				Pawn.SetActorLocation(FVector(View.At, ReachTraversal::SurfaceZ(View.At) + 100.0), false, nullptr, ETeleportType::TeleportPhysics);
				Pawn.SetCanBeDamaged(false);
			}
			PC.SetControlRotation(FRotator(Pitch, View.Yaw, 0.f));
			Until = Now + (bArrived ? 5.0 : bGroups ? 3.0 : 2.0) + Measure;
			LastTick = Now;
			Frames.Reset(); Gpu.Reset(); GpuAt.Reset(); Draws.Reset();
		}

		double Measure = 8.0;
		TArray<FPerfView> Views;
		TArray<FPerfSet> Sets;
		TArray<FString> Reads;
		TArray<TPair<IConsoleVariable*, FString>> Changed; // with the old value for a group
		TArray<FPerfFrame> Frames;
		TArray<float> Gpu, Draws;
		TArray<int32> GpuAt;
		FRHIGPUFrameTimeHistory::FState GpuFrames;
		FString OutFile, ShotDir;
		double Until = 0.0, LastTick = 0.0;
		int32 Step = INDEX_NONE, Collections = 0;
		bool bShooting = false;
	};

	const struct FPerfStart
	{
		FPerfStart()
		{
			FCoreDelegates::OnPostEngineInit.AddLambda([]()
			{
				if (!FParse::Param(FCommandLine::Get(), TEXT("CalyxPerf"))) return;
				TSharedRef<FPerfRun> Run = MakeShared<FPerfRun>();
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
			});
		}
	} PerfStart;
}

#endif
