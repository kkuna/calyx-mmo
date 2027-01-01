#pragma once

#include "CoreMinimal.h"

class ACalyxClearing;
class UStaticMesh;
struct FReachSolid;

namespace WestReachArt
{
void Build(ACalyxClearing* Clearing);
void AppendSolids(TArray<FReachSolid>& Out);
/** Optional decoration from the locally acquired Fab collection. No gameplay depends on it. */
UStaticMesh* Prop(const TCHAR* Name);
}