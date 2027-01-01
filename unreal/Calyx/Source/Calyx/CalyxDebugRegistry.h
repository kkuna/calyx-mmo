#pragma once

#include "CoreMinimal.h"

class AActor;
class ACalyxCharacter;
class ACalyxController;
class APlayerController;
class UCalyxDebugComponent;

/**
 * The debug menu. See unreal/design/debug-menu.md for how to add a row.
 * This file holds the switch that decides who may use it, the list of everything it can do, and the few questions other systems ask it.
 * Everything here is compiled into the Shipping game. None of it exists in a running game unless the server was started with -CalyxDebug.
 */
namespace CalyxDebug
{
	enum class EAccess : uint8
	{
		Off,      // nobody, and nothing is created
		Local,    // -CalyxDebug: whoever plays on the server's own PC
		Everyone, // -CalyxDebug=all: every player on this server
	};

	EAccess ParseAccess(const TCHAR* CommandLine);
	/** What this process was started with. It cannot change while it runs. */
	EAccess Access();
	bool IsLoopback(const FString& Address);
	/** The whole rule. RemoteAddress is ignored for a player who sits at the server's own keyboard. */
	bool Admits(EAccess Access, bool bAtServer, const FString& RemoteAddress);
	/** Server only. */
	bool Admits(EAccess Access, const APlayerController& Player);

	// ---- Asked by other systems. With debug off each is one comparison. ----

	/** Server. Times what a Seeker's hits do. 1 unless they turned it up. */
	float DamageScale(const AActor* Hunter);
	/** Server. */
	bool TakesNoDamage(const AActor* Seeker);
	/** Owning client, once a frame. True while the menu owns the keys. */
	bool HandleInput(ACalyxController& Player, float Dt, bool bOtherPanel);
	bool IsMenuOpen(const ACalyxController& Player);
}

enum class ECalDebugTab : uint8 { Character, World, Machines, Combat, Town, Count };

enum class ECalDebugKind : uint8
{
	Button, // runs when pressed
	Toggle, // 0 or 1
	Number, // Min to Max in steps
	Choice, // an index into Choices
};

/** One request that has passed every check. Server only, game thread. */
struct FCalDebugCall
{
	UCalyxDebugComponent& Debug;
	ACalyxController& Player;
	ACalyxCharacter& Seeker;
	float Value = 0.f;
	/** Call exactly once, now or when a save has answered. The text is shown to the player. */
	TFunction<void(bool bOk, const FString& Text)> Done;

	int32 Whole() const { return FMath::RoundToInt(Value); }
	void Ok(const FString& Text) const { Done(true, Text); }
	void Fail(const FString& Text) const { Done(false, Text); }
};

/** One row of the menu. */
struct FCalDebugAction
{
	FName Id; // lower case with dots and dashes. Also the source in the audit log
	ECalDebugTab Tab = ECalDebugTab::Character;
	FString Section;
	FString Label;
	FString Note; // one line of help, shown while the row is selected
	ECalDebugKind Kind = ECalDebugKind::Button;

	float Min = 0.f, Max = 1.f, Step = 1.f;
	float Default = 0.f;
	FString Unit;
	TArray<FString> Choices;

	/** What the button says. A number or choice with a verb waits for it. Without one it is sent as it changes. */
	FString Verb;
	/** Shown in the corner of the screen while the value is not Default. Empty for a row that leaves nothing switched on. */
	FString Mark;
	/** Why this row does nothing yet. The server refuses a row that has one. */
	FString Disabled;

	/** Server. What the row shows now. Without one it shows the value this player last gave it. */
	TFunction<float(const UCalyxDebugComponent&)> Read;
	/** Server. Without one the value is only remembered, for another row or a hook to read. */
	TFunction<void(const FCalDebugCall&)> Run;

	bool IsWhole() const { return Kind != ECalDebugKind::Number || FMath::IsNearlyEqual(Step, FMath::RoundToFloat(Step)); }
	FString Text(float Value) const;

	// For writing rows in one chain.
	FCalDebugAction& Help(const TCHAR* In) { Note = In; return *this; }
	FCalDebugAction& Range(float InMin, float InMax, float InStep, float InDefault, const TCHAR* InUnit = TEXT("")) { Min = InMin; Max = InMax; Step = InStep; Default = InDefault; Unit = InUnit; return *this; }
	FCalDebugAction& Of(TArray<FString> In, int32 InDefault = 0) { Choices = MoveTemp(In); Min = 0.f; Max = float(Choices.Num() - 1); Default = float(InDefault); return *this; }
	FCalDebugAction& Says(const TCHAR* In) { Verb = In; return *this; }
	FCalDebugAction& Marks(const TCHAR* In) { Mark = In; return *this; }
	FCalDebugAction& NotYet(const TCHAR* Why) { Disabled = Why; return *this; }
	FCalDebugAction& Reads(TFunction<float(const UCalyxDebugComponent&)> In) { Read = MoveTemp(In); return *this; }
	FCalDebugAction& Does(TFunction<void(const FCalDebugCall&)> In) { Run = MoveTemp(In); return *this; }
};

/** Every row, in the same order on the server and on each client. Values are sent by position. */
class FCalyxDebugRegistry
{
public:
	static const FCalyxDebugRegistry& Get();

	FCalDebugAction& Add(ECalDebugTab Tab, const TCHAR* Section, const TCHAR* Id, const TCHAR* Label, ECalDebugKind Kind = ECalDebugKind::Button);

	TConstArrayView<FCalDebugAction> Rows() const { return Actions; }
	int32 IndexOf(FName Id) const { const int32* At = Index.Find(Id); return At ? *At : INDEX_NONE; }
	const FCalDebugAction* Find(FName Id) const { const int32 At = IndexOf(Id); return At == INDEX_NONE ? nullptr : &Actions[At]; }

	/** Refuses an unknown or disabled row and any value the row does not offer. The client is never believed. */
	const FCalDebugAction* Check(FName Id, float Value, FString& OutError) const;

	static const TCHAR* TabName(ECalDebugTab Tab);

private:
	TArray<FCalDebugAction> Actions;
	TMap<FName, int32> Index;
};

/** CalyxDebugRows.cpp. Called once, when the list is first needed. */
void AddCalyxDebugRows(FCalyxDebugRegistry& Registry);
