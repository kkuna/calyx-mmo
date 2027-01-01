#include "CalyxDebugRegistry.h"
#include "CalyxDebugComponent.h"
#include "CalyxDebugPanel.h"
#include "CalyxCharacter.h"
#include "CalyxWorld.h"
#include "Engine/NetConnection.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace CalyxDebug
{
EAccess ParseAccess(const TCHAR* CommandLine)
{
	if (!CommandLine) return EAccess::Off;
	FString Who;
	if (FParse::Value(CommandLine, TEXT("-CalyxDebug="), Who)) return Who.Equals(TEXT("all"), ESearchCase::IgnoreCase) ? EAccess::Everyone : EAccess::Off;
	return FParse::Param(CommandLine, TEXT("CalyxDebug")) ? EAccess::Local : EAccess::Off;
}

EAccess Access()
{
	static const EAccess Started = ParseAccess(FCommandLine::Get());
	return Started;
}

bool IsLoopback(const FString& Address)
{
	return Address == TEXT("127.0.0.1") || Address == TEXT("::1") || Address == TEXT("[::1]");
}

bool Admits(EAccess Access, bool bAtServer, const FString& RemoteAddress)
{
	switch (Access)
	{
	case EAccess::Everyone: return true;
	case EAccess::Local: return bAtServer || IsLoopback(RemoteAddress);
	default: return false;
	}
}

bool Admits(EAccess Access, const APlayerController& Player)
{
	if (Access == EAccess::Off || !Player.HasAuthority()) return false;
	UNetConnection* Remote = Player.NetConnection;
	return Admits(Access, !Remote && Player.IsLocalController(), Remote ? Remote->LowLevelGetRemoteAddress(false) : FString());
}

float DamageScale(const AActor* Hunter)
{
	if (Access() == EAccess::Off) return 1.f;
	const UCalyxDebugComponent* Debug = UCalyxDebugComponent::Of(Hunter);
	return Debug ? Debug->DamageScale() : 1.f;
}

bool TakesNoDamage(const AActor* Seeker)
{
	if (Access() == EAccess::Off) return false;
	const UCalyxDebugComponent* Debug = UCalyxDebugComponent::Of(Seeker);
	return Debug && Debug->IsOn(TEXT("character.no-damage"));
}

// A client does not know how its server was started. It knows whether the server sent it a component.
bool HandleInput(ACalyxController& Player, float Dt, bool bOtherPanel)
{
	UCalyxDebugComponent* Debug = Player.FindComponentByClass<UCalyxDebugComponent>();
	return Debug && Debug->HandleInput(Player, Dt, bOtherPanel);
}

bool IsMenuOpen(const ACalyxController& Player)
{
	const UCalyxDebugComponent* Debug = Player.FindComponentByClass<UCalyxDebugComponent>();
	return Debug && Debug->IsMenuOpen();
}
}

FString FCalDebugAction::Text(float Value) const
{
	switch (Kind)
	{
	case ECalDebugKind::Toggle: return Value != 0.f ? TEXT("On") : TEXT("Off");
	case ECalDebugKind::Choice: { const int32 At = FMath::RoundToInt(Value); return Choices.IsValidIndex(At) ? Choices[At] : FString(TEXT("?")); }
	case ECalDebugKind::Number:
	{
		if (IsWhole()) return FString::FormatAsNumber(FMath::RoundToInt(Value)) + Unit;
		int32 Places = 1;
		for (float Left = Step * 10.f; Places < 3 && !FMath::IsNearlyEqual(Left, FMath::RoundToFloat(Left), 1e-3f); Left *= 10.f) ++Places;
		return FString::Printf(TEXT("%.*f%s"), Places, Value, *Unit);
	}
	default: return FString();
	}
}

const FCalyxDebugRegistry& FCalyxDebugRegistry::Get()
{
	static const FCalyxDebugRegistry All = []()
	{
		FCalyxDebugRegistry Made;
		AddCalyxDebugRows(Made);
		return Made;
	}();
	return All;
}

FCalDebugAction& FCalyxDebugRegistry::Add(ECalDebugTab Tab, const TCHAR* Section, const TCHAR* Id, const TCHAR* Label, ECalDebugKind Kind)
{
	checkf(!Index.Contains(Id), TEXT("The debug menu has two rows called %s"), Id);
	Index.Add(Id, Actions.Num());
	FCalDebugAction& Row = Actions.AddDefaulted_GetRef();
	Row.Id = Id;
	Row.Tab = Tab;
	Row.Section = Section;
	Row.Label = Label;
	Row.Kind = Kind;
	if (Kind == ECalDebugKind::Button) { Row.Max = 0.f; Row.Verb = TEXT("Do it"); }
	return Row;
}

const FCalDebugAction* FCalyxDebugRegistry::Check(FName Id, float Value, FString& OutError) const
{
	const FCalDebugAction* Row = Find(Id);
	if (!Row)
	{
		OutError = TEXT("There is no such debug action.");
		return nullptr;
	}
	if (!Row->Disabled.IsEmpty())
	{
		OutError = Row->Disabled;
		return nullptr;
	}
	const float Slack = Row->IsWhole() ? 0.f : Row->Step * .01f;
	if (!FMath::IsFinite(Value) || Value < Row->Min - Slack || Value > Row->Max + Slack || (Row->IsWhole() && Value != FMath::RoundToFloat(Value)))
	{
		OutError = FString::Printf(TEXT("%s does not take that value."), *Row->Label);
		return nullptr;
	}
	return Row;
}

const TCHAR* FCalyxDebugRegistry::TabName(ECalDebugTab Tab)
{
	switch (Tab)
	{
	case ECalDebugTab::Character: return TEXT("Character");
	case ECalDebugTab::World: return TEXT("World");
	case ECalDebugTab::Machines: return TEXT("Machines");
	case ECalDebugTab::Combat: return TEXT("Combat");
	case ECalDebugTab::Town: return TEXT("Jobs & town");
	default: return TEXT("");
	}
}
