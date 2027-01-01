#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
#include "Calyx.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

/**
 * Writes what a camp's builder made to assets/<Folder>/mesh, in the format every other built mesh uses. A mesh made while the game runs
 * cannot be Nanite, so scripts/camp_import.py turns these files into ones that are. Run the console commands that call it after changing a builder.
 */
namespace ReachBake
{
template <class FCraft, class EStuff>
bool Write(const TCHAR* Folder, const TCHAR* Name, const FCraft& Craft, std::initializer_list<TPair<EStuff, const char*>> Wanted)
{
	TArray<TPair<EStuff, const char*>> Parts;
	for (const TPair<EStuff, const char*>& P : Wanted) if (Craft.Sections[P.Key].I.Num()) Parts.Add(P);
	TArray<uint8> Out;
	const auto Put = [&Out](const auto& V) { Out.Append(reinterpret_cast<const uint8*>(&V), sizeof(V)); };
	Out.Append(reinterpret_cast<const uint8*>("RCH1"), 4);
	Put(uint32(Parts.Num()));
	for (const TPair<EStuff, const char*>& Part : Parts)
	{
		const auto& S = Craft.Sections[Part.Key];
		char Label[16] = {};
		FCStringAnsi::Strncpy(Label, Part.Value, 16);
		Out.Append(reinterpret_cast<const uint8*>(Label), 16);
		Put(uint32(S.V.Num()));
		Put(uint32(S.I.Num() / 3));
		for (const auto& V : S.V) Put(V.P);
		for (const auto& V : S.V) Put(V.N);
		for (const auto& V : S.V) Put(V.UV);
		for (const auto& V : S.V)
		{
			const FColor Bytes = V.C.ToFColor(true); // the file holds sRGB from 0 to 1
			Put(FVector4f(Bytes.R / 255.f, Bytes.G / 255.f, Bytes.B / 255.f, V.C.A));
		}
		for (int32 K = 0; K + 2 < S.I.Num(); K += 3) { Put(uint32(S.I[K])); Put(uint32(S.I[K + 2])); Put(uint32(S.I[K + 1])); } // the file winds the other way
	}
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../assets") / Folder / TEXT("mesh") / FString(Name) + TEXT(".lod0.reach"));
	const bool bDone = FFileHelper::SaveArrayToFile(Out, *Path);
	UE_LOG(LogCalyx, Display, TEXT("Bake: %s %s"), bDone ? TEXT("wrote") : TEXT("could not write"), *Path);
	return bDone;
}
}
#endif
