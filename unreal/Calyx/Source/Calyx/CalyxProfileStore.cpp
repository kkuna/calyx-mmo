#include "CalyxProfileStore.h"

#include "Calyx.h"
#include "CalyxCommission.h"
#include "CalyxGear.h"
#include "CalyxJobs.h"
#include "CalyxTown.h"
#include "Async/Async.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Hash/Blake3.h"
#include "Math/NumericLimits.h"
#include "Misc/Char.h"
#include "Misc/Crc.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "CalyxSql.h"

#include <atomic>

namespace
{
constexpr int32 MinLocalSlot = 1;
constexpr int32 MaxLocalSlot = 20;
constexpr int32 MaxActionLength = 64;
constexpr int32 MaxGrantKeyLength = 128;
constexpr int32 MaxSourceLength = 32;
constexpr int32 MaxCheckpointHp = 1000000;
constexpr float MaxCheckpointStamina = 1000.0f;
constexpr int64 MaxStoredSunleaf = 30; // Total carried by one character, across every stack.
constexpr double MaxCheckpointCoord = 1.0e7;
constexpr int32 AppearanceSchemaVersion = 1;
constexpr int32 MasterySchemaVersion = 2; // Five weapon mastery tracks.
constexpr int32 JournalSchemaVersion = 3; // Journals and the shared world state.
constexpr int32 RollSchemaVersion = 4; // Rolled items: four qualities, item level and bonus stats.
constexpr int32 TownSchemaVersion = 5; // Town projects and who paid for them.
constexpr int32 PartSchemaVersion = 6; // Machine parts, and a retune that waits for its choice.
constexpr int32 ProfileSchemaVersion = 7; // Experience counted on the longer level table. No new tables or columns.
constexpr const TCHAR* SetSchemaVersionSql = TEXT("PRAGMA user_version = 7;");
constexpr const TCHAR* RescaleAction = TEXT("experience_rescale");
constexpr const TCHAR* DebugActionPrefix = TEXT("debug_");
constexpr const TCHAR* TownGiveAction = TEXT("town_give");
constexpr const TCHAR* TownResetAction = TEXT("debug_town_reset"); // The debug menu only. CalyxDebugProfile.h
constexpr const TCHAR* CommissionAction = TEXT("commission");
constexpr const TCHAR* RetuneAction = TEXT("retune");
constexpr const TCHAR* RetuneChoiceAction = TEXT("retune_choice");
constexpr int32 SessionTtlDays = 7;
constexpr const TCHAR* MemoryDbPath = TEXT(":memory:");
constexpr const TCHAR* DefaultZoneId = TEXT("emerald_reach");

struct FWeaponMasteryBinding
{
	ECalyxWeapon Weapon;
	const TCHAR* DbKey;
	int32 FCalProgress::* XpMember;
};

constexpr FWeaponMasteryBinding WeaponMasteryBindings[CalyxRoster::WeaponCount] = {
	{ ECalyxWeapon::Spear,  TEXT("spear"),  &FCalProgress::SpearXP  },
	{ ECalyxWeapon::Bow,    TEXT("bow"),    &FCalProgress::BowXP    },
	{ ECalyxWeapon::Maul,   TEXT("maul"),   &FCalProgress::MaulXP   },
	{ ECalyxWeapon::Pulse,  TEXT("pulse"),  &FCalProgress::PulseXP  },
	{ ECalyxWeapon::Mender, TEXT("mender"), &FCalProgress::MenderXP },
};

static_assert(UE_ARRAY_COUNT(WeaponMasteryBindings) == CalyxRoster::WeaponCount, "WeaponMasteryBindings must match CalyxRoster::WeaponCount");

struct FProfessionBinding
{
	const TCHAR* DbKey;
	int32 FCalProgress::* XpMember;
};

// Stable keys in the professions table. Rows with any other key are never read into a character or changed.
constexpr FProfessionBinding ProfessionBindings[] = {
	{ TEXT("salvaging"),     &FCalProgress::SalvagingXP },
	{ TEXT("foraging"),      &FCalProgress::ForagingXP  },
	{ TEXT("relic_forging"), &FCalProgress::ForgingXP   },
	{ TEXT("brewing"),       &FCalProgress::BrewingXP   },
};

int32 FindMasteryBindingByKey(const FString& WeaponType)
{
	for (int32 Index = 0; Index < CalyxRoster::WeaponCount; ++Index)
	{
		if (WeaponType.Equals(WeaponMasteryBindings[Index].DbKey, ESearchCase::CaseSensitive))
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

bool ParseCanonicalLowerGuid(const FString& Text, FGuid& OutGuid)
{
	if (!FGuid::ParseExact(Text, EGuidFormats::DigitsWithHyphensLower, OutGuid) || !OutGuid.IsValid())
	{
		return false;
	}
	return OutGuid.ToString(EGuidFormats::DigitsWithHyphensLower).Equals(Text, ESearchCase::CaseSensitive);
}

bool IsMemoryPath(const FString& Path)
{
	return Path.Equals(MemoryDbPath, ESearchCase::CaseSensitive);
}

bool IsValidSlot(int32 Slot)
{
	return Slot >= MinLocalSlot && Slot <= MaxLocalSlot;
}

bool IsValidStableToken(const FString& Value, int32 MaxLength)
{
	if (Value.IsEmpty() || Value.Len() > MaxLength)
	{
		return false;
	}
	for (int32 i = 0; i < Value.Len(); ++i)
	{
		const uint32 Code = static_cast<uint32>(Value[i]);
		if (Code < 0x20u ||
			Code == 0x7Fu ||
			(Code >= 0x80u && Code <= 0x9Fu) ||
			Code == 0x2028u ||
			Code == 0x2029u ||
			(Code >= 0xD800u && Code <= 0xDFFFu) ||
			FChar::IsWhitespace(Value[i]))
		{
			return false;
		}
	}
	return true;
}

bool ActionRequiresGrantKey(const FString& Action)
{
	const FString Lower = Action.ToLower();
	return Lower == TEXT("award") ||
		Lower == TEXT("grant") ||
		Lower == TEXT("drop") ||
		Lower == TEXT("loot") ||
		Lower == TEXT("personal_drop") ||
		Lower == TEXT("hunt_award") ||
		Lower == TEXT("job_turnin") ||
		Lower == TEXT("gather") ||
		Lower == TEXT("craft") ||
		Lower == TownGiveAction ||
		Lower == CommissionAction ||
		Lower == RetuneAction ||
		Lower == RetuneChoiceAction ||
		Lower.StartsWith(TEXT("award_")) ||
		Lower.StartsWith(TEXT("grant_")) ||
		Lower.StartsWith(TEXT("drop_")) ||
		Lower.StartsWith(TEXT("loot_")) ||
		Lower.StartsWith(TEXT("gather_")) ||
		Lower.StartsWith(TEXT("craft_"));
}

FString MakeAccountId(int32 Slot)
{
	return FString::Printf(TEXT("local_slot_%02d"), Slot);
}

FString MakeCharacterId(int32 Slot)
{
	return FString::Printf(TEXT("local_char_%02d"), Slot);
}

// Hashes the session Guid with BLAKE3 so raw session Guids are never stored in SQLite or logged.
FString SignatureKey(int32 Kind)
{
	return FString::Printf(TEXT("signature:%d"), Kind);
}

FString DigestSession(int32 Slot, const FGuid& Session)
{
	const uint32 Payload[5] = {
		static_cast<uint32>(Slot),
		Session.A,
		Session.B,
		Session.C,
		Session.D
	};
	FBlake3 Hasher;
	const ANSICHAR Domain[] = "calyx-local-session-v1|";
	Hasher.Update(Domain, sizeof(Domain) - 1);
	Hasher.Update(Payload, sizeof(Payload));
	return LexToString(Hasher.Finalize());
}

enum class EStepStatus : uint8
{
	Done,
	Row,
	Busy,
	Error,
};

struct FDbError
{
	bool bBusy = false;
	FString Message;
};

EStepStatus StepStatement(FCalSqlDatabase& Db, FCalSqlStatement& Stmt, FDbError& OutErr)
{
	if (!Stmt.IsValid())
	{
		OutErr.bBusy = false;
		const FString Err = Db.GetLastError();
		OutErr.Message = Err.IsEmpty() ? TEXT("Invalid SQLite statement") : Err;
		return EStepStatus::Error;
	}

	int32 Code = 0;
	const ECalSqlStepResult Res = Stmt.Step(&Code);
	switch (Res)
	{
	case ECalSqlStepResult::Done:
		return EStepStatus::Done;
	case ECalSqlStepResult::Row:
		return EStepStatus::Row;
	case ECalSqlStepResult::Busy:
		OutErr.bBusy = true;
		OutErr.Message = TEXT("Database is busy");
		return EStepStatus::Busy;
	default:
		OutErr.bBusy = false;
		{
			const FString Err = Db.GetLastError();
			OutErr.Message = !Err.IsEmpty() ? Err : FCalSqlDatabase::GetErrorForCode(Code);
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("SQLite execution failed");
			}
		}
		return EStepStatus::Error;
	}
}

bool StepDone(FCalSqlDatabase& Db, FCalSqlStatement& Stmt, FDbError& OutErr)
{
	const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
	Stmt.Reset();
	if (Status == EStepStatus::Done)
	{
		return true;
	}
	if (Status == EStepStatus::Row)
	{
		OutErr.bBusy = false;
		OutErr.Message = TEXT("Unexpected result row");
	}
	return false;
}

bool ExecNoRows(FCalSqlDatabase& Db, const TCHAR* Sql, FDbError& OutErr)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
	return StepDone(Db, Stmt, OutErr);
}

bool ExecDrainRows(FCalSqlDatabase& Db, const TCHAR* Sql, FDbError& OutErr)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
	if (!Stmt.IsValid())
	{
		OutErr.bBusy = false;
		const FString Err = Db.GetLastError();
		OutErr.Message = Err.IsEmpty() ? TEXT("Failed to prepare SQL statement") : Err;
		return false;
	}

	for (;;)
	{
		const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
		if (Status == EStepStatus::Row)
		{
			continue;
		}
		Stmt.Reset();
		return Status == EStepStatus::Done;
	}
}

bool QueryPragmaString(FCalSqlDatabase& Db, const TCHAR* Sql, FString& OutValue, FDbError& OutErr)
{
	OutValue.Reset();
	FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
	const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
	if (Status != EStepStatus::Row)
	{
		Stmt.Reset();
		if (Status == EStepStatus::Done)
		{
			OutErr.Message = TEXT("PRAGMA returned no value");
		}
		return false;
	}

	const bool bRead = Stmt.GetColumnValueByIndex(0, OutValue);
	while (StepStatement(Db, Stmt, OutErr) == EStepStatus::Row)
	{
	}
	Stmt.Reset();
	if (!bRead)
	{
		OutErr.Message = TEXT("Failed to read PRAGMA result");
		return false;
	}
	return true;
}

bool QueryPragmaInt(FCalSqlDatabase& Db, const TCHAR* Sql, int64& OutValue, FDbError& OutErr)
{
	OutValue = 0;
	FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
	const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
	if (Status != EStepStatus::Row)
	{
		Stmt.Reset();
		if (Status == EStepStatus::Done)
		{
			OutErr.Message = TEXT("PRAGMA returned no integer");
		}
		return false;
	}

	const bool bRead = Stmt.GetColumnValueByIndex(0, OutValue);
	while (StepStatement(Db, Stmt, OutErr) == EStepStatus::Row)
	{
	}
	Stmt.Reset();
	if (!bRead)
	{
		OutErr.Message = TEXT("Failed to read PRAGMA integer");
		return false;
	}
	return true;
}

bool QueryOptionalString(FCalSqlDatabase& Db, const TCHAR* Sql, bool& OutFound, FString& OutValue, FDbError& OutErr)
{
	OutFound = false;
	OutValue.Reset();
	FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
	const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
	if (Status == EStepStatus::Done)
	{
		Stmt.Reset();
		return true;
	}
	if (Status != EStepStatus::Row)
	{
		Stmt.Reset();
		return false;
	}

	OutFound = true;
	const bool bRead = Stmt.GetColumnValueByIndex(0, OutValue);
	while (StepStatement(Db, Stmt, OutErr) == EStepStatus::Row)
	{
	}
	Stmt.Reset();
	if (!bRead)
	{
		OutErr.Message = TEXT("Failed to read SQL string result");
		return false;
	}
	return true;
}

bool CheckForeignKeysClean(FCalSqlDatabase& Db, FDbError& OutErr)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(TEXT("PRAGMA foreign_key_check;"));
	const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
	if (Status == EStepStatus::Done)
	{
		Stmt.Reset();
		return true;
	}
	if (Status == EStepStatus::Row)
	{
		while (StepStatement(Db, Stmt, OutErr) == EStepStatus::Row)
		{
		}
		Stmt.Reset();
		OutErr.Message = TEXT("SQLite foreign_key_check reported constraint violations");
		return false;
	}
	Stmt.Reset();
	return false;
}

bool HasFiveTrackMasteryConstraint(const FString& TableSql)
{
	for (const FWeaponMasteryBinding& Binding : WeaponMasteryBindings)
	{
		const FString Quoted = FString::Printf(TEXT("'%s'"), Binding.DbKey);
		if (!TableSql.Contains(Quoted, ESearchCase::CaseSensitive))
		{
			return false;
		}
	}
	return true;
}

bool PathOrSidecarExists(const FString& BasePath)
{
	IFileManager& Fm = IFileManager::Get();
	return Fm.FileExists(*BasePath)
		|| Fm.DirectoryExists(*BasePath)
		|| Fm.FileExists(*(BasePath + TEXT("-wal")))
		|| Fm.FileExists(*(BasePath + TEXT("-shm")))
		|| Fm.FileExists(*(BasePath + TEXT("-journal")));
}

bool PickPreMigrationBackupPath(const FString& DbFileName, int64 FromVersion, FString& OutBackupPath)
{
	// Named after the first upgrade the save still needs, so a two-weapon save keeps its .pre-v2 name.
	const FString Base = DbFileName + (FromVersion < MasterySchemaVersion ? TEXT(".pre-v2.bak")
		: FromVersion < JournalSchemaVersion ? TEXT(".pre-v3.bak")
		: FromVersion < RollSchemaVersion ? TEXT(".pre-v4.bak")
		: FromVersion < TownSchemaVersion ? TEXT(".pre-v5.bak")
		: FromVersion < PartSchemaVersion ? TEXT(".pre-v6.bak") : TEXT(".pre-v7.bak"));
	const FString First = Base + TEXT(".sqlite");
	if (!PathOrSidecarExists(First))
	{
		OutBackupPath = First;
		return true;
	}
	for (int32 Suffix = 2; Suffix <= 1000; ++Suffix)
	{
		const FString Candidate = FString::Printf(TEXT("%s.%d.sqlite"), *Base, Suffix);
		if (!PathOrSidecarExists(Candidate))
		{
			OutBackupPath = Candidate;
			return true;
		}
	}
	return false;
}

bool CreatePreMigrationBackup(FCalSqlDatabase& Db, const FString& DbFileName, int64 FromVersion, FString& OutBackupPath, FDbError& OutErr)
{
	if (!PickPreMigrationBackupPath(DbFileName, FromVersion, OutBackupPath))
	{
		OutErr.Message = TEXT("Unable to allocate unique pre-migration backup path");
		return false;
	}

	// VACUUM INTO creates a complete standalone SQLite copy (including any committed WAL frames)
	// before any schema DDL runs, and refuses to overwrite an existing file.
	FCalSqlStatement Stmt = Db.PrepareStatement(TEXT("VACUUM INTO ?1;"));
	if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, OutBackupPath) || !StepDone(Db, Stmt, OutErr))
	{
		IFileManager& Fm = IFileManager::Get();
		Fm.Delete(*OutBackupPath, false, true, true);
		Fm.Delete(*(OutBackupPath + TEXT("-wal")), false, true, true);
		Fm.Delete(*(OutBackupPath + TEXT("-shm")), false, true, true);
		Fm.Delete(*(OutBackupPath + TEXT("-journal")), false, true, true);
		if (OutErr.Message.IsEmpty())
		{
			OutErr.Message = TEXT("Failed to create recoverable pre-migration backup");
		}
		return false;
	}
	return true;
}

// A save must have every table of the version it says it is, before anything touches it.
bool VerifyRequiredTablesExist(FCalSqlDatabase& Db, FDbError& OutErr, int64 Version)
{
	constexpr int32 JournalTableCount = 3, TownTableCount = 2, PartTableCount = 1; // The last entries below, absent before versions 3, 5 and 6.
	static const TCHAR* RequiredTables[] = {
		TEXT("accounts"),
		TEXT("sessions"),
		TEXT("characters"),
		TEXT("weapon_mastery"),
		TEXT("professions"),
		TEXT("items"),
		TEXT("grant_receipts"),
		TEXT("audit_log"),
		TEXT("journals"),
		TEXT("journal_jobs"),
		TEXT("world_state"),
		TEXT("town_projects"),
		TEXT("town_gifts"),
		TEXT("machine_parts"),
	};

	const int32 TableCount = static_cast<int32>(UE_ARRAY_COUNT(RequiredTables))
		- (Version < JournalSchemaVersion ? JournalTableCount : 0) - (Version < TownSchemaVersion ? TownTableCount : 0)
		- (Version < PartSchemaVersion ? PartTableCount : 0);
	for (int32 Index = 0; Index < TableCount; ++Index)
	{
		const TCHAR* TableName = RequiredTables[Index];
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name = ?1;"));
		int64 Found = 0;
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, TableName))
		{
			OutErr.Message = TEXT("Failed to prepare table existence check");
			return false;
		}
		const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
		const bool bRead = (Status == EStepStatus::Row) && Stmt.GetColumnValueByIndex(0, Found);
		Stmt.Reset();
		if (!bRead)
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("Failed to verify required profile tables");
			}
			return false;
		}
		if (Found != 1)
		{
			OutErr.Message = FString::Printf(TEXT("Missing required profile table '%s'"), TableName);
			return false;
		}
	}
	return true;
}

bool VerifyRequiredIndexesExist(FCalSqlDatabase& Db, FDbError& OutErr)
{
	static const TCHAR* RequiredIndexes[] = {
		TEXT("idx_sessions_active_account"),
		TEXT("idx_items_owner"),
		TEXT("idx_items_equipped_slot"),
	};

	for (const TCHAR* IndexName : RequiredIndexes)
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type = 'index' AND name = ?1;"));
		int64 Found = 0;
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, IndexName))
		{
			OutErr.Message = TEXT("Failed to prepare index existence check");
			return false;
		}
		const EStepStatus Status = StepStatement(Db, Stmt, OutErr);
		const bool bRead = (Status == EStepStatus::Row) && Stmt.GetColumnValueByIndex(0, Found);
		Stmt.Reset();
		if (!bRead)
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("Failed to verify required profile indexes");
			}
			return false;
		}
		if (Found != 1)
		{
			OutErr.Message = FString::Printf(TEXT("Missing required profile index '%s'"), IndexName);
			return false;
		}
	}
	return true;
}

struct FScopedImmediateTx
{
	explicit FScopedImmediateTx(FCalSqlDatabase& InDb)
		: Db(InDb)
	{
	}

	~FScopedImmediateTx()
	{
		Rollback();
	}

	bool Begin(FDbError& OutErr)
	{
		if (bActive)
		{
			OutErr.Message = TEXT("Transaction already active");
			return false;
		}
		bActive = ExecNoRows(Db, TEXT("BEGIN IMMEDIATE;"), OutErr);
		return bActive;
	}

	bool Commit(FDbError& OutErr)
	{
		if (!bActive)
		{
			OutErr.Message = TEXT("No active transaction");
			return false;
		}
		if (ExecNoRows(Db, TEXT("COMMIT;"), OutErr))
		{
			bActive = false;
			return true;
		}
		Rollback();
		return false;
	}

	void Rollback()
	{
		if (bActive)
		{
			FDbError Ignored;
			ExecNoRows(Db, TEXT("ROLLBACK;"), Ignored);
			bActive = false;
		}
	}

private:
	FCalSqlDatabase& Db;
	bool bActive = false;
};

// Lightweight canonical JSON helpers (no Json module dependency).
FString SerializeLookJson(const FCalLook& Look)
{
	return FString::Printf(
		TEXT("{\"build\":%u,\"face\":%u,\"tone\":%u,\"style\":%u,\"hair\":%u,\"iris\":%u,\"freckles\":%u,\"mark\":%u,\"pigment\":%u,\"dye\":%u,\"hideHelmet\":%s}"),
		static_cast<uint32>(Look.Build),
		static_cast<uint32>(Look.Face),
		static_cast<uint32>(Look.Tone),
		static_cast<uint32>(Look.Style),
		static_cast<uint32>(Look.Hair),
		static_cast<uint32>(Look.Iris),
		static_cast<uint32>(Look.Freckles),
		static_cast<uint32>(Look.Mark),
		static_cast<uint32>(Look.Pigment),
		static_cast<uint32>(Look.Dye),
		Look.bHideHelmet ? TEXT("true") : TEXT("false"));
}

void SkipWs(const FString& Str, int32& Pos)
{
	while (Pos < Str.Len() && FChar::IsWhitespace(Str[Pos]))
	{
		++Pos;
	}
}

bool ParseJsonQuotedString(const FString& Str, int32& Pos, FString& OutVal)
{
	SkipWs(Str, Pos);
	if (Pos >= Str.Len() || Str[Pos] != TEXT('"'))
	{
		return false;
	}
	++Pos;
	OutVal.Reset();
	while (Pos < Str.Len())
	{
		const TCHAR Ch = Str[Pos++];
		if (Ch == TEXT('"'))
		{
			return true;
		}
		if (Ch == TEXT('\\') || static_cast<uint32>(Ch) < 0x20u)
		{
			return false;
		}
		OutVal.AppendChar(Ch);
	}
	return false;
}

bool ParseJsonUInt(const FString& Str, int32& Pos, int32& OutVal)
{
	SkipWs(Str, Pos);
	if (Pos >= Str.Len() || !FChar::IsDigit(Str[Pos]))
	{
		return false;
	}
	int64 Accum = 0;
	while (Pos < Str.Len() && FChar::IsDigit(Str[Pos]))
	{
		Accum = Accum * 10 + (Str[Pos++] - TEXT('0'));
		if (Accum > TNumericLimits<int32>::Max())
		{
			return false;
		}
	}
	OutVal = static_cast<int32>(Accum);
	return true;
}

bool ParseJsonBool(const FString& Str, int32& Pos, bool& OutVal)
{
	SkipWs(Str, Pos);
	if (Str.Mid(Pos, 4).Equals(TEXT("true"), ESearchCase::CaseSensitive))
	{
		Pos += 4;
		OutVal = true;
		return true;
	}
	if (Str.Mid(Pos, 5).Equals(TEXT("false"), ESearchCase::CaseSensitive))
	{
		Pos += 5;
		OutVal = false;
		return true;
	}
	return false;
}

bool ParseLookJson(const FString& Json, FCalLook& OutLook)
{
	OutLook = FCalLook{};
	int32 Pos = 0;
	SkipWs(Json, Pos);
	if (Pos >= Json.Len() || Json[Pos] != TEXT('{'))
	{
		return false;
	}
	++Pos;

	uint32 SeenMask = 0;
	for (;;)
	{
		SkipWs(Json, Pos);
		if (Pos >= Json.Len())
		{
			return false;
		}
		if (Json[Pos] == TEXT('}'))
		{
			++Pos;
			break;
		}

		FString Key;
		if (!ParseJsonQuotedString(Json, Pos, Key))
		{
			return false;
		}
		SkipWs(Json, Pos);
		if (Pos >= Json.Len() || Json[Pos] != TEXT(':'))
		{
			return false;
		}
		++Pos;

		auto ReadU8Field = [&](uint8& Field, uint32 Bit) -> bool
		{
			if ((SeenMask & (1u << Bit)) != 0)
			{
				return false;
			}
			int32 Val = 0;
			if (!ParseJsonUInt(Json, Pos, Val) || Val < 0 || Val > 255)
			{
				return false;
			}
			Field = static_cast<uint8>(Val);
			SeenMask |= (1u << Bit);
			return true;
		};

		bool bFieldOk = false;
		if (Key == TEXT("build")) bFieldOk = ReadU8Field(OutLook.Build, 0);
		else if (Key == TEXT("face")) bFieldOk = ReadU8Field(OutLook.Face, 1);
		else if (Key == TEXT("tone")) bFieldOk = ReadU8Field(OutLook.Tone, 2);
		else if (Key == TEXT("style")) bFieldOk = ReadU8Field(OutLook.Style, 3);
		else if (Key == TEXT("hair")) bFieldOk = ReadU8Field(OutLook.Hair, 4);
		else if (Key == TEXT("iris")) bFieldOk = ReadU8Field(OutLook.Iris, 5);
		else if (Key == TEXT("freckles")) bFieldOk = ReadU8Field(OutLook.Freckles, 6);
		else if (Key == TEXT("mark")) bFieldOk = ReadU8Field(OutLook.Mark, 7);
		else if (Key == TEXT("pigment")) bFieldOk = ReadU8Field(OutLook.Pigment, 8);
		else if (Key == TEXT("dye")) bFieldOk = ReadU8Field(OutLook.Dye, 9);
		else if (Key == TEXT("hideHelmet"))
		{
			if ((SeenMask & (1u << 10)) == 0 && ParseJsonBool(Json, Pos, OutLook.bHideHelmet))
			{
				bFieldOk = true;
				SeenMask |= (1u << 10);
			}
		}

		if (!bFieldOk)
		{
			return false;
		}

		SkipWs(Json, Pos);
		if (Pos < Json.Len() && Json[Pos] == TEXT(','))
		{
			++Pos;
			continue;
		}
		if (Pos < Json.Len() && Json[Pos] == TEXT('}'))
		{
			++Pos;
			break;
		}
		return false;
	}

	SkipWs(Json, Pos);
	if (Pos != Json.Len() || SeenMask != ((1u << 11) - 1u))
	{
		return false;
	}
	return CalyxGear::IsLookValid(OutLook);
}

FString SerializeCoilsJson(const TArray<ECalItem>& Coils)
{
	FString Out = TEXT("[");
	for (int32 i = 0; i < Coils.Num(); ++i)
	{
		if (i > 0)
		{
			Out.AppendChar(TEXT(','));
		}
		Out.AppendInt(static_cast<int32>(Coils[i]));
	}
	Out.AppendChar(TEXT(']'));
	return Out;
}

bool ParseIntListJson(const FString& Json, TArray<int32>& OutValues)
{
	OutValues.Reset();
	int32 Pos = 0;
	SkipWs(Json, Pos);
	if (Pos >= Json.Len() || Json[Pos] != TEXT('['))
	{
		return false;
	}
	++Pos;

	SkipWs(Json, Pos);
	if (Pos < Json.Len() && Json[Pos] == TEXT(']'))
	{
		++Pos;
		SkipWs(Json, Pos);
		return Pos == Json.Len();
	}

	for (;;)
	{
		int32 Val = 0;
		if (!ParseJsonUInt(Json, Pos, Val))
		{
			return false;
		}
		OutValues.Add(Val);

		SkipWs(Json, Pos);
		if (Pos < Json.Len() && Json[Pos] == TEXT(','))
		{
			++Pos;
			continue;
		}
		if (Pos < Json.Len() && Json[Pos] == TEXT(']'))
		{
			++Pos;
			break;
		}
		return false;
	}

	SkipWs(Json, Pos);
	return Pos == Json.Len();
}

// "stat:value,stat:value"
FString SerializeAffixes(const TArray<FCalAffix>& Affixes)
{
	FString Out;
	for (int32 i = 0; i < Affixes.Num(); ++i)
	{
		Out += FString::Printf(TEXT("%s%d:%d"), i > 0 ? TEXT(",") : TEXT(""), static_cast<int32>(Affixes[i].Stat), Affixes[i].Value);
	}
	return Out;
}

// "item level;" and then the bonus stats. Quality has its own column.
FString SerializeRoll(const FCalItemRow& Row)
{
	return Row.ItemLevel == 0 ? FString()
		: FString::Printf(TEXT("%d;%s"), static_cast<int32>(Row.ItemLevel), *SerializeAffixes(Row.Affixes));
}

// The text must be exactly what this build would write, so nothing is silently dropped on the next save.
bool ParseAffixes(const FString& Text, TArray<FCalAffix>& Affixes)
{
	Affixes.Reset();
	if (Text.Len() > 64)
	{
		return false;
	}
	TArray<FString> Parts;
	Text.ParseIntoArray(Parts, TEXT(","));
	for (const FString& Part : Parts)
	{
		FString StatText, ValueText;
		if (!Part.Split(TEXT(":"), &StatText, &ValueText) || !StatText.IsNumeric() || !ValueText.IsNumeric())
		{
			return false;
		}
		const int32 Stat = FCString::Atoi(*StatText);
		if (Stat <= 0 || Stat >= static_cast<int32>(ECalAffix::Count) || Affixes.Num() >= CalyxGear::MaxAffixes)
		{
			return false;
		}
		FCalAffix& Affix = Affixes.AddDefaulted_GetRef();
		Affix.Stat = static_cast<ECalAffix>(Stat);
		Affix.Value = FCString::Atoi(*ValueText);
	}
	return SerializeAffixes(Affixes).Equals(Text, ESearchCase::CaseSensitive);
}

bool ParseRoll(const FString& Text, ECalRarity Quality, FCalItemRow& Row)
{
	if (Text.IsEmpty())
	{
		return true;
	}
	FString LevelText, AffixText;
	if (Text.Len() > 64 || !Text.Split(TEXT(";"), &LevelText, &AffixText) || !LevelText.IsNumeric())
	{
		return false;
	}
	const int32 ItemLevel = FCString::Atoi(*LevelText);
	if (ItemLevel < 1 || ItemLevel > CalyxGear::MaxItemLevel)
	{
		return false;
	}
	Row.ItemLevel = static_cast<uint8>(ItemLevel);
	Row.Quality = Quality;
	return ParseAffixes(AffixText, Row.Affixes) && SerializeRoll(Row).Equals(Text, ESearchCase::CaseSensitive);
}

bool ParseCoilsJson(const FString& Json, TArray<ECalItem>& OutCoils)
{
	OutCoils.Reset();
	TArray<int32> Values;
	if (!ParseIntListJson(Json, Values))
	{
		return false;
	}
	for (const int32 Val : Values)
	{
		if (Val <= static_cast<int32>(ECalItem::None) ||
			Val >= static_cast<int32>(ECalItem::Count) ||
			!CalyxGear::IsCoil(static_cast<ECalItem>(Val)))
		{
			return false;
		}
		OutCoils.Add(static_cast<ECalItem>(Val));
	}
	return true;
}

FString SerializeCountsJson(const TArray<int32>& Counts)
{
	FString Out = TEXT("[");
	for (int32 i = 0; i < Counts.Num(); ++i)
	{
		if (i > 0)
		{
			Out.AppendChar(TEXT(','));
		}
		Out.AppendInt(Counts[i]);
	}
	Out.AppendChar(TEXT(']'));
	return Out;
}

// Runs already finished, turned in or abandoned. Each of them can have paid out at most once.
int32 ClosedRuns(const FCalJobRun& Job)
{
	const bool bOpen = Job.State == ECalJobState::Active || Job.State == ECalJobState::Ready;
	return bOpen ? Job.Run - 1 : Job.Run;
}

// Carries discoveries over and refuses a candidate that forgets history or pays one run twice.
bool AdvanceJournal(const FCalJournal& Current, FCalJournal& Candidate, FString& OutSummary)
{
	OutSummary.Reset();
	const uint32 NewDiscoveries = Candidate.Discovered & ~Current.Discovered;
	Candidate.Discovered |= Current.Discovered;

	for (const FCalJobRun& Old : Current.Jobs)
	{
		const FCalJobRun* New = Candidate.Jobs.FindByPredicate([&Old](const FCalJobRun& Job) { return Job.Id == Old.Id; });
		if (!New)
		{
			if (Old.Run > 0)
			{
				return false;
			}
			continue;
		}
		const int32 Closed = ClosedRuns(*New) - ClosedRuns(Old);
		const int32 Paid = New->Completions - Old.Completions;
		if (New->Run < Old.Run || Closed < 0 || Paid < 0 || Paid > Closed)
		{
			return false;
		}
	}

	for (const FCalJobRun& New : Candidate.Jobs)
	{
		const FCalJobRun* Old = Current.Jobs.FindByPredicate([&New](const FCalJobRun& Job) { return Job.Id == New.Id; });
		if (New.Completions > (Old ? Old->Completions : 0))
		{
			OutSummary += FString::Printf(TEXT("turned_in:%d:%d "), New.Id, New.Run);
		}
	}
	if (NewDiscoveries != 0)
	{
		OutSummary += FString::Printf(TEXT("discovered:%u"), NewDiscoveries);
	}
	OutSummary.TrimEndInline();
	return true;
}

int64 CountStoredSunleaf(const FCalProgress& State)
{
	int64 Total = 0;
	for (const FCalItemRow& Row : State.Items)
	{
		if (Row.Kind == ECalItem::Sunleaf)
		{
			Total += Row.Quantity;
		}
	}
	return Total;
}

// Profession XP is never spent, so a candidate holding less than the save was built from incomplete state.
bool KeepsProfessionXp(const FCalProgress& Current, const FCalProgress& Candidate)
{
	for (const FProfessionBinding& Binding : ProfessionBindings)
	{
		if (Candidate.*(Binding.XpMember) < Current.*(Binding.XpMember))
		{
			return false;
		}
	}
	return true;
}

// Parts come only from a claimed wreck and go only into a commission, and then exactly as many as it takes.
bool KeepsParts(const FCalProgress& Current, const FCalProgress& Candidate, const FString& Action)
{
	const bool bAward = Action == TEXT("award"), bCommission = Action == CommissionAction;
	int32 Paid = 0;
	for (const FCalForgePart& Part : CalyxCommission::Parts())
	{
		const int32 Had = CalyxCommission::Count(Current, Part.Id), Has = CalyxCommission::Count(Candidate, Part.Id);
		if (Has > Had && !bAward)
		{
			return false;
		}
		if (Has < Had)
		{
			if (!bCommission || !CalyxCommission::Orders().ContainsByPredicate([&](const FCalCommission& Order)
				{ return Order.Part == Part.Id && Order.Count == Had - Has; }))
			{
				return false;
			}
			++Paid;
		}
	}
	return !bCommission || Paid == 1;
}

// A paid retune can only be settled by its owner's choice, and the choice is between exactly two sets of stats.
bool KeepsChoices(const FCalProgress& Current, const FCalProgress& Candidate, const FString& Action)
{
	for (const FCalItemRow& New : Candidate.Items)
	{
		if (New.Pending.Num() > 0 && !CalyxGear::Find(Current, New.Id))
		{
			return false;
		}
	}
	for (const FCalItemRow& Old : Current.Items)
	{
		const FCalItemRow* New = CalyxGear::Find(Candidate, Old.Id);
		if (Old.Pending.Num() == 0)
		{
			if (New && New->Pending.Num() > 0 && (Action != RetuneAction || New->Affixes != Old.Affixes))
			{
				return false;
			}
			continue;
		}
		if (!New || New->ItemLevel != Old.ItemLevel || New->Quality != Old.Quality)
		{
			return false;
		}
		const bool bWaits = New->Pending == Old.Pending && New->Affixes == Old.Affixes;
		const bool bSettled = Action == RetuneChoiceAction && New->Pending.Num() == 0 && (New->Affixes == Old.Affixes || New->Affixes == Old.Pending);
		if (!bWaits && !bSettled)
		{
			return false;
		}
	}
	return true;
}

// What moved and by how much, old:new. The audit row's own shards and salvage columns hold only the new totals, and
// scripts/shard_report.py needs the change itself.
void AppendFieldSummary(const FCalProgress& Current, const FCalProgress& Candidate, FString& Summary)
{
	auto Add = [&Summary](const TCHAR* Key, int64 Old, int64 New)
	{
		if (Old != New)
		{
			Summary += FString::Printf(TEXT("%s%s:%lld:%lld"), Summary.IsEmpty() ? TEXT("") : TEXT(" "), Key,
				static_cast<long long>(Old), static_cast<long long>(New));
		}
	};
	Add(TEXT("xp"), Current.XP, Candidate.XP); // and a gain: for everything that paid, added by HandleCommit
	Add(TEXT("shards"), Current.Shards, Candidate.Shards);
	Add(TEXT("salvage"), Current.Salvage, Candidate.Salvage);
	Add(TEXT("sunleaf"), CountStoredSunleaf(Current), CountStoredSunleaf(Candidate));
	for (const FProfessionBinding& Binding : ProfessionBindings)
	{
		Add(Binding.DbKey, Current.*(Binding.XpMember), Candidate.*(Binding.XpMember));
	}
	for (const FCalForgePart& Part : CalyxCommission::Parts())
	{
		Add(*FString::Printf(TEXT("part_%d"), Part.Id), CalyxCommission::Count(Current, Part.Id), CalyxCommission::Count(Candidate, Part.Id));
	}
	for (const FCalItemRow& Old : Current.Items)
	{
		const FCalItemRow* New = Old.Pending.Num() > 0 ? CalyxGear::Find(Candidate, Old.Id) : nullptr;
		if (New && New->Pending.Num() == 0)
		{
			Summary += FString::Printf(TEXT("%skept:%s"), Summary.IsEmpty() ? TEXT("") : TEXT(" "), New->Affixes == Old.Pending ? TEXT("new") : TEXT("old"));
		}
	}
}

struct FEquipmentSnapshot
{
	FString PrimaryWeaponUid;
	FString SecondaryWeaponUid;
	FString HeadUid;
	FString ChestUid;
	FString GlovesUid;
	FString LegsUid;
	FString BackUid;

	FString ToArmorJson() const
	{
		return FString::Printf(
			TEXT("{\"head\":\"%s\",\"chest\":\"%s\",\"gloves\":\"%s\",\"legs\":\"%s\",\"back\":\"%s\"}"),
			*HeadUid, *ChestUid, *GlovesUid, *LegsUid, *BackUid);
	}
};

FEquipmentSnapshot BuildEquipmentSnapshot(const TArray<FCalItemRow>& Items)
{
	FEquipmentSnapshot Snap;
	for (const FCalItemRow& Row : Items)
	{
		if (Row.Equipped == ECalSlot::None)
		{
			continue;
		}
		const FString Uid = Row.Id.ToString(EGuidFormats::DigitsWithHyphensLower);
		switch (Row.Equipped)
		{
		case ECalSlot::Primary:   Snap.PrimaryWeaponUid = Uid; break;
		case ECalSlot::Secondary: Snap.SecondaryWeaponUid = Uid; break;
		case ECalSlot::Head:      Snap.HeadUid = Uid; break;
		case ECalSlot::Chest:     Snap.ChestUid = Uid; break;
		case ECalSlot::Gloves:    Snap.GlovesUid = Uid; break;
		case ECalSlot::Legs:      Snap.LegsUid = Uid; break;
		case ECalSlot::Back:      Snap.BackUid = Uid; break;
		default: break;
		}
	}
	return Snap;
}

bool ValidateCheckpointValue(const FCalCheckpoint& Cp, FString& OutError)
{
	if (!FMath::IsFinite(Cp.At.X) || !FMath::IsFinite(Cp.At.Y) || !FMath::IsFinite(Cp.At.Z) ||
		FMath::Abs(Cp.At.X) > MaxCheckpointCoord ||
		FMath::Abs(Cp.At.Y) > MaxCheckpointCoord ||
		FMath::Abs(Cp.At.Z) > MaxCheckpointCoord)
	{
		OutError = TEXT("Invalid checkpoint coordinates");
		return false;
	}
	if (Cp.Hp < 0 || Cp.Hp > MaxCheckpointHp)
	{
		OutError = TEXT("Invalid checkpoint HP");
		return false;
	}
	if (!FMath::IsFinite(Cp.Stamina) || Cp.Stamina < 0.0f || Cp.Stamina > MaxCheckpointStamina)
	{
		OutError = TEXT("Invalid checkpoint stamina");
		return false;
	}
	if (Cp.Sequence < 0)
	{
		OutError = TEXT("Invalid checkpoint sequence");
		return false;
	}
	return true;
}

bool ValidateProgressState(
	const FCalProgress& Raw,
	bool bIsCreate,
	FCalProgress& OutCleanState,
	FString& OutNameKey,
	FString& OutError)
{
	OutCleanState = Raw;
	OutNameKey.Reset();

	if (bIsCreate)
	{
		if (OutCleanState.Revision == 0)
		{
			OutCleanState.Revision = 1;
		}
		if (OutCleanState.Revision != 1)
		{
			OutError = TEXT("Initial character revision must be 1");
			return false;
		}
	}
	else
	{
		if (OutCleanState.Revision < 1 || OutCleanState.Revision >= TNumericLimits<int32>::Max())
		{
			OutError = TEXT("Invalid revision");
			return false;
		}
	}

	FString CleanName;
	if (!CalyxGear::CheckName(OutCleanState.Name, CleanName, OutNameKey, OutError) ||
		CleanName.IsEmpty() || OutNameKey.IsEmpty())
	{
		if (OutError.IsEmpty())
		{
			OutError = TEXT("Invalid character name");
		}
		return false;
	}
	OutCleanState.Name = CleanName;

	if (!CalyxGear::IsLookValid(OutCleanState.Look))
	{
		OutError = TEXT("Invalid character appearance");
		return false;
	}

	if (OutCleanState.XP < 0 || OutCleanState.Shards < 0 || OutCleanState.Salvage < 0)
	{
		OutError = TEXT("Negative progression or currency value");
		return false;
	}
	for (const FWeaponMasteryBinding& Binding : WeaponMasteryBindings)
	{
		if (OutCleanState.*(Binding.XpMember) < 0)
		{
			OutError = TEXT("Negative weapon mastery XP");
			return false;
		}
	}
	for (const FProfessionBinding& Binding : ProfessionBindings)
	{
		if (OutCleanState.*(Binding.XpMember) < 0)
		{
			OutError = TEXT("Negative profession XP");
			return false;
		}
	}

	// Defense-in-depth item, slot, weapon pairing, coil, UUID and bag checks before authoritative gear validation.
	TSet<FGuid> SeenIds;
	SeenIds.Reserve(OutCleanState.Items.Num());
	uint32 EquippedSlotMask = 0;
	int32 BagCount = 0;
	ECalItem PrimaryWeaponKind = ECalItem::None;
	ECalItem SecondaryWeaponKind = ECalItem::None;

	for (const FCalItemRow& Row : OutCleanState.Items)
	{
		if (!Row.Id.IsValid())
		{
			OutError = TEXT("Item has invalid Guid");
			return false;
		}
		if (SeenIds.Contains(Row.Id))
		{
			OutError = TEXT("Duplicate item Guid");
			return false;
		}
		SeenIds.Add(Row.Id);

		const uint8 KindVal = static_cast<uint8>(Row.Kind);
		if (KindVal <= static_cast<uint8>(ECalItem::None) || KindVal >= static_cast<uint8>(ECalItem::Count))
		{
			OutError = TEXT("Unknown item kind");
			return false;
		}
		if (Row.Quantity < 1)
		{
			OutError = TEXT("Invalid item quantity");
			return false;
		}

		const FCalItemInfo& Info = CalyxGear::Info(Row.Kind);
		const bool bIsWeaponItem = CalyxGear::IsWeapon(Row.Kind);
		if (Row.Equipped != ECalSlot::None)
		{
			const uint8 SlotVal = static_cast<uint8>(Row.Equipped);
			if (SlotVal < static_cast<uint8>(ECalSlot::Primary) || SlotVal > static_cast<uint8>(ECalSlot::Back))
			{
				OutError = TEXT("Invalid equipped slot");
				return false;
			}
			const bool bIsWeaponSlot = (Row.Equipped == ECalSlot::Primary || Row.Equipped == ECalSlot::Secondary);
			if (bIsWeaponSlot)
			{
				if (!bIsWeaponItem)
				{
					OutError = TEXT("Non-weapon item cannot be equipped in a weapon slot");
					return false;
				}
				if (Row.Equipped == ECalSlot::Primary)
				{
					PrimaryWeaponKind = Row.Kind;
				}
				else
				{
					SecondaryWeaponKind = Row.Kind;
				}
			}
			else
			{
				if (bIsWeaponItem || Info.Slot != Row.Equipped)
				{
					OutError = TEXT("Item does not match equipped slot");
					return false;
				}
			}
			if (Row.Quantity != 1)
			{
				OutError = TEXT("Equipped item must have quantity 1");
				return false;
			}
			const uint32 Bit = 1u << SlotVal;
			if ((EquippedSlotMask & Bit) != 0)
			{
				OutError = TEXT("Multiple items equipped in the same slot");
				return false;
			}
			EquippedSlotMask |= Bit;
		}
		else
		{
			++BagCount;
		}

		if (Row.Coils.Num() > Info.Sockets)
		{
			OutError = TEXT("Item exceeds available coil sockets");
			return false;
		}
		for (const ECalItem Coil : Row.Coils)
		{
			if (!CalyxGear::IsCoil(Coil))
			{
				OutError = TEXT("Invalid coil in item socket");
				return false;
			}
		}
	}

	if (CountStoredSunleaf(OutCleanState) > MaxStoredSunleaf)
	{
		OutError = TEXT("Too much Sunleaf");
		return false;
	}

	if (PrimaryWeaponKind == ECalItem::None || SecondaryWeaponKind == ECalItem::None)
	{
		OutError = TEXT("Character must have both primary and secondary weapons equipped");
		return false;
	}
	if (PrimaryWeaponKind == SecondaryWeaponKind)
	{
		OutError = TEXT("Primary and secondary weapons must be distinct");
		return false;
	}

	if (BagCount > CalyxGear::BagSize)
	{
		OutError = TEXT("Inventory bag capacity exceeded");
		return false;
	}

	if (!CalyxGear::IsValid(OutCleanState))
	{
		OutError = TEXT("Profile state failed authoritative gear validation");
		return false;
	}

	// Structure only. This runs on the writer thread and never touches the job catalogue.
	return CalyxJobs::Valid(OutCleanState.Journal, OutError);
}

// Every character keeps its level and its share of the way to the next one, and gets a line in the audit log that says so.
// Craft skills and weapon mastery kept their tables. What somebody has made before is no longer a first time.
bool RescaleExperience(FCalSqlDatabase& Db, FDbError& OutErr)
{
	TArray<TPair<FString, int32>> Found;
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(TEXT("SELECT id, xp FROM characters ORDER BY id;"));
		if (!Stmt.IsValid())
		{
			OutErr.Message = TEXT("Failed to prepare experience query");
			return false;
		}
		EStepStatus Step;
		while ((Step = StepStatement(Db, Stmt, OutErr)) == EStepStatus::Row)
		{
			TPair<FString, int32>& Row = Found.AddDefaulted_GetRef();
			if (!Stmt.GetColumnValueByIndex(0, Row.Key) || !Stmt.GetColumnValueByIndex(1, Row.Value))
			{
				OutErr.Message = TEXT("Failed to read a character's experience");
				return false;
			}
		}
		if (Step != EStepStatus::Done)
		{
			return false;
		}
	}
	const FString NowUtc = FDateTime::UtcNow().ToIso8601();
	for (const TPair<FString, int32>& Row : Found)
	{
		const int32 Now = CalyxExperience::FromFirstTable(Row.Value);
		FCalSqlStatement Set = Db.PrepareStatement(TEXT("UPDATE characters SET xp = ?1, level = ?2 WHERE id = ?3;"));
		FCalSqlStatement Log = Db.PrepareStatement(
			TEXT("INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count, summary) ")
			TEXT("SELECT ?1, account_id, id, ?2, '', revision, xp, shards, salvage, (SELECT COUNT(*) FROM items WHERE owner_id = characters.id), ?3 ")
			TEXT("FROM characters WHERE id = ?4;"));
		FCalSqlStatement Made = Db.PrepareStatement(
			TEXT("INSERT OR IGNORE INTO grant_receipts (character_id, grant_key, action, revision, created_utc) ")
			TEXT("SELECT character_id, 'recipe:' || substr(grant_key, 7, instr(substr(grant_key, 7), ':') - 1), 'gain', MIN(revision), MIN(created_utc) ")
			TEXT("FROM grant_receipts WHERE character_id = ?1 AND action = 'craft' AND grant_key GLOB 'craft:[0-9]*:*' GROUP BY 2;"));
		if (!Set.IsValid() || !Set.SetBindingValueByIndex(1, Now) || !Set.SetBindingValueByIndex(2, CalyxGear::Level(Now)) ||
			!Set.SetBindingValueByIndex(3, Row.Key) || !StepDone(Db, Set, OutErr) ||
			!Log.IsValid() || !Log.SetBindingValueByIndex(1, NowUtc) || !Log.SetBindingValueByIndex(2, RescaleAction) ||
			!Log.SetBindingValueByIndex(3, FString::Printf(TEXT("xp:%d:%d"), Row.Value, Now)) ||
			!Log.SetBindingValueByIndex(4, Row.Key) || !StepDone(Db, Log, OutErr) ||
			!Made.IsValid() || !Made.SetBindingValueByIndex(1, Row.Key) || !StepDone(Db, Made, OutErr))
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("Failed to move a character to the new level table");
			}
			return false;
		}
	}
	return true;
}

bool InitializeSchema(FCalSqlDatabase& Db, const FString& FileName, bool bIsMemory, FDbError& OutErr)
{
	if (!ExecDrainRows(Db, TEXT("PRAGMA foreign_keys = ON;"), OutErr))
	{
		return false;
	}

	int64 ForeignKeysEnabled = 0;
	if (!QueryPragmaInt(Db, TEXT("PRAGMA foreign_keys;"), ForeignKeysEnabled, OutErr) || ForeignKeysEnabled != 1)
	{
		if (OutErr.Message.IsEmpty())
		{
			OutErr.Message = TEXT("Failed to enable SQLite foreign_keys");
		}
		return false;
	}

	if (!bIsMemory)
	{
		if (!ExecDrainRows(Db, TEXT("PRAGMA busy_timeout = 1000;"), OutErr))
		{
			return false;
		}
		FString JournalMode;
		if (!QueryPragmaString(Db, TEXT("PRAGMA journal_mode = WAL;"), JournalMode, OutErr) ||
			!JournalMode.Equals(TEXT("wal"), ESearchCase::IgnoreCase))
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = FString::Printf(TEXT("Failed to enable SQLite WAL mode (got '%s')"), *JournalMode);
			}
			return false;
		}
		if (!ExecDrainRows(Db, TEXT("PRAGMA synchronous = FULL;"), OutErr) ||
			!ExecDrainRows(Db, TEXT("PRAGMA temp_store = MEMORY;"), OutErr))
		{
			return false;
		}
	}

	int64 UserVersion = 0;
	if (!QueryPragmaInt(Db, TEXT("PRAGMA user_version;"), UserVersion, OutErr))
	{
		return false;
	}
	if (UserVersion < 0 || UserVersion > ProfileSchemaVersion)
	{
		OutErr.Message = FString::Printf(
			TEXT("Unsupported profile database schema version %lld (max supported %d)"),
			static_cast<long long>(UserVersion),
			ProfileSchemaVersion);
		return false;
	}

	int64 ExistingTableCount = 0;
	if (!QueryPragmaInt(
		Db,
		TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%';"),
		ExistingTableCount,
		OutErr))
	{
		return false;
	}

	bool bHasWeaponMastery = false;
	FString WeaponMasterySql;
	if (!QueryOptionalString(
		Db,
		TEXT("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = 'weapon_mastery';"),
		bHasWeaponMastery,
		WeaponMasterySql,
		OutErr))
	{
		return false;
	}

	const bool bBrandNewDb = (ExistingTableCount == 0 && UserVersion == 0);
	bool bNeedsMigration = false;
	bool bNeedsMasteryRebuild = false;
	static_assert(ProfileSchemaVersion == 7, "Update SetSchemaVersionSql and the migration steps together");

	if (!bBrandNewDb)
	{
		if (!bHasWeaponMastery)
		{
			OutErr.Message = TEXT("Database is not a valid Calyx profile store (missing weapon_mastery table)");
			return false;
		}
		const bool bHasFiveTracks = HasFiveTrackMasteryConstraint(WeaponMasterySql);
		if (UserVersion >= MasterySchemaVersion && !bHasFiveTracks)
		{
			OutErr.Message = TEXT("Profile schema version is inconsistent with weapon_mastery constraint");
			return false;
		}
		bNeedsMasteryRebuild = !bHasFiveTracks;
		bNeedsMigration = UserVersion < ProfileSchemaVersion;
	}

	if (bNeedsMigration && !bIsMemory)
	{
		if (!VerifyRequiredTablesExist(Db, OutErr, UserVersion))
		{
			return false;
		}
		FString BackupPath;
		if (!CreatePreMigrationBackup(Db, FileName, UserVersion, BackupPath, OutErr))
		{
			return false;
		}
		UE_LOG(LogCalyx, Display, TEXT("FCalyxProfileStore created pre-migration backup at '%s'."), *BackupPath);
	}

	static const TCHAR* SchemaStatements[] = {
		TEXT("CREATE TABLE IF NOT EXISTS accounts (")
		TEXT("id TEXT PRIMARY KEY CHECK (length(id) > 0), ")
		TEXT("local_slot INTEGER NOT NULL UNIQUE CHECK (local_slot >= 1 AND local_slot <= 20), ")
		TEXT("discord_id TEXT UNIQUE, ")
		TEXT("display_name TEXT NOT NULL DEFAULT '', ")
		TEXT("avatar_url TEXT NOT NULL DEFAULT '', ")
		TEXT("role TEXT NOT NULL DEFAULT 'player' CHECK (role IN ('player', 'gm')), ")
		TEXT("allowlisted INTEGER NOT NULL DEFAULT 1 CHECK (allowlisted IN (0, 1)), ")
		TEXT("preferences_json TEXT NOT NULL DEFAULT '{}', ")
		TEXT("created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), ")
		TEXT("updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS sessions (")
		TEXT("token_digest TEXT PRIMARY KEY CHECK (length(token_digest) = 64), ")
		TEXT("account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE, ")
		TEXT("issued_at TEXT NOT NULL CHECK (length(issued_at) > 0), ")
		TEXT("expires_at TEXT NOT NULL CHECK (length(expires_at) > 0), ")
		TEXT("revoked_at TEXT")
		TEXT(");"),

		TEXT("CREATE UNIQUE INDEX IF NOT EXISTS idx_sessions_active_account ")
		TEXT("ON sessions(account_id) WHERE revoked_at IS NULL;"),

		TEXT("CREATE TABLE IF NOT EXISTS characters (")
		TEXT("id TEXT PRIMARY KEY CHECK (length(id) > 0), ")
		TEXT("account_id TEXT NOT NULL UNIQUE REFERENCES accounts(id) ON DELETE CASCADE, ")
		TEXT("name TEXT NOT NULL CHECK (length(name) > 0), ")
		TEXT("name_key TEXT NOT NULL UNIQUE CHECK (length(name_key) > 0), ")
		TEXT("appearance_version INTEGER NOT NULL DEFAULT 1 CHECK (appearance_version >= 1), ")
		TEXT("appearance_json TEXT NOT NULL CHECK (length(appearance_json) > 0), ")
		TEXT("level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), ")
		TEXT("xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), ")
		TEXT("shards INTEGER NOT NULL DEFAULT 0 CHECK (shards >= 0), ")
		TEXT("salvage INTEGER NOT NULL DEFAULT 0 CHECK (salvage >= 0), ")
		TEXT("revision INTEGER NOT NULL DEFAULT 1 CHECK (revision >= 1), ")
		TEXT("hp INTEGER NOT NULL DEFAULT 100 CHECK (hp >= 0), ")
		TEXT("stamina REAL NOT NULL DEFAULT 100.0 CHECK (stamina >= 0.0), ")
		TEXT("active_weapon INTEGER NOT NULL DEFAULT 0 CHECK (active_weapon IN (0, 1)), ")
		TEXT("zone_id TEXT NOT NULL DEFAULT 'emerald_reach' CHECK (length(zone_id) > 0), ")
		TEXT("pos_x REAL NOT NULL DEFAULT -950.0, ")
		TEXT("pos_y REAL NOT NULL DEFAULT 0.0, ")
		TEXT("pos_z REAL NOT NULL DEFAULT 95.0, ")
		TEXT("safe_zone TEXT NOT NULL DEFAULT 'emerald_reach' CHECK (length(safe_zone) > 0), ")
		TEXT("safe_pos_x REAL NOT NULL DEFAULT -950.0, ")
		TEXT("safe_pos_y REAL NOT NULL DEFAULT 0.0, ")
		TEXT("safe_pos_z REAL NOT NULL DEFAULT 95.0, ")
		TEXT("checkpoint_revision INTEGER NOT NULL DEFAULT 0 CHECK (checkpoint_revision >= 0), ")
		TEXT("primary_weapon_uid TEXT NOT NULL DEFAULT '', ")
		TEXT("secondary_weapon_uid TEXT NOT NULL DEFAULT '', ")
		TEXT("armor_slots_json TEXT NOT NULL DEFAULT '{}', ")
		TEXT("created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), ")
		TEXT("updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS weapon_mastery (")
		TEXT("character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
		TEXT("weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow', 'maul', 'pulse', 'mender')), ")
		TEXT("level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), ")
		TEXT("xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), ")
		TEXT("PRIMARY KEY (character_id, weapon_type)")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS professions (")
		TEXT("character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
		TEXT("profession_type TEXT NOT NULL CHECK (length(profession_type) > 0), ")
		TEXT("level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), ")
		TEXT("xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), ")
		TEXT("PRIMARY KEY (character_id, profession_type)")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS items (")
		TEXT("uid TEXT PRIMARY KEY CHECK (length(uid) > 0), ")
		TEXT("owner_type TEXT NOT NULL CHECK (owner_type IN ('inventory', 'equipped', 'guild_vault')), ")
		TEXT("owner_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
		TEXT("template_id INTEGER NOT NULL CHECK (template_id > 0), ")
		TEXT("rarity INTEGER NOT NULL DEFAULT 0 CHECK (rarity >= 0 AND rarity <= 3), ")
		TEXT("quantity INTEGER NOT NULL DEFAULT 1 CHECK (quantity >= 1), ")
		TEXT("coils_json TEXT NOT NULL DEFAULT '[]', ")
		TEXT("roll TEXT NOT NULL DEFAULT '', ") // Empty for a plain piece, otherwise SerializeRoll.
		TEXT("pending TEXT NOT NULL DEFAULT '', ") // SerializeAffixes of a paid retune that waits for its choice.
		TEXT("equipped_slot INTEGER NOT NULL DEFAULT 0 CHECK (equipped_slot >= 0 AND equipped_slot <= 7), ")
		TEXT("slot_index INTEGER NOT NULL DEFAULT 0 CHECK (slot_index >= 0), ")
		TEXT("CHECK ((owner_type = 'equipped' AND equipped_slot > 0) OR (owner_type != 'equipped' AND equipped_slot = 0))")
		TEXT(");"),

		TEXT("CREATE INDEX IF NOT EXISTS idx_items_owner ON items(owner_id, slot_index);"),

		TEXT("CREATE UNIQUE INDEX IF NOT EXISTS idx_items_equipped_slot ")
		TEXT("ON items(owner_id, equipped_slot) WHERE owner_type = 'equipped' AND equipped_slot > 0;"),

		TEXT("CREATE TABLE IF NOT EXISTS grant_receipts (")
		TEXT("character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
		TEXT("grant_key TEXT NOT NULL CHECK (length(grant_key) > 0), ")
		TEXT("action TEXT NOT NULL CHECK (length(action) > 0), ")
		TEXT("revision INTEGER NOT NULL CHECK (revision >= 1), ")
		TEXT("created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), ")
		TEXT("PRIMARY KEY (character_id, grant_key)")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS audit_log (")
		TEXT("id INTEGER PRIMARY KEY AUTOINCREMENT, ")
		TEXT("created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), ")
		TEXT("account_id TEXT NOT NULL CHECK (length(account_id) > 0), ")
		TEXT("character_id TEXT NOT NULL CHECK (length(character_id) > 0), ")
		TEXT("action TEXT NOT NULL CHECK (length(action) > 0), ")
		TEXT("grant_key TEXT NOT NULL DEFAULT '', ")
		TEXT("revision INTEGER NOT NULL CHECK (revision >= 1), ")
		TEXT("xp INTEGER NOT NULL CHECK (xp >= 0), ")
		TEXT("shards INTEGER NOT NULL CHECK (shards >= 0), ")
		TEXT("salvage INTEGER NOT NULL CHECK (salvage >= 0), ")
		TEXT("item_count INTEGER NOT NULL CHECK (item_count >= 0), ")
		TEXT("summary TEXT NOT NULL DEFAULT ''")
		TEXT(");"),
	};

	// Added in version 3. Created exactly once, so an existing save can never have a lost journal
	// quietly replaced with an empty one.
	static const TCHAR* JournalStatements[] = {
		TEXT("CREATE TABLE journals (")
		TEXT("character_id TEXT PRIMARY KEY REFERENCES characters(id) ON DELETE CASCADE, ")
		TEXT("pinned INTEGER NOT NULL DEFAULT 0 CHECK (pinned >= 0), ")
		TEXT("discovered INTEGER NOT NULL DEFAULT 0 CHECK (discovered >= 0 AND discovered <= 4294967295)")
		TEXT(");"),

		TEXT("CREATE TABLE journal_jobs (")
		TEXT("character_id TEXT NOT NULL REFERENCES journals(character_id) ON DELETE CASCADE, ")
		TEXT("job_id INTEGER NOT NULL CHECK (job_id >= 1), ")
		TEXT("slot_index INTEGER NOT NULL CHECK (slot_index >= 0 AND slot_index < 64), ")
		TEXT("state INTEGER NOT NULL CHECK (state >= 0 AND state <= 3), ")
		TEXT("run INTEGER NOT NULL CHECK (run >= 0), ")
		TEXT("completions INTEGER NOT NULL CHECK (completions >= 0 AND completions <= run), ")
		TEXT("counts_json TEXT NOT NULL DEFAULT '[]', ")
		TEXT("PRIMARY KEY (character_id, job_id)")
		TEXT(");"),

		// One row for the whole world. Relay bits are only ever added.
		TEXT("CREATE TABLE world_state (")
		TEXT("id INTEGER PRIMARY KEY CHECK (id = 1), ")
		TEXT("relays INTEGER NOT NULL DEFAULT 0 CHECK (relays >= 0 AND relays <= 4294967295), ")
		TEXT("updated_utc TEXT NOT NULL DEFAULT ''")
		TEXT(");"),

		TEXT("INSERT INTO journals (character_id) SELECT id FROM characters;"),
		TEXT("INSERT INTO world_state (id) VALUES (1);"),
	};

	// Added in version 5, and also created exactly once. Sunreach pays for one bill together: the running total, and a line for everyone
	// who gave. The line keeps the giver's name, so it still reads right if their character is ever removed.
	static const TCHAR* TownStatements[] = {
		TEXT("CREATE TABLE town_projects (")
		TEXT("project_id INTEGER PRIMARY KEY CHECK (project_id >= 1), ")
		TEXT("shards INTEGER NOT NULL DEFAULT 0 CHECK (shards >= 0), ")
		TEXT("salvage INTEGER NOT NULL DEFAULT 0 CHECK (salvage >= 0), ")
		TEXT("sunleaf INTEGER NOT NULL DEFAULT 0 CHECK (sunleaf >= 0), ")
		TEXT("completed_utc TEXT NOT NULL DEFAULT '', ") // Empty until the bill is paid. Never cleared.
		TEXT("updated_utc TEXT NOT NULL CHECK (length(updated_utc) > 0)")
		TEXT(");"),

		TEXT("CREATE TABLE town_gifts (")
		TEXT("project_id INTEGER NOT NULL REFERENCES town_projects(project_id), ")
		TEXT("character_id TEXT NOT NULL CHECK (length(character_id) > 0), ")
		TEXT("name TEXT NOT NULL CHECK (length(name) > 0), ")
		TEXT("shards INTEGER NOT NULL DEFAULT 0 CHECK (shards >= 0), ")
		TEXT("salvage INTEGER NOT NULL DEFAULT 0 CHECK (salvage >= 0), ")
		TEXT("sunleaf INTEGER NOT NULL DEFAULT 0 CHECK (sunleaf >= 0), ")
		TEXT("first_utc TEXT NOT NULL CHECK (length(first_utc) > 0), ")
		TEXT("PRIMARY KEY (project_id, character_id)")
		TEXT(");"),
	};

	// Added in version 6, also once only.
	static const TCHAR* PartStatements[] = {
		TEXT("CREATE TABLE machine_parts (")
		TEXT("character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
		TEXT("part_id INTEGER NOT NULL CHECK (part_id >= 1), ")
		TEXT("quantity INTEGER NOT NULL CHECK (quantity >= 0), ")
		TEXT("PRIMARY KEY (character_id, part_id)")
		TEXT(");"),
	};

	static const TCHAR* IndexStatements[] = {
		TEXT("CREATE UNIQUE INDEX IF NOT EXISTS idx_sessions_active_account ")
		TEXT("ON sessions(account_id) WHERE revoked_at IS NULL;"),

		TEXT("CREATE INDEX IF NOT EXISTS idx_items_owner ON items(owner_id, slot_index);"),

		TEXT("CREATE UNIQUE INDEX IF NOT EXISTS idx_items_equipped_slot ")
		TEXT("ON items(owner_id, equipped_slot) WHERE owner_type = 'equipped' AND equipped_slot > 0;"),
	};

	FScopedImmediateTx Tx(Db);
	if (!Tx.Begin(OutErr))
	{
		return false;
	}

	if (bBrandNewDb)
	{
		for (const TCHAR* Sql : SchemaStatements)
		{
			if (!ExecNoRows(Db, Sql, OutErr))
			{
				return false;
			}
		}
		for (const TCHAR* Sql : JournalStatements)
		{
			if (!ExecNoRows(Db, Sql, OutErr))
			{
				return false;
			}
		}
		for (const TCHAR* Sql : TownStatements)
		{
			if (!ExecNoRows(Db, Sql, OutErr))
			{
				return false;
			}
		}
		for (const TCHAR* Sql : PartStatements)
		{
			if (!ExecNoRows(Db, Sql, OutErr))
			{
				return false;
			}
		}
		if (!ExecNoRows(Db, SetSchemaVersionSql, OutErr))
		{
			return false;
		}
	}
	else if (bNeedsMigration)
	{
		if (!VerifyRequiredTablesExist(Db, OutErr, UserVersion) || !CheckForeignKeysClean(Db, OutErr))
		{
			return false;
		}

		if (UserVersion < MasterySchemaVersion)
		{
			// Ensure existing v1 characters have intact spear + bow mastery rows and no unknown weapon_type identities.
			int64 MissingV1MasteryChars = 0;
			if (!QueryPragmaInt(
				Db,
				TEXT("SELECT COUNT(*) FROM characters c ")
				TEXT("WHERE (SELECT COUNT(*) FROM weapon_mastery m ")
				TEXT("WHERE m.character_id = c.id AND m.weapon_type IN ('spear', 'bow')) != 2;"),
				MissingV1MasteryChars,
				OutErr))
			{
				return false;
			}
			if (MissingV1MasteryChars != 0)
			{
				OutErr.Message = TEXT("Pre-migration v1 database has characters missing required spear/bow weapon_mastery rows");
				return false;
			}

			int64 UnknownMasteryRows = 0;
			if (!QueryPragmaInt(
				Db,
				TEXT("SELECT COUNT(*) FROM weapon_mastery ")
				TEXT("WHERE weapon_type NOT IN ('spear', 'bow', 'maul', 'pulse', 'mender');"),
				UnknownMasteryRows,
				OutErr))
			{
				return false;
			}
			if (UnknownMasteryRows != 0)
			{
				OutErr.Message = TEXT("Pre-migration database contains unrecognized weapon_mastery weapon_type identities");
				return false;
			}

			if (bNeedsMasteryRebuild)
			{
				// weapon_mastery is a leaf table (nothing references it via FK), so rebuilding it with
				// foreign_keys=ON stays fully atomic inside BEGIN IMMEDIATE and enforces every FK + CHECK.
				static const TCHAR* RebuildStatements[] = {
					TEXT("CREATE TABLE weapon_mastery_v2 (")
					TEXT("character_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
					TEXT("weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow', 'maul', 'pulse', 'mender')), ")
					TEXT("level INTEGER NOT NULL DEFAULT 1 CHECK (level >= 1 AND level <= 20), ")
					TEXT("xp INTEGER NOT NULL DEFAULT 0 CHECK (xp >= 0), ")
					TEXT("PRIMARY KEY (character_id, weapon_type)")
					TEXT(");"),

					TEXT("INSERT INTO weapon_mastery_v2 (character_id, weapon_type, level, xp) ")
					TEXT("SELECT character_id, weapon_type, level, xp FROM weapon_mastery;"),

					TEXT("DROP TABLE weapon_mastery;"),

					TEXT("ALTER TABLE weapon_mastery_v2 RENAME TO weapon_mastery;"),
				};
				for (const TCHAR* Sql : RebuildStatements)
				{
					if (!ExecNoRows(Db, Sql, OutErr))
					{
						return false;
					}
				}
			}

			// Backfill the three new Part 8 mastery tracks at level 1, xp 0 without synthesizing any new items.
			static const TCHAR* NewMasteryKeys[] = { TEXT("maul"), TEXT("pulse"), TEXT("mender") };
			for (const TCHAR* Key : NewMasteryKeys)
			{
				FCalSqlStatement BackfillStmt = Db.PrepareStatement(
					TEXT("INSERT OR IGNORE INTO weapon_mastery (character_id, weapon_type, level, xp) ")
					TEXT("SELECT id, ?1, 1, 0 FROM characters;"));
				if (!BackfillStmt.IsValid() ||
					!BackfillStmt.SetBindingValueByIndex(1, Key) ||
					!StepDone(Db, BackfillStmt, OutErr))
				{
					return false;
				}
			}

			// Verify every character has all five tracks inside the transaction before committing.
			int64 CharCount = 0;
			int64 MasteryCount = 0;
			int64 IncompleteChars = 0;
			if (!QueryPragmaInt(Db, TEXT("SELECT COUNT(*) FROM characters;"), CharCount, OutErr) ||
				!QueryPragmaInt(Db, TEXT("SELECT COUNT(*) FROM weapon_mastery;"), MasteryCount, OutErr) ||
				!QueryPragmaInt(
					Db,
					TEXT("SELECT COUNT(*) FROM characters c ")
					TEXT("WHERE (SELECT COUNT(*) FROM weapon_mastery m ")
					TEXT("WHERE m.character_id = c.id ")
					TEXT("AND m.weapon_type IN ('spear', 'bow', 'maul', 'pulse', 'mender')) != 5;"),
					IncompleteChars,
					OutErr))
			{
				return false;
			}
			if (IncompleteChars != 0 || MasteryCount != CharCount * CalyxRoster::WeaponCount)
			{
				OutErr.Message = TEXT("Post-migration weapon_mastery row consistency check failed");
				return false;
			}
		}

		// Version 4 makes room for a fourth quality. Uncommon sits above Common, so older Rare and Epic pieces move up one.
		// Nothing refers to items by foreign key, so the table can be rebuilt inside this transaction.
		static const TCHAR* ItemStatements[] = {
			TEXT("CREATE TABLE items_v4 (")
			TEXT("uid TEXT PRIMARY KEY CHECK (length(uid) > 0), ")
			TEXT("owner_type TEXT NOT NULL CHECK (owner_type IN ('inventory', 'equipped', 'guild_vault')), ")
			TEXT("owner_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, ")
			TEXT("template_id INTEGER NOT NULL CHECK (template_id > 0), ")
			TEXT("rarity INTEGER NOT NULL DEFAULT 0 CHECK (rarity >= 0 AND rarity <= 3), ")
			TEXT("quantity INTEGER NOT NULL DEFAULT 1 CHECK (quantity >= 1), ")
			TEXT("coils_json TEXT NOT NULL DEFAULT '[]', ")
			TEXT("roll TEXT NOT NULL DEFAULT '', ") // Empty for a plain piece, otherwise SerializeRoll.
			TEXT("equipped_slot INTEGER NOT NULL DEFAULT 0 CHECK (equipped_slot >= 0 AND equipped_slot <= 7), ")
			TEXT("slot_index INTEGER NOT NULL DEFAULT 0 CHECK (slot_index >= 0), ")
			TEXT("CHECK ((owner_type = 'equipped' AND equipped_slot > 0) OR (owner_type != 'equipped' AND equipped_slot = 0))")
			TEXT(");"),

			TEXT("INSERT INTO items_v4 (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) ")
			TEXT("SELECT uid, owner_type, owner_id, template_id, CASE WHEN rarity > 0 THEN rarity + 1 ELSE 0 END, ")
			TEXT("quantity, coils_json, equipped_slot, slot_index FROM items;"),

			TEXT("DROP TABLE items;"),

			TEXT("ALTER TABLE items_v4 RENAME TO items;"),
		};
		// Only ever once: doing it to a version 4 save would forget every roll and raise every quality again.
		if (UserVersion < RollSchemaVersion)
		{
			for (const TCHAR* Sql : ItemStatements)
			{
				if (!ExecNoRows(Db, Sql, OutErr))
				{
					return false;
				}
			}
		}

		// Preserve / verify all required indexes remain present.
		for (const TCHAR* IdxSql : IndexStatements)
		{
			if (!ExecNoRows(Db, IdxSql, OutErr))
			{
				return false;
			}
		}

		// Every existing character starts with an empty journal. Nothing else in the save changes.
		if (UserVersion < JournalSchemaVersion)
		{
			for (const TCHAR* Sql : JournalStatements)
			{
				if (!ExecNoRows(Db, Sql, OutErr))
				{
					return false;
				}
			}
		}
		if (UserVersion < TownSchemaVersion)
		{
			for (const TCHAR* Sql : TownStatements)
			{
				if (!ExecNoRows(Db, Sql, OutErr))
				{
					return false;
				}
			}
		}
		// Nobody has a part or an open choice yet, so nothing else in the save changes.
		if (UserVersion < PartSchemaVersion)
		{
			if (!ExecNoRows(Db, TEXT("ALTER TABLE items ADD COLUMN pending TEXT NOT NULL DEFAULT '';"), OutErr))
			{
				return false;
			}
			for (const TCHAR* Sql : PartStatements)
			{
				if (!ExecNoRows(Db, Sql, OutErr))
				{
					return false;
				}
			}
		}
		// Version 7. Only ever once, like version 4: a second time would read the new totals on the old table.
		if (!RescaleExperience(Db, OutErr))
		{
			return false;
		}
		if (!VerifyRequiredTablesExist(Db, OutErr, ProfileSchemaVersion) ||
			!VerifyRequiredIndexesExist(Db, OutErr) ||
			!CheckForeignKeysClean(Db, OutErr) ||
			!ExecNoRows(Db, SetSchemaVersionSql, OutErr))
		{
			return false;
		}
	}
	else
	{
		if (!VerifyRequiredTablesExist(Db, OutErr, ProfileSchemaVersion))
		{
			return false;
		}
		for (const TCHAR* Sql : SchemaStatements)
		{
			if (!ExecNoRows(Db, Sql, OutErr))
			{
				return false;
			}
		}
		if (!VerifyRequiredIndexesExist(Db, OutErr) ||
			!CheckForeignKeysClean(Db, OutErr))
		{
			return false;
		}
	}

	// On server boot / store open, revoke any lingering unrevoked sessions left by a previous process.
	{
		const FString NowUtc = FDateTime::UtcNow().ToIso8601();
		FCalSqlStatement RevokeStmt = Db.PrepareStatement(
			TEXT("UPDATE sessions SET revoked_at = ?1 WHERE revoked_at IS NULL;"));
		if (!RevokeStmt.IsValid() || !RevokeStmt.SetBindingValueByIndex(1, NowUtc) || !StepDone(Db, RevokeStmt, OutErr))
		{
			return false;
		}
	}

	return Tx.Commit(OutErr);
}

enum class ELookupStatus : uint8
{
	Found,
	Missing,
	Error,
};

ELookupStatus CheckActiveSession(
	FCalSqlDatabase& Db,
	const FString& AccountId,
	const FString& TokenDigest,
	const FString& NowUtc,
	FDbError& OutErr)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("SELECT 1 FROM sessions WHERE account_id = ?1 AND token_digest = ?2 AND revoked_at IS NULL AND expires_at > ?3;"));
	if (!Stmt.IsValid() ||
		!Stmt.SetBindingValueByIndex(1, AccountId) ||
		!Stmt.SetBindingValueByIndex(2, TokenDigest) ||
		!Stmt.SetBindingValueByIndex(3, NowUtc))
	{
		OutErr.Message = TEXT("Failed to prepare session verification query");
		return ELookupStatus::Error;
	}

	const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
	Stmt.Reset();
	if (Step == EStepStatus::Row)
	{
		return ELookupStatus::Found;
	}
	if (Step == EStepStatus::Done)
	{
		return ELookupStatus::Missing;
	}
	return ELookupStatus::Error;
}

bool RenewActiveSession(
	FCalSqlDatabase& Db,
	const FString& AccountId,
	const FString& TokenDigest,
	const FString& NowUtc,
	const FString& NewExpiresUtc,
	FDbError& OutErr)
{
	// Monotonically extend expires_at for an active, unrevoked, non-expired session so long
	// sessions with ongoing activity are never accidentally reclaimed.
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("UPDATE sessions SET expires_at = CASE WHEN expires_at < ?1 THEN ?1 ELSE expires_at END ")
		TEXT("WHERE account_id = ?2 AND token_digest = ?3 AND revoked_at IS NULL AND expires_at > ?4;"));
	const bool bBound =
		Stmt.IsValid() &&
		Stmt.SetBindingValueByIndex(1, NewExpiresUtc) &&
		Stmt.SetBindingValueByIndex(2, AccountId) &&
		Stmt.SetBindingValueByIndex(3, TokenDigest) &&
		Stmt.SetBindingValueByIndex(4, NowUtc);
	if (!bBound)
	{
		OutErr.Message = TEXT("Failed to prepare session renewal");
		return false;
	}
	return StepDone(Db, Stmt, OutErr);
}

bool ExpireStaleSessionsForAccount(
	FCalSqlDatabase& Db,
	const FString& AccountId,
	const FString& NowUtc,
	FDbError& OutErr)
{
	// Transactionally revoke any abandoned unrevoked sessions for this slot whose expires_at has elapsed.
	// Never touches live sessions (expires_at > NowUtc).
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("UPDATE sessions SET revoked_at = ?1 ")
		TEXT("WHERE account_id = ?2 AND revoked_at IS NULL AND expires_at <= ?1;"));
	const bool bBound =
		Stmt.IsValid() &&
		Stmt.SetBindingValueByIndex(1, NowUtc) &&
		Stmt.SetBindingValueByIndex(2, AccountId);
	if (!bBound)
	{
		OutErr.Message = TEXT("Failed to prepare stale session expiry");
		return false;
	}
	return StepDone(Db, Stmt, OutErr);
}

bool LoadJournal(FCalSqlDatabase& Db, const FString& CharacterId, FCalJournal& OutJournal, FDbError& OutErr)
{
	OutJournal = FCalJournal{};
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT pinned, discovered FROM journals WHERE character_id = ?1;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId))
		{
			OutErr.Message = TEXT("Failed to prepare journal query");
			return false;
		}
		const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
		int64 Discovered = 0;
		const bool bRead = Step == EStepStatus::Row &&
			Stmt.GetColumnValueByIndex(0, OutJournal.Pinned) &&
			Stmt.GetColumnValueByIndex(1, Discovered) &&
			Discovered >= 0 && Discovered <= static_cast<int64>(TNumericLimits<uint32>::Max());
		Stmt.Reset();
		if (!bRead)
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("Missing or corrupted journal");
			}
			return false;
		}
		OutJournal.Discovered = static_cast<uint32>(Discovered);
	}

	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("SELECT job_id, state, run, completions, counts_json FROM journal_jobs WHERE character_id = ?1 ORDER BY slot_index ASC;"));
	if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId))
	{
		OutErr.Message = TEXT("Failed to prepare journal jobs query");
		return false;
	}
	for (;;)
	{
		const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
		if (Step != EStepStatus::Row)
		{
			Stmt.Reset();
			return Step == EStepStatus::Done;
		}
		FCalJobRun Job;
		int32 StateInt = 0;
		FString CountsJson;
		if (!Stmt.GetColumnValueByIndex(0, Job.Id) ||
			!Stmt.GetColumnValueByIndex(1, StateInt) ||
			!Stmt.GetColumnValueByIndex(2, Job.Run) ||
			!Stmt.GetColumnValueByIndex(3, Job.Completions) ||
			!Stmt.GetColumnValueByIndex(4, CountsJson) ||
			StateInt < 0 || StateInt > static_cast<int32>(ECalJobState::Completed) ||
			!ParseIntListJson(CountsJson, Job.Counts))
		{
			Stmt.Reset();
			OutErr.Message = TEXT("Corrupted journal job");
			return false;
		}
		Job.State = static_cast<ECalJobState>(StateInt);
		OutJournal.Jobs.Add(MoveTemp(Job));
	}
}

bool SaveJournal(FCalSqlDatabase& Db, const FString& CharacterId, const FCalJournal& Journal, FDbError& OutErr)
{
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO journals (character_id, pinned, discovered) VALUES (?1, ?2, ?3) ")
			TEXT("ON CONFLICT(character_id) DO UPDATE SET pinned = excluded.pinned, discovered = excluded.discovered;"));
		if (!Stmt.IsValid() ||
			!Stmt.SetBindingValueByIndex(1, CharacterId) ||
			!Stmt.SetBindingValueByIndex(2, Journal.Pinned) ||
			!Stmt.SetBindingValueByIndex(3, static_cast<int64>(Journal.Discovered)))
		{
			OutErr.Message = TEXT("Failed to prepare journal save");
			return false;
		}
		if (!StepDone(Db, Stmt, OutErr))
		{
			return false;
		}
	}
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(TEXT("DELETE FROM journal_jobs WHERE character_id = ?1;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId))
		{
			OutErr.Message = TEXT("Failed to prepare journal jobs replacement");
			return false;
		}
		if (!StepDone(Db, Stmt, OutErr))
		{
			return false;
		}
	}
	for (int32 i = 0; i < Journal.Jobs.Num(); ++i)
	{
		const FCalJobRun& Job = Journal.Jobs[i];
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO journal_jobs (character_id, job_id, slot_index, state, run, completions, counts_json) ")
			TEXT("VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"));
		if (!Stmt.IsValid() ||
			!Stmt.SetBindingValueByIndex(1, CharacterId) ||
			!Stmt.SetBindingValueByIndex(2, Job.Id) ||
			!Stmt.SetBindingValueByIndex(3, i) ||
			!Stmt.SetBindingValueByIndex(4, static_cast<int32>(Job.State)) ||
			!Stmt.SetBindingValueByIndex(5, Job.Run) ||
			!Stmt.SetBindingValueByIndex(6, Job.Completions) ||
			!Stmt.SetBindingValueByIndex(7, SerializeCountsJson(Job.Counts)))
		{
			OutErr.Message = TEXT("Failed to prepare journal job save");
			return false;
		}
		if (!StepDone(Db, Stmt, OutErr))
		{
			return false;
		}
	}
	return true;
}

// Adds Bits to the world's repaired relays, then reads the full mask. Zero only reads. Call inside a transaction.
bool AddWorldRelays(FCalSqlDatabase& Db, uint32 Bits, const FString& NowUtc, uint32& OutRelays, FDbError& OutErr)
{
	if (Bits != 0)
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("UPDATE world_state SET relays = relays | ?1, updated_utc = ?2 WHERE id = 1 AND (relays | ?1) != relays;"));
		if (!Stmt.IsValid() ||
			!Stmt.SetBindingValueByIndex(1, static_cast<int64>(Bits)) ||
			!Stmt.SetBindingValueByIndex(2, NowUtc))
		{
			OutErr.Message = TEXT("Failed to prepare world relay update");
			return false;
		}
		if (!StepDone(Db, Stmt, OutErr))
		{
			return false;
		}
	}

	FCalSqlStatement Stmt = Db.PrepareStatement(TEXT("SELECT relays FROM world_state WHERE id = 1;"));
	const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
	int64 Relays = 0;
	const bool bRead = Step == EStepStatus::Row && Stmt.GetColumnValueByIndex(0, Relays) &&
		Relays >= 0 && Relays <= static_cast<int64>(TNumericLimits<uint32>::Max());
	Stmt.Reset();
	if (!bRead)
	{
		if (OutErr.Message.IsEmpty())
		{
			OutErr.Message = TEXT("Missing or corrupted world state");
		}
		return false;
	}
	OutRelays = static_cast<uint32>(Relays);
	return true;
}

// Everything the town has been given, and by whom. Call inside a transaction.
bool LoadTown(FCalSqlDatabase& Db, FCalTown& OutTown, FDbError& OutErr)
{
	OutTown = FCalTown();
	auto ReadSum = [](FCalSqlStatement& Stmt, int32 First, FCalTownSum& Out)
	{
		for (int32 I = 0; I < CalTownSupplies; ++I)
		{
			int64 Value = -1;
			if (!Stmt.GetColumnValueByIndex(First + I, Value) || Value < 0 || Value > MAX_int32) return false;
			Out.Of(ECalTownSupply(I)) = static_cast<int32>(Value);
		}
		return true;
	};

	bool bRead = true;
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT project_id, completed_utc != '', shards, salvage, sunleaf FROM town_projects ORDER BY project_id;"));
		EStepStatus Step;
		while ((Step = StepStatement(Db, Stmt, OutErr)) == EStepStatus::Row)
		{
			int64 Id = 0, Done = 0;
			FCalTownWorks& Works = OutTown.Works.AddDefaulted_GetRef();
			bRead = bRead && Stmt.GetColumnValueByIndex(0, Id) && Id >= 1 && Id <= MAX_int32 && Stmt.GetColumnValueByIndex(1, Done) && ReadSum(Stmt, 2, Works.Given);
			Works.Project = static_cast<int32>(Id);
			Works.bDone = Done != 0;
		}
		Stmt.Reset();
		if (Step != EStepStatus::Done) return false;
	}
	{
		// A renamed Seeker is listed under the name they use now.
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT g.project_id, COALESCE(c.name, g.name), g.shards, g.salvage, g.sunleaf FROM town_gifts g ")
			TEXT("LEFT JOIN characters c ON c.id = g.character_id ORDER BY g.project_id, g.first_utc, g.character_id;"));
		EStepStatus Step;
		while ((Step = StepStatement(Db, Stmt, OutErr)) == EStepStatus::Row)
		{
			int64 Id = 0;
			FCalTownGiver Giver;
			bRead = bRead && Stmt.GetColumnValueByIndex(0, Id) && Stmt.GetColumnValueByIndex(1, Giver.Name) && ReadSum(Stmt, 2, Giver.Given);
			FCalTownWorks* Works = OutTown.Works.FindByPredicate([Id](const FCalTownWorks& It) { return It.Project == Id; });
			bRead = bRead && Works;
			if (Works) Works->Givers.Add(MoveTemp(Giver));
		}
		Stmt.Reset();
		if (Step != EStepStatus::Done) return false;
	}
	if (!bRead)
	{
		OutErr.Message = TEXT("Corrupted town project");
		return false;
	}
	OutTown.bKnown = true;
	return true;
}

enum class EGiftStatus : uint8 { Taken, Refused, Error };

// Puts one gift on the town's tally and closes the bill if that was the last of it. Refuses anything beyond what is still needed.
// Writes only when it returns Taken. Call inside the transaction that takes the payment from the giver.
EGiftStatus AddTownGift(FCalSqlDatabase& Db, const FString& CharacterId, const FString& Name, const FCalTownGift& Gift,
	const FString& NowUtc, FCalTown& OutTown, FDbError& OutErr)
{
	const FCalTownProject* Project = CalyxTown::Find(Gift.Project);
	if (!Project || !LoadTown(Db, OutTown, OutErr))
	{
		if (OutErr.Message.IsEmpty()) OutErr.Message = TEXT("Unknown town project");
		return EGiftStatus::Error;
	}
	const FCalTownSum Left = CalyxTown::Left(OutTown, Gift.Project);
	bool bLast = true;
	for (int32 I = 0; I < CalTownSupplies; ++I)
	{
		const ECalTownSupply Supply = ECalTownSupply(I);
		if (Gift.Sum.Of(Supply) > Left.Of(Supply)) return EGiftStatus::Refused;
		bLast &= Gift.Sum.Of(Supply) == Left.Of(Supply);
	}

	FCalSqlStatement Tally = Db.PrepareStatement(
		TEXT("INSERT INTO town_projects (project_id, shards, salvage, sunleaf, completed_utc, updated_utc) VALUES (?1, ?2, ?3, ?4, ?5, ?6) ")
		TEXT("ON CONFLICT(project_id) DO UPDATE SET shards = shards + excluded.shards, salvage = salvage + excluded.salvage, ")
		TEXT("sunleaf = sunleaf + excluded.sunleaf, completed_utc = excluded.completed_utc, updated_utc = excluded.updated_utc ")
		TEXT("WHERE completed_utc = '';"));
	FCalSqlStatement Line = Db.PrepareStatement(
		TEXT("INSERT INTO town_gifts (project_id, character_id, name, shards, salvage, sunleaf, first_utc) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7) ")
		TEXT("ON CONFLICT(project_id, character_id) DO UPDATE SET name = excluded.name, shards = shards + excluded.shards, ")
		TEXT("salvage = salvage + excluded.salvage, sunleaf = sunleaf + excluded.sunleaf;"));
	if (!Tally.IsValid() ||
		!Tally.SetBindingValueByIndex(1, Gift.Project) ||
		!Tally.SetBindingValueByIndex(2, Gift.Sum.Shards) ||
		!Tally.SetBindingValueByIndex(3, Gift.Sum.Salvage) ||
		!Tally.SetBindingValueByIndex(4, Gift.Sum.Sunleaf) ||
		!Tally.SetBindingValueByIndex(5, bLast ? NowUtc : FString()) ||
		!Tally.SetBindingValueByIndex(6, NowUtc) ||
		!Line.IsValid() ||
		!Line.SetBindingValueByIndex(1, Gift.Project) ||
		!Line.SetBindingValueByIndex(2, CharacterId) ||
		!Line.SetBindingValueByIndex(3, Name) ||
		!Line.SetBindingValueByIndex(4, Gift.Sum.Shards) ||
		!Line.SetBindingValueByIndex(5, Gift.Sum.Salvage) ||
		!Line.SetBindingValueByIndex(6, Gift.Sum.Sunleaf) ||
		!Line.SetBindingValueByIndex(7, NowUtc))
	{
		OutErr.Message = TEXT("Failed to prepare town gift");
		return EGiftStatus::Error;
	}
	return StepDone(Db, Tally, OutErr) && StepDone(Db, Line, OutErr) && LoadTown(Db, OutTown, OutErr) ? EGiftStatus::Taken : EGiftStatus::Error;
}

// True if this character has a receipt whose key is at least From and below To.
bool HasReceipt(FCalSqlDatabase& Db, const FString& CharacterId, const FString& From, const FString& To, bool& bOutFound, FDbError& OutErr)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("SELECT 1 FROM grant_receipts WHERE character_id = ?1 AND grant_key >= ?2 AND grant_key < ?3 LIMIT 1;"));
	if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId) ||
		!Stmt.SetBindingValueByIndex(2, From) || !Stmt.SetBindingValueByIndex(3, To))
	{
		OutErr.Message = TEXT("Failed to prepare receipt query");
		return false;
	}
	const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
	Stmt.Reset();
	bOutFound = Step == EStepStatus::Row;
	return bOutFound || Step == EStepStatus::Done;
}

// Receipts named "signature:<item>" record which signature pieces were ever given. Every first award writes one, so a
// character with awards and no such receipt is older than they are. What that character owns now counts as received.
bool LoadSignatures(FCalSqlDatabase& Db, const FString& CharacterId, FCalProgress& State, FDbError& OutErr)
{
	State.Signatures = 0;
	uint32 Owned = 0;
	for (const FCalItemRow& Row : State.Items)
	{
		Owned |= CalyxGear::SignatureBit(Row.Kind) & CalyxGear::AllSignatures;
	}
	for (int32 Kind = 1; Kind < static_cast<int32>(ECalItem::Count); ++Kind)
	{
		const uint32 Bit = CalyxGear::SignatureBit(static_cast<ECalItem>(Kind));
		if ((CalyxGear::AllSignatures & Bit) == 0u)
		{
			continue;
		}
		const FString Key = SignatureKey(Kind);
		bool bFound = false;
		if (!HasReceipt(Db, CharacterId, Key, Key + TEXT(" "), bFound, OutErr))
		{
			return false;
		}
		State.Signatures |= bFound ? Bit : 0u;
	}
	if (State.Signatures != 0u || Owned == 0u)
	{
		return true;
	}
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("SELECT 1 FROM grant_receipts WHERE character_id = ?1 AND action = 'award' LIMIT 1;"));
	if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId))
	{
		OutErr.Message = TEXT("Failed to prepare award history query");
		return false;
	}
	const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
	Stmt.Reset();
	State.Signatures = Step == EStepStatus::Row ? Owned : 0u;
	return Step == EStepStatus::Row || Step == EStepStatus::Done;
}

// A purchase stays on its receipt after the piece is scrapped. Only the current shelf matters.
bool LoadBought(FCalSqlDatabase& Db, const FString& CharacterId, FCalProgress& State, FDbError& OutErr)
{
	State.Bought.Reset();
	for (const CalyxGear::FShelfItem& Item : CalyxGear::Shelf(State))
	{
		const FString Key = TEXT("buy:") + Item.Row.Id.ToString(EGuidFormats::DigitsWithHyphensLower);
		bool bFound = false;
		if (!HasReceipt(Db, CharacterId, Key + TEXT(":"), Key + TEXT(";"), bFound, OutErr)) // ';' follows ':'.
		{
			return false;
		}
		if (bFound)
		{
			State.Bought.Add(Item.Row.Id);
		}
	}
	return true;
}

bool SaveSignatures(FCalSqlDatabase& Db, const FString& CharacterId, const FCalProgress& State, const FString& NowUtc, FDbError& OutErr)
{
	for (int32 Kind = 1; Kind < static_cast<int32>(ECalItem::Count); ++Kind)
	{
		if ((State.Signatures & CalyxGear::SignatureBit(static_cast<ECalItem>(Kind))) == 0u)
		{
			continue;
		}
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) ")
			TEXT("VALUES (?1, ?2, 'signature', ?3, ?4) ON CONFLICT(character_id, grant_key) DO NOTHING;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId) ||
			!Stmt.SetBindingValueByIndex(2, SignatureKey(Kind)) ||
			!Stmt.SetBindingValueByIndex(3, State.Revision) ||
			!Stmt.SetBindingValueByIndex(4, NowUtc) ||
			!StepDone(Db, Stmt, OutErr))
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("Failed to save signature receipts");
			}
			return false;
		}
	}
	return true;
}

ELookupStatus LoadCharacterForAccount(
	FCalSqlDatabase& Db,
	const FString& AccountId,
	FString& OutCharacterId,
	FCalProgress& OutState,
	FCalCheckpoint& OutCheckpoint,
	FDbError& OutErr)
{
	OutCharacterId.Reset();
	OutState = FCalProgress{};
	OutCheckpoint = FCalCheckpoint{};

	FString StoredNameKey;
	int32 AppearanceVersion = 0;
	FString AppearanceJson;
	int32 CharLevel = 0;
	FString PrimaryWeaponUid;
	FString SecondaryWeaponUid;
	FString ArmorSlotsJson;
	int32 ActiveWeaponInt = 0;

	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT id, name, name_key, appearance_version, appearance_json, level, xp, shards, salvage, revision, ")
			TEXT("hp, stamina, active_weapon, safe_pos_x, safe_pos_y, safe_pos_z, checkpoint_revision, ")
			TEXT("primary_weapon_uid, secondary_weapon_uid, armor_slots_json ")
			TEXT("FROM characters WHERE account_id = ?1;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, AccountId))
		{
			OutErr.Message = TEXT("Failed to prepare character load query");
			return ELookupStatus::Error;
		}

		const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
		if (Step == EStepStatus::Done)
		{
			Stmt.Reset();
			return ELookupStatus::Missing;
		}
		if (Step != EStepStatus::Row)
		{
			Stmt.Reset();
			return ELookupStatus::Error;
		}

		double PosX = 0.0, PosY = 0.0, PosZ = 0.0;
		const bool bReadOk =
			Stmt.GetColumnValueByIndex(0, OutCharacterId) &&
			Stmt.GetColumnValueByIndex(1, OutState.Name) &&
			Stmt.GetColumnValueByIndex(2, StoredNameKey) &&
			Stmt.GetColumnValueByIndex(3, AppearanceVersion) &&
			Stmt.GetColumnValueByIndex(4, AppearanceJson) &&
			Stmt.GetColumnValueByIndex(5, CharLevel) &&
			Stmt.GetColumnValueByIndex(6, OutState.XP) &&
			Stmt.GetColumnValueByIndex(7, OutState.Shards) &&
			Stmt.GetColumnValueByIndex(8, OutState.Salvage) &&
			Stmt.GetColumnValueByIndex(9, OutState.Revision) &&
			Stmt.GetColumnValueByIndex(10, OutCheckpoint.Hp) &&
			Stmt.GetColumnValueByIndex(11, OutCheckpoint.Stamina) &&
			Stmt.GetColumnValueByIndex(12, ActiveWeaponInt) &&
			Stmt.GetColumnValueByIndex(13, PosX) &&
			Stmt.GetColumnValueByIndex(14, PosY) &&
			Stmt.GetColumnValueByIndex(15, PosZ) &&
			Stmt.GetColumnValueByIndex(16, OutCheckpoint.Sequence) &&
			Stmt.GetColumnValueByIndex(17, PrimaryWeaponUid) &&
			Stmt.GetColumnValueByIndex(18, SecondaryWeaponUid) &&
			Stmt.GetColumnValueByIndex(19, ArmorSlotsJson);
		Stmt.Reset();

		FGuid PrimaryGuid;
		FGuid SecondaryGuid;
		if (!bReadOk ||
			OutCharacterId.IsEmpty() ||
			AppearanceVersion != AppearanceSchemaVersion ||
			CharLevel < 1 || CharLevel > CalyxGear::MaxLevel ||
			(ActiveWeaponInt != 0 && ActiveWeaponInt != 1) ||
			!ParseCanonicalLowerGuid(PrimaryWeaponUid, PrimaryGuid) ||
			!ParseCanonicalLowerGuid(SecondaryWeaponUid, SecondaryGuid) ||
			PrimaryGuid == SecondaryGuid)
		{
			OutErr.Message = TEXT("Corrupted character row or stored weapon identities");
			return ELookupStatus::Error;
		}
		OutCheckpoint.At = FVector(PosX, PosY, PosZ);
		OutCheckpoint.bSecondary = (ActiveWeaponInt != 0);
	}

	if (!ParseLookJson(AppearanceJson, OutState.Look))
	{
		OutErr.Message = TEXT("Corrupted appearance JSON");
		return ELookupStatus::Error;
	}

	// Load and strictly verify all five canonical weapon_mastery identities.
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT weapon_type, level, xp FROM weapon_mastery WHERE character_id = ?1;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, OutCharacterId))
		{
			OutErr.Message = TEXT("Failed to prepare mastery query");
			return ELookupStatus::Error;
		}

		uint32 SeenMask = 0;
		for (;;)
		{
			const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
			if (Step == EStepStatus::Done)
			{
				break;
			}
			if (Step != EStepStatus::Row)
			{
				Stmt.Reset();
				return ELookupStatus::Error;
			}

			FString WeaponType;
			int32 MasteryLevel = 0;
			int32 WeaponXp = 0;
			if (!Stmt.GetColumnValueByIndex(0, WeaponType) ||
				!Stmt.GetColumnValueByIndex(1, MasteryLevel) ||
				!Stmt.GetColumnValueByIndex(2, WeaponXp) ||
				MasteryLevel < 1 || MasteryLevel > CalyxGear::MaxLevel ||
				WeaponXp < 0)
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Corrupted weapon_mastery row");
				return ELookupStatus::Error;
			}

			const int32 BindingIndex = FindMasteryBindingByKey(WeaponType);
			if (BindingIndex == INDEX_NONE)
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Unrecognized weapon_mastery weapon_type identity");
				return ELookupStatus::Error;
			}
			const uint32 Bit = 1u << static_cast<uint32>(BindingIndex);
			if ((SeenMask & Bit) != 0)
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Duplicate weapon_mastery track");
				return ELookupStatus::Error;
			}
			SeenMask |= Bit;
			OutState.*(WeaponMasteryBindings[BindingIndex].XpMember) = WeaponXp;
		}
		Stmt.Reset();

		constexpr uint32 ExpectedMask = (1u << static_cast<uint32>(CalyxRoster::WeaponCount)) - 1u;
		if (SeenMask != ExpectedMask)
		{
			OutErr.Message = TEXT("Missing required weapon_mastery rows");
			return ELookupStatus::Error;
		}
	}

	// Load professions. A missing row means no XP yet, and keys this build does not know are left alone.
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT level, xp FROM professions WHERE character_id = ?1 AND profession_type = ?2;"));
		if (!Stmt.IsValid())
		{
			OutErr.Message = TEXT("Failed to prepare professions query");
			return ELookupStatus::Error;
		}
		for (const FProfessionBinding& Binding : ProfessionBindings)
		{
			OutState.*(Binding.XpMember) = 0;
			if (!Stmt.SetBindingValueByIndex(1, OutCharacterId) || !Stmt.SetBindingValueByIndex(2, Binding.DbKey))
			{
				OutErr.Message = TEXT("Failed to bind professions query");
				return ELookupStatus::Error;
			}
			const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
			if (Step == EStepStatus::Row)
			{
				int32 StoredLevel = 0;
				int32 StoredXp = 0;
				if (!Stmt.GetColumnValueByIndex(0, StoredLevel) ||
					!Stmt.GetColumnValueByIndex(1, StoredXp) ||
					StoredLevel < 1 || StoredLevel > CalyxGear::MaxLevel ||
					StoredXp < 0)
				{
					Stmt.Reset();
					OutErr.Message = TEXT("Corrupted professions row");
					return ELookupStatus::Error;
				}
				OutState.*(Binding.XpMember) = StoredXp;
			}
			Stmt.Reset();
			if (Step != EStepStatus::Row && Step != EStepStatus::Done)
			{
				return ELookupStatus::Error;
			}
		}
	}

	// Machine parts. Kinds this build does not know are left alone, here and when saving.
	for (const FCalForgePart& Part : CalyxCommission::Parts())
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT quantity FROM machine_parts WHERE character_id = ?1 AND part_id = ?2;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, OutCharacterId) || !Stmt.SetBindingValueByIndex(2, Part.Id))
		{
			OutErr.Message = TEXT("Failed to prepare machine parts query");
			return ELookupStatus::Error;
		}
		const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
		FCalPartCount Row;
		Row.Part = Part.Id;
		const bool bRead = Step == EStepStatus::Done || (Step == EStepStatus::Row && Stmt.GetColumnValueByIndex(0, Row.Count) && Row.Count >= 0);
		Stmt.Reset();
		if (!bRead)
		{
			if (OutErr.Message.IsEmpty())
			{
				OutErr.Message = TEXT("Corrupted machine parts row");
			}
			return ELookupStatus::Error;
		}
		if (Row.Count > 0)
		{
			OutState.Parts.Add(Row);
		}
	}

	// Load normalized item rows in deterministic slot_index order.
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("SELECT uid, owner_type, template_id, rarity, quantity, coils_json, equipped_slot, roll, pending ")
			TEXT("FROM items WHERE owner_id = ?1 ORDER BY slot_index ASC;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, OutCharacterId))
		{
			OutErr.Message = TEXT("Failed to prepare items query");
			return ELookupStatus::Error;
		}

		for (;;)
		{
			const EStepStatus Step = StepStatement(Db, Stmt, OutErr);
			if (Step == EStepStatus::Done)
			{
				break;
			}
			if (Step != EStepStatus::Row)
			{
				Stmt.Reset();
				return ELookupStatus::Error;
			}

			FString UidStr;
			FString OwnerType;
			int32 TemplateId = 0;
			int32 RarityInt = 0;
			int32 Quantity = 0;
			FString CoilsJson;
			FString RollText, PendingText;
			int32 EquippedSlotInt = 0;
			const bool bReadOk =
				Stmt.GetColumnValueByIndex(0, UidStr) &&
				Stmt.GetColumnValueByIndex(1, OwnerType) &&
				Stmt.GetColumnValueByIndex(2, TemplateId) &&
				Stmt.GetColumnValueByIndex(3, RarityInt) &&
				Stmt.GetColumnValueByIndex(4, Quantity) &&
				Stmt.GetColumnValueByIndex(5, CoilsJson) &&
				Stmt.GetColumnValueByIndex(6, EquippedSlotInt) &&
				Stmt.GetColumnValueByIndex(7, RollText) &&
				Stmt.GetColumnValueByIndex(8, PendingText);
			if (!bReadOk)
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Corrupted item row");
				return ELookupStatus::Error;
			}

			FCalItemRow Row;
			if (!ParseCanonicalLowerGuid(UidStr, Row.Id))
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Corrupted or non-canonical item Guid");
				return ELookupStatus::Error;
			}
			if (TemplateId <= static_cast<int32>(ECalItem::None) || TemplateId >= static_cast<int32>(ECalItem::Count) ||
				RarityInt < 0 || RarityInt > static_cast<int32>(ECalRarity::Epic) ||
				EquippedSlotInt < static_cast<int32>(ECalSlot::None) || EquippedSlotInt > static_cast<int32>(ECalSlot::Back))
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Corrupted item enum values");
				return ELookupStatus::Error;
			}

			Row.Kind = static_cast<ECalItem>(TemplateId);
			Row.Equipped = static_cast<ECalSlot>(EquippedSlotInt);
			Row.Quantity = Quantity;

			const bool bIsEquippedOwner = (OwnerType == TEXT("equipped"));
			const bool bIsInventoryOwner = (OwnerType == TEXT("inventory"));
			if ((!bIsEquippedOwner && !bIsInventoryOwner) ||
				(bIsEquippedOwner && Row.Equipped == ECalSlot::None) ||
				(bIsInventoryOwner && Row.Equipped != ECalSlot::None))
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Mismatched item owner_type and equipped_slot");
				return ELookupStatus::Error;
			}
			if (!ParseCoilsJson(CoilsJson, Row.Coils))
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Corrupted item coils JSON");
				return ELookupStatus::Error;
			}

			if (!ParseRoll(RollText, static_cast<ECalRarity>(RarityInt), Row) || !ParseAffixes(PendingText, Row.Pending))
			{
				Stmt.Reset();
				OutErr.Message = TEXT("Corrupted item roll");
				return ELookupStatus::Error;
			}

			OutState.Items.Add(MoveTemp(Row));
		}
		Stmt.Reset();
	}

	// Cross-check equipment snapshot stored on characters against normalized items rows.
	const FEquipmentSnapshot Rebuilt = BuildEquipmentSnapshot(OutState.Items);
	if (Rebuilt.PrimaryWeaponUid != PrimaryWeaponUid ||
		Rebuilt.SecondaryWeaponUid != SecondaryWeaponUid ||
		Rebuilt.ToArmorJson() != ArmorSlotsJson)
	{
		OutErr.Message = TEXT("Equipment consistency mismatch between characters and items");
		return ELookupStatus::Error;
	}

	if (!LoadJournal(Db, OutCharacterId, OutState.Journal, OutErr))
	{
		return ELookupStatus::Error;
	}

	FString ComputedNameKey;
	FString ValidationErr;
	FCalProgress Validated;
	if (!ValidateProgressState(OutState, false, Validated, ComputedNameKey, ValidationErr) ||
		!ValidateCheckpointValue(OutCheckpoint, ValidationErr))
	{
		OutErr.Message = FString::Printf(TEXT("Stored profile failed validation: %s"), *ValidationErr);
		return ELookupStatus::Error;
	}
	if (!StoredNameKey.Equals(ComputedNameKey, ESearchCase::CaseSensitive))
	{
		OutErr.Message = TEXT("Stored character name_key does not match normalized name");
		return ELookupStatus::Error;
	}
	OutState = MoveTemp(Validated);
	if (!LoadSignatures(Db, OutCharacterId, OutState, OutErr) || !LoadBought(Db, OutCharacterId, OutState, OutErr))
	{
		return ELookupStatus::Error;
	}
	return ELookupStatus::Found;
}

bool UpsertWeaponMastery(FCalSqlDatabase& Db, const FString& CharacterId, const TCHAR* WeaponType, int32 WeaponXp, FDbError& OutErr)
{
	const int32 MasteryLevel = FMath::Clamp(CalyxGear::Mastery(WeaponXp), 1, CalyxGear::MaxLevel);
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES (?1, ?2, ?3, ?4) ")
		TEXT("ON CONFLICT(character_id, weapon_type) DO UPDATE SET level = excluded.level, xp = excluded.xp;"));
	const bool bBound =
		Stmt.IsValid() &&
		Stmt.SetBindingValueByIndex(1, CharacterId) &&
		Stmt.SetBindingValueByIndex(2, WeaponType) &&
		Stmt.SetBindingValueByIndex(3, MasteryLevel) &&
		Stmt.SetBindingValueByIndex(4, WeaponXp);
	if (!bBound)
	{
		OutErr.Message = TEXT("Failed to bind weapon_mastery statement");
		return false;
	}
	return StepDone(Db, Stmt, OutErr);
}

bool UpsertAllWeaponMasteries(FCalSqlDatabase& Db, const FString& CharacterId, const FCalProgress& State, FDbError& OutErr)
{
	for (const FWeaponMasteryBinding& Binding : WeaponMasteryBindings)
	{
		if (!UpsertWeaponMastery(Db, CharacterId, Binding.DbKey, State.*(Binding.XpMember), OutErr))
		{
			return false;
		}
	}
	return true;
}

// Previous is null for a new character, which gets all four rows. Otherwise only tracks that changed are written,
// so an unrelated commit leaves an older save's rows, or their absence, exactly as they were.
bool SaveProfessions(
	FCalSqlDatabase& Db,
	const FString& CharacterId,
	const FCalProgress& State,
	const FCalProgress* Previous,
	FDbError& OutErr)
{
	for (const FProfessionBinding& Binding : ProfessionBindings)
	{
		const int32 Xp = State.*(Binding.XpMember);
		if (Previous && Previous->*(Binding.XpMember) == Xp)
		{
			continue;
		}
		const int32 SkillLevel = FMath::Clamp(CalyxGear::SkillLevel(Xp), 1, CalyxGear::MaxLevel);
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO professions (character_id, profession_type, level, xp) VALUES (?1, ?2, ?3, ?4) ")
			TEXT("ON CONFLICT(character_id, profession_type) DO UPDATE SET level = excluded.level, xp = excluded.xp;"));
		const bool bBound =
			Stmt.IsValid() &&
			Stmt.SetBindingValueByIndex(1, CharacterId) &&
			Stmt.SetBindingValueByIndex(2, Binding.DbKey) &&
			Stmt.SetBindingValueByIndex(3, SkillLevel) &&
			Stmt.SetBindingValueByIndex(4, Xp);
		if (!bBound)
		{
			OutErr.Message = TEXT("Failed to bind professions statement");
			return false;
		}
		if (!StepDone(Db, Stmt, OutErr))
		{
			return false;
		}
	}
	return true;
}

// Previous is null for a new character. Only counts that changed are written. Zero stays as a row, which is harmless.
bool SaveParts(FCalSqlDatabase& Db, const FString& CharacterId, const FCalProgress& State, const FCalProgress* Previous, FDbError& OutErr)
{
	for (const FCalForgePart& Part : CalyxCommission::Parts())
	{
		const int32 Now = CalyxCommission::Count(State, Part.Id);
		if (Now == (Previous ? CalyxCommission::Count(*Previous, Part.Id) : 0))
		{
			continue;
		}
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO machine_parts (character_id, part_id, quantity) VALUES (?1, ?2, ?3) ")
			TEXT("ON CONFLICT(character_id, part_id) DO UPDATE SET quantity = excluded.quantity;"));
		if (!Stmt.IsValid() || !Stmt.SetBindingValueByIndex(1, CharacterId) || !Stmt.SetBindingValueByIndex(2, Part.Id) ||
			!Stmt.SetBindingValueByIndex(3, Now))
		{
			OutErr.Message = TEXT("Failed to bind machine parts statement");
			return false;
		}
		if (!StepDone(Db, Stmt, OutErr))
		{
			return false;
		}
	}
	return true;
}

bool ReplaceCharacterItems(FCalSqlDatabase& Db, const FString& CharacterId, const TArray<FCalItemRow>& Items, FDbError& OutErr)
{
	{
		FCalSqlStatement DelStmt = Db.PrepareStatement(TEXT("DELETE FROM items WHERE owner_id = ?1;"));
		if (!DelStmt.IsValid() || !DelStmt.SetBindingValueByIndex(1, CharacterId) || !StepDone(Db, DelStmt, OutErr))
		{
			return false;
		}
	}

	for (int32 i = 0; i < Items.Num(); ++i)
	{
		const FCalItemRow& Row = Items[i];
		const FString Uid = Row.Id.ToString(EGuidFormats::DigitsWithHyphensLower);
		const TCHAR* OwnerType = (Row.Equipped != ECalSlot::None) ? TEXT("equipped") : TEXT("inventory");
		const FString CoilsJson = SerializeCoilsJson(Row.Coils);
		const FString RollText = SerializeRoll(Row), PendingText = SerializeAffixes(Row.Pending);

		FCalSqlStatement InsStmt = Db.PrepareStatement(
			TEXT("INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index, roll, pending) ")
			TEXT("VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11);"));
		const bool bBound =
			InsStmt.IsValid() &&
			InsStmt.SetBindingValueByIndex(1, Uid) &&
			InsStmt.SetBindingValueByIndex(2, OwnerType) &&
			InsStmt.SetBindingValueByIndex(3, CharacterId) &&
			InsStmt.SetBindingValueByIndex(4, static_cast<int32>(Row.Kind)) &&
			InsStmt.SetBindingValueByIndex(5, static_cast<int32>(CalyxGear::Quality(Row))) &&
			InsStmt.SetBindingValueByIndex(6, Row.Quantity) &&
			InsStmt.SetBindingValueByIndex(7, CoilsJson) &&
			InsStmt.SetBindingValueByIndex(8, static_cast<int32>(Row.Equipped)) &&
			InsStmt.SetBindingValueByIndex(9, i) &&
			InsStmt.SetBindingValueByIndex(10, RollText) &&
			InsStmt.SetBindingValueByIndex(11, PendingText);
		if (!bBound || !StepDone(Db, InsStmt, OutErr))
		{
			return false;
		}
	}

	return true;
}

bool AppendAuditLog(
	FCalSqlDatabase& Db,
	const FString& NowUtc,
	const FString& AccountId,
	const FString& CharacterId,
	const FString& Action,
	const FString& GrantKey,
	const FCalProgress& State,
	const FString& Summary,
	FDbError& OutErr)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(
		TEXT("INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count, summary) ")
		TEXT("VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11);"));
	const bool bBound =
		Stmt.IsValid() &&
		Stmt.SetBindingValueByIndex(1, NowUtc) &&
		Stmt.SetBindingValueByIndex(2, AccountId) &&
		Stmt.SetBindingValueByIndex(3, CharacterId) &&
		Stmt.SetBindingValueByIndex(4, Action) &&
		Stmt.SetBindingValueByIndex(5, GrantKey) &&
		Stmt.SetBindingValueByIndex(6, State.Revision) &&
		Stmt.SetBindingValueByIndex(7, State.XP) &&
		Stmt.SetBindingValueByIndex(8, State.Shards) &&
		Stmt.SetBindingValueByIndex(9, State.Salvage) &&
		Stmt.SetBindingValueByIndex(10, State.Items.Num()) &&
		Stmt.SetBindingValueByIndex(11, Summary);
	if (!bBound)
	{
		OutErr.Message = TEXT("Failed to bind audit_log statement");
		return false;
	}
	return StepDone(Db, Stmt, OutErr);
}

struct FWorkItem
{
	enum class EKind : uint8
	{
		Open,
		Create,
		Commit,
		Checkpoint,
		Close,
		Barrier,
	};

	EKind Kind = EKind::Open;
	int32 Slot = 0;
	FGuid Session;
	FCalProgress State;
	FCalCheckpoint CheckpointValue;
	FString Action;
	FString GrantKey;
	FString Source;
	FCalTownGift Gift;
	TArray<FCalGain> Gains;
	FCalSaveDone Done;
	FEvent* BarrierEvent = nullptr;
};

struct FCompletion
{
	FCalSaveDone Done;
	FCalSaveResult Result;
};

struct FSharedState
{
	FCriticalSection QueueMutex;
	TArray<FWorkItem> RequestQueue;
	int32 RequestReadIndex = 0;
	bool bAcceptingRequests = true;
	bool bStopWorker = false;
	FEvent* WakeEvent = nullptr;

	FCriticalSection CompletionMutex;
	TArray<FCompletion> CompletionQueue;
	int32 CompletionReadIndex = 0;
	bool bDrainScheduled = false;
	bool bCallbacksEnabled = true;

	~FSharedState()
	{
		if (WakeEvent)
		{
			FPlatformProcess::ReturnSynchEventToPool(WakeEvent);
			WakeEvent = nullptr;
		}
	}
};

void DrainCompletionsOnGameThread(const TSharedRef<FSharedState, ESPMode::ThreadSafe>& Shared)
{
	check(IsInGameThread());
	for (;;)
	{
		FCompletion Next;
		{
			FScopeLock Lock(&Shared->CompletionMutex);
			if (!Shared->bCallbacksEnabled || Shared->CompletionReadIndex >= Shared->CompletionQueue.Num())
			{
				Shared->CompletionQueue.Reset();
				Shared->CompletionReadIndex = 0;
				Shared->bDrainScheduled = false;
				return;
			}
			Next = MoveTemp(Shared->CompletionQueue[Shared->CompletionReadIndex++]);
		}

		if (Next.Done)
		{
			Next.Done(MoveTemp(Next.Result));
		}
	}
}

class FProfileStoreWorker final : public FRunnable
{
public:
	FProfileStoreWorker(FString InFileName, TSharedRef<FSharedState, ESPMode::ThreadSafe> InShared)
		: FileName(MoveTemp(InFileName))
		, Shared(MoveTemp(InShared))
	{
	}

	virtual uint32 Run() override
	{
		OpenDatabase();

		for (;;)
		{
			FWorkItem Item;
			bool bHaveItem = false;
			bool bShouldExit = false;

			{
				FScopeLock Lock(&Shared->QueueMutex);
				if (Shared->RequestReadIndex < Shared->RequestQueue.Num())
				{
					Item = MoveTemp(Shared->RequestQueue[Shared->RequestReadIndex++]);
					bHaveItem = true;
					if (Shared->RequestReadIndex >= Shared->RequestQueue.Num())
					{
						Shared->RequestQueue.Reset();
						Shared->RequestReadIndex = 0;
					}
					else if (Shared->RequestReadIndex >= 64)
					{
						Shared->RequestQueue.RemoveAt(0, Shared->RequestReadIndex, EAllowShrinking::No);
						Shared->RequestReadIndex = 0;
					}
				}
				else if (Shared->bStopWorker)
				{
					bShouldExit = true;
				}
			}

			if (!bHaveItem)
			{
				if (bShouldExit)
				{
					break;
				}
				Shared->WakeEvent->Wait();
				continue;
			}

			if (Item.Kind == FWorkItem::EKind::Barrier)
			{
				if (Item.BarrierEvent)
				{
					Item.BarrierEvent->Trigger();
				}
				continue;
			}

			FCalSaveResult Result = ProcessItem(Item);
			if (Item.Done)
			{
				PostCompletion(MoveTemp(Item.Done), MoveTemp(Result));
			}
		}

		CloseDatabase();
		Writer.Reset(); // Release ownership on the same worker that acquired it.
		return 0;
	}

private:
	void OpenDatabase()
	{
		const FString Trimmed = FileName.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || Trimmed != FileName)
		{
			StartupError = TEXT("Invalid profile database path");
			UE_LOG(LogCalyx, Warning, TEXT("FCalyxProfileStore rejected invalid database path."));
			return;
		}

		const bool bIsMemory = IsMemoryPath(FileName);
		bWriterBusy = false;
		StartupError.Reset();
		if (!bIsMemory)
		{
			// Boot clears sessions left by a previous process. Only the single world
			// which owns this save may run that step or issue subsequent writes.
			FString Absolute = FPaths::ConvertRelativePathToFull(FileName).ToLower();
			FPaths::NormalizeFilename(Absolute);
			const FString LockName = FString::Printf(TEXT("CalyxLocalWorld_%08x"), FCrc::StrCrc32(*Absolute));
			Writer = MakeUnique<UE::FPlatformSystemWideMutex>(LockName, FTimespan::Zero());
			if (!Writer->IsValid())
			{
				bWriterBusy = true;
				Writer.Reset();
				StartupError = TEXT("Another local world is using these saves. Close it, then try again.");
				return;
			}
		}
		if (!Db.Open(*FileName, ECalSqlOpenMode::ReadWriteCreate))
		{
			StartupError = Db.GetLastError();
			if (StartupError.IsEmpty())
			{
				StartupError = TEXT("Failed to open profile database");
			}
			UE_LOG(LogCalyx, Error, TEXT("FCalyxProfileStore failed to open database: %s"), *StartupError);
			return;
		}

		FDbError InitErr;
		if (!InitializeSchema(Db, FileName, bIsMemory, InitErr))
		{
			StartupError = InitErr.Message.IsEmpty() ? TEXT("Failed to initialize profile schema") : InitErr.Message;
			UE_LOG(LogCalyx, Error, TEXT("FCalyxProfileStore schema initialization failed: %s"), *StartupError);
			Db.Close();
		}
	}

	void CloseDatabase()
	{
		if (!Db.IsValid())
		{
			return;
		}

		if (!IsMemoryPath(FileName))
		{
			FDbError Ignored;
			ExecDrainRows(Db, TEXT("PRAGMA wal_checkpoint(TRUNCATE);"), Ignored);
		}

		if (!Db.Close())
		{
			UE_LOG(LogCalyx, Error, TEXT("FCalyxProfileStore failed to close database cleanly: %s"), *Db.GetLastError());
		}
	}

	void PostCompletion(FCalSaveDone&& Done, FCalSaveResult&& Result)
	{
		bool bScheduleDrain = false;
		{
			FScopeLock Lock(&Shared->CompletionMutex);
			if (!Shared->bCallbacksEnabled)
			{
				return;
			}
			Shared->CompletionQueue.Add(FCompletion{ MoveTemp(Done), MoveTemp(Result) });
			if (!Shared->bDrainScheduled)
			{
				Shared->bDrainScheduled = true;
				bScheduleDrain = true;
			}
		}

		if (bScheduleDrain)
		{
			TWeakPtr<FSharedState, ESPMode::ThreadSafe> WeakShared = Shared;
			AsyncTask(ENamedThreads::GameThread, [WeakShared]()
			{
				if (TSharedPtr<FSharedState, ESPMode::ThreadSafe> Pinned = WeakShared.Pin())
				{
					DrainCompletionsOnGameThread(Pinned.ToSharedRef());
				}
			});
		}
	}

	FCalSaveResult ProcessItem(const FWorkItem& Item)
	{
		FCalSaveResult Out;
		if (bWriterBusy && Item.Kind == FWorkItem::EKind::Open) OpenDatabase();
		if (!Db.IsValid())
		{
			Out.Error = StartupError.IsEmpty() ? TEXT("Profile database is not open") : StartupError;
			return Out;
		}
		if (!IsValidSlot(Item.Slot))
		{
			Out.Error = TEXT("Local profile slot must be in 1..20");
			return Out;
		}
		if (!Item.Session.IsValid())
		{
			Out.Error = TEXT("Session identifier is invalid");
			return Out;
		}

		switch (Item.Kind)
		{
		case FWorkItem::EKind::Open:       return HandleOpen(Item.Slot, Item.Session);
		case FWorkItem::EKind::Create:     return HandleCreate(Item.Slot, Item.Session, Item.State);
		case FWorkItem::EKind::Commit:     return HandleCommit(Item.Slot, Item.Session, Item.State, Item.Action, Item.GrantKey, Item.Source, Item.Gift, Item.Gains);
		case FWorkItem::EKind::Checkpoint: return HandleCheckpoint(Item.Slot, Item.Session, Item.CheckpointValue);
		case FWorkItem::EKind::Close:      return HandleClose(Item.Slot, Item.Session);
		default:
			Out.Error = TEXT("Unknown profile store operation");
			return Out;
		}
	}

	FCalSaveResult HandleOpen(int32 Slot, const FGuid& Session)
	{
		FCalSaveResult Out;
		const FString AccountId = MakeAccountId(Slot);
		const FString Digest = DigestSession(Slot, Session);
		const FDateTime Now = FDateTime::UtcNow();
		const FString NowUtc = Now.ToIso8601();
		const FString ExpiresUtc = (Now + FTimespan::FromDays(SessionTtlDays)).ToIso8601();

		FDbError DbErr;
		FScopedImmediateTx Tx(Db);
		if (!Tx.Begin(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		// Ensure local trusted dev account exists for this host slot and verify stored slot identity.
		{
			FCalSqlStatement AccStmt = Db.PrepareStatement(
				TEXT("INSERT INTO accounts (id, local_slot, display_name, role, allowlisted, preferences_json, created_utc, updated_utc) ")
				TEXT("VALUES (?1, ?2, ?3, 'player', 1, '{}', ?4, ?4) ")
				TEXT("ON CONFLICT(id) DO UPDATE SET updated_utc = excluded.updated_utc;"));
			const FString DevLabel = FString::Printf(TEXT("Local Slot %d"), Slot);
			const bool bBound =
				AccStmt.IsValid() &&
				AccStmt.SetBindingValueByIndex(1, AccountId) &&
				AccStmt.SetBindingValueByIndex(2, Slot) &&
				AccStmt.SetBindingValueByIndex(3, DevLabel) &&
				AccStmt.SetBindingValueByIndex(4, NowUtc);
			if (!bBound || !StepDone(Db, AccStmt, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}

			FCalSqlStatement VerifyAccStmt = Db.PrepareStatement(
				TEXT("SELECT local_slot FROM accounts WHERE id = ?1;"));
			int32 StoredSlot = 0;
			if (!VerifyAccStmt.IsValid() || !VerifyAccStmt.SetBindingValueByIndex(1, AccountId))
			{
				Out.Error = TEXT("Failed to prepare account identity verification");
				return Out;
			}
			const EStepStatus AccStep = StepStatement(Db, VerifyAccStmt, DbErr);
			const bool bReadSlot = (AccStep == EStepStatus::Row) && VerifyAccStmt.GetColumnValueByIndex(0, StoredSlot);
			VerifyAccStmt.Reset();
			if (!bReadSlot || StoredSlot != Slot)
			{
				Out.Error = TEXT("Stored account local_slot identity mismatch");
				return Out;
			}
		}

		// Reject reusing a previously revoked or expired session digest.
		{
			FCalSqlStatement ReuseStmt = Db.PrepareStatement(
				TEXT("SELECT account_id, expires_at, revoked_at FROM sessions WHERE token_digest = ?1;"));
			if (!ReuseStmt.IsValid() || !ReuseStmt.SetBindingValueByIndex(1, Digest))
			{
				Out.Error = TEXT("Failed to prepare session lookup");
				return Out;
			}
			const EStepStatus Step = StepStatement(Db, ReuseStmt, DbErr);
			if (Step == EStepStatus::Row)
			{
				FString ExistingAccount;
				FString ExistingExpires;
				ECalSqlColumnType RevokedType = ECalSqlColumnType::Null;
				const bool bOkRead =
					ReuseStmt.GetColumnValueByIndex(0, ExistingAccount) &&
					ReuseStmt.GetColumnValueByIndex(1, ExistingExpires) &&
					ReuseStmt.GetColumnTypeByIndex(2, RevokedType);
				ReuseStmt.Reset();
				if (!bOkRead || ExistingAccount != AccountId || RevokedType != ECalSqlColumnType::Null || ExistingExpires <= NowUtc)
				{
					Out.Error = TEXT("Session identifier cannot be reused");
					return Out;
				}
				// Idempotent re-open of the already-active identical session on this slot; monotonically renew TTL.
				if (!RenewActiveSession(Db, AccountId, Digest, NowUtc, ExpiresUtc, DbErr))
				{
					Out.Error = DbErr.Message;
					return Out;
				}
			}
			else if (Step == EStepStatus::Done)
			{
				ReuseStmt.Reset();

				// Transactionally expire any abandoned session on this slot before checking for a live holder.
				if (!ExpireStaleSessionsForAccount(Db, AccountId, NowUtc, DbErr))
				{
					Out.Error = DbErr.Message;
					return Out;
				}

				// Reject if a live (unrevoked, non-expired) session still holds this slot.
				FCalSqlStatement ActiveStmt = Db.PrepareStatement(
					TEXT("SELECT token_digest FROM sessions WHERE account_id = ?1 AND revoked_at IS NULL AND expires_at > ?2;"));
				if (!ActiveStmt.IsValid() ||
					!ActiveStmt.SetBindingValueByIndex(1, AccountId) ||
					!ActiveStmt.SetBindingValueByIndex(2, NowUtc))
				{
					Out.Error = TEXT("Failed to check active slot session");
					return Out;
				}
				const EStepStatus ActiveStep = StepStatement(Db, ActiveStmt, DbErr);
				ActiveStmt.Reset();
				if (ActiveStep == EStepStatus::Row)
				{
					Out.Error = TEXT("Local slot is already locked by another session");
					return Out;
				}
				if (ActiveStep != EStepStatus::Done)
				{
					Out.Error = DbErr.Message;
					return Out;
				}

				FCalSqlStatement InsSess = Db.PrepareStatement(
					TEXT("INSERT INTO sessions (token_digest, account_id, issued_at, expires_at, revoked_at) ")
					TEXT("VALUES (?1, ?2, ?3, ?4, NULL);"));
				const bool bBound =
					InsSess.IsValid() &&
					InsSess.SetBindingValueByIndex(1, Digest) &&
					InsSess.SetBindingValueByIndex(2, AccountId) &&
					InsSess.SetBindingValueByIndex(3, NowUtc) &&
					InsSess.SetBindingValueByIndex(4, ExpiresUtc);
				if (!bBound || !StepDone(Db, InsSess, DbErr))
				{
					Out.Error = DbErr.Message;
					return Out;
				}
			}
			else
			{
				ReuseStmt.Reset();
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		FString CharacterId;
		const ELookupStatus Loaded = LoadCharacterForAccount(Db, AccountId, CharacterId, Out.State, Out.Checkpoint, DbErr);
		if (Loaded == ELookupStatus::Error)
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		uint32 WorldRelays = 0;
		FCalTown Town;
		if (!AddWorldRelays(Db, 0, NowUtc, WorldRelays, DbErr) || !LoadTown(Db, Town, DbErr) || !Tx.Commit(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		Out.bOk = true;
		Out.WorldRelays = WorldRelays;
		Out.Town = MoveTemp(Town);
		Out.bExists = (Loaded == ELookupStatus::Found);
		return Out;
	}

	FCalSaveResult HandleCreate(int32 Slot, const FGuid& Session, const FCalProgress& Initial)
	{
		FCalSaveResult Out;

		FCalProgress CleanState;
		FString NameKey;
		if (!ValidateProgressState(Initial, true, CleanState, NameKey, Out.Error))
		{
			return Out;
		}

		const FString AccountId = MakeAccountId(Slot);
		const FString CharacterId = MakeCharacterId(Slot);
		const FString Digest = DigestSession(Slot, Session);
		const FDateTime Now = FDateTime::UtcNow();
		const FString NowUtc = Now.ToIso8601();
		const FString ExpiresUtc = (Now + FTimespan::FromDays(SessionTtlDays)).ToIso8601();

		FDbError DbErr;
		FScopedImmediateTx Tx(Db);
		if (!Tx.Begin(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		const ELookupStatus SessStatus = CheckActiveSession(Db, AccountId, Digest, NowUtc, DbErr);
		if (SessStatus != ELookupStatus::Found)
		{
			Out.Error = (SessStatus == ELookupStatus::Missing) ? TEXT("Session is not active for this slot") : DbErr.Message;
			return Out;
		}

		// Duplicate create check on the same slot.
		{
			FString ExistingCharId;
			FCalProgress ExistingState;
			FCalCheckpoint ExistingCp;
			const ELookupStatus Existing = LoadCharacterForAccount(Db, AccountId, ExistingCharId, ExistingState, ExistingCp, DbErr);
			if (Existing == ELookupStatus::Found)
			{
				Out.bOk = false;
				Out.bExists = true;
				Out.bDuplicate = true;
				Out.Error = TEXT("Character already exists for this slot");
				Out.State = MoveTemp(ExistingState);
				Out.Checkpoint = ExistingCp;
				return Out;
			}
			if (Existing == ELookupStatus::Error)
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		// Global normalized unique name check across slots.
		{
			FCalSqlStatement NameStmt = Db.PrepareStatement(
				TEXT("SELECT 1 FROM characters WHERE name_key = ?1;"));
			if (!NameStmt.IsValid() || !NameStmt.SetBindingValueByIndex(1, NameKey))
			{
				Out.Error = TEXT("Failed to prepare name uniqueness check");
				return Out;
			}
			const EStepStatus Step = StepStatement(Db, NameStmt, DbErr);
			NameStmt.Reset();
			if (Step == EStepStatus::Row)
			{
				Out.bOk = false;
				Out.bExists = false;
				Out.bDuplicate = true;
				Out.Error = TEXT("Character name is already in use");
				return Out;
			}
			if (Step != EStepStatus::Done)
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		const FCalCheckpoint DefaultCp;
		const FEquipmentSnapshot EquipSnap = BuildEquipmentSnapshot(CleanState.Items);
		const FString LookJson = SerializeLookJson(CleanState.Look);
		const FString ArmorJson = EquipSnap.ToArmorJson();
		const int32 CharLevel = FMath::Clamp(CalyxGear::Level(CleanState.XP), 1, CalyxGear::MaxLevel);

		{
			FCalSqlStatement InsChar = Db.PrepareStatement(
				TEXT("INSERT INTO characters (")
				TEXT("id, account_id, name, name_key, appearance_version, appearance_json, ")
				TEXT("level, xp, shards, salvage, revision, ")
				TEXT("hp, stamina, active_weapon, zone_id, pos_x, pos_y, pos_z, ")
				TEXT("safe_zone, safe_pos_x, safe_pos_y, safe_pos_z, checkpoint_revision, ")
				TEXT("primary_weapon_uid, secondary_weapon_uid, armor_slots_json, created_utc, updated_utc) ")
				TEXT("VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19, ?20, ?21, ?22, ?23, ?24, ?25, ?26, ?27, ?27);"));
			const bool bBound =
				InsChar.IsValid() &&
				InsChar.SetBindingValueByIndex(1, CharacterId) &&
				InsChar.SetBindingValueByIndex(2, AccountId) &&
				InsChar.SetBindingValueByIndex(3, CleanState.Name) &&
				InsChar.SetBindingValueByIndex(4, NameKey) &&
				InsChar.SetBindingValueByIndex(5, AppearanceSchemaVersion) &&
				InsChar.SetBindingValueByIndex(6, LookJson) &&
				InsChar.SetBindingValueByIndex(7, CharLevel) &&
				InsChar.SetBindingValueByIndex(8, CleanState.XP) &&
				InsChar.SetBindingValueByIndex(9, CleanState.Shards) &&
				InsChar.SetBindingValueByIndex(10, CleanState.Salvage) &&
				InsChar.SetBindingValueByIndex(11, CleanState.Revision) &&
				InsChar.SetBindingValueByIndex(12, DefaultCp.Hp) &&
				InsChar.SetBindingValueByIndex(13, static_cast<double>(DefaultCp.Stamina)) &&
				InsChar.SetBindingValueByIndex(14, DefaultCp.bSecondary ? 1 : 0) &&
				InsChar.SetBindingValueByIndex(15, DefaultZoneId) &&
				InsChar.SetBindingValueByIndex(16, DefaultCp.At.X) &&
				InsChar.SetBindingValueByIndex(17, DefaultCp.At.Y) &&
				InsChar.SetBindingValueByIndex(18, DefaultCp.At.Z) &&
				InsChar.SetBindingValueByIndex(19, DefaultZoneId) &&
				InsChar.SetBindingValueByIndex(20, DefaultCp.At.X) &&
				InsChar.SetBindingValueByIndex(21, DefaultCp.At.Y) &&
				InsChar.SetBindingValueByIndex(22, DefaultCp.At.Z) &&
				InsChar.SetBindingValueByIndex(23, DefaultCp.Sequence) &&
				InsChar.SetBindingValueByIndex(24, EquipSnap.PrimaryWeaponUid) &&
				InsChar.SetBindingValueByIndex(25, EquipSnap.SecondaryWeaponUid) &&
				InsChar.SetBindingValueByIndex(26, ArmorJson) &&
				InsChar.SetBindingValueByIndex(27, NowUtc);
			if (!bBound || !StepDone(Db, InsChar, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		uint32 WorldRelays = 0;
		// Persist all five mastery tracks and exact caller items (no extra weapon items synthesized).
		if (!UpsertAllWeaponMasteries(Db, CharacterId, CleanState, DbErr) ||
			!SaveProfessions(Db, CharacterId, CleanState, nullptr, DbErr) ||
			!SaveParts(Db, CharacterId, CleanState, nullptr, DbErr) ||
			!ReplaceCharacterItems(Db, CharacterId, CleanState.Items, DbErr) ||
			!SaveJournal(Db, CharacterId, CleanState.Journal, DbErr) ||
			!SaveSignatures(Db, CharacterId, CleanState, NowUtc, DbErr) ||
			!AddWorldRelays(Db, CleanState.Journal.Discovered, NowUtc, WorldRelays, DbErr) ||
			!AppendAuditLog(Db, NowUtc, AccountId, CharacterId, TEXT("create"), FString(), CleanState, TEXT("character_created"), DbErr) ||
			!RenewActiveSession(Db, AccountId, Digest, NowUtc, ExpiresUtc, DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		if (!Tx.Commit(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		Out.bOk = true;
		Out.bExists = true;
		Out.bDuplicate = false;
		Out.State = MoveTemp(CleanState);
		Out.Checkpoint = DefaultCp;
		Out.WorldRelays = WorldRelays;
		return Out;
	}

	FCalSaveResult HandleCommit(
		int32 Slot,
		const FGuid& Session,
		const FCalProgress& Candidate,
		const FString& Action,
		const FString& GrantKey,
		const FString& Source,
		const FCalTownGift& Gift,
		const TArray<FCalGain>& Gains)
	{
		FCalSaveResult Out;

		if (!IsValidStableToken(Action, MaxActionLength))
		{
			Out.Error = TEXT("Invalid commit action");
			return Out;
		}
		if (!GrantKey.IsEmpty() && !IsValidStableToken(GrantKey, MaxGrantKeyLength))
		{
			Out.Error = TEXT("Invalid grant key");
			return Out;
		}
		if (!Source.IsEmpty() && !IsValidStableToken(Source, MaxSourceLength))
		{
			Out.Error = TEXT("Invalid commit source");
			return Out;
		}
		if (GrantKey.IsEmpty() && ActionRequiresGrantKey(Action))
		{
			Out.Error = TEXT("GrantKey is required for personal drops, job turn-ins, gathering and crafting");
			return Out;
		}
		const bool bGift = Action.ToLower() == TownGiveAction;
		if (bGift ? !CalyxTown::Find(Gift.Project) || Gift.Sum.IsZero() || Gift.Sum.Shards < 0 || Gift.Sum.Salvage < 0 || Gift.Sum.Sunleaf < 0
			: Gift.Project != 0 || !Gift.Sum.IsZero())
		{
			Out.Error = TEXT("Invalid town gift");
			return Out;
		}
		for (const FCalGain& Gain : Gains)
		{
			// Without a receipt of its own, a gain needs the commit's, or a replay would pay it again.
			const bool bCovered = !GrantKey.IsEmpty() || (!Gain.Key.IsEmpty() && Gain.Again == 0);
			if (!bCovered || !IsValidStableToken(Gain.Source, MaxSourceLength) || Gain.Source.Contains(TEXT(":"))
				|| (!Gain.Key.IsEmpty() && (!IsValidStableToken(Gain.Key, MaxGrantKeyLength) || Gain.Key == GrantKey))
				|| Gain.Amount < 0 || Gain.Amount > CalyxExperience::MaxGain || Gain.Again < 0 || Gain.Again > Gain.Amount)
			{
				Out.Error = TEXT("Invalid experience gain");
				return Out;
			}
		}

		FCalProgress CleanState;
		FString NameKey;
		if (!ValidateProgressState(Candidate, false, CleanState, NameKey, Out.Error))
		{
			return Out;
		}

		const FString AccountId = MakeAccountId(Slot);
		const FString Digest = DigestSession(Slot, Session);
		const FDateTime Now = FDateTime::UtcNow();
		const FString NowUtc = Now.ToIso8601();
		const FString ExpiresUtc = (Now + FTimespan::FromDays(SessionTtlDays)).ToIso8601();

		FDbError DbErr;
		FScopedImmediateTx Tx(Db);
		if (!Tx.Begin(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		const ELookupStatus SessStatus = CheckActiveSession(Db, AccountId, Digest, NowUtc, DbErr);
		if (SessStatus != ELookupStatus::Found)
		{
			Out.Error = (SessStatus == ELookupStatus::Missing) ? TEXT("Session is not active for this slot") : DbErr.Message;
			return Out;
		}

		FString CharacterId;
		FCalProgress CurrentState;
		FCalCheckpoint CurrentCheckpoint;
		const ELookupStatus Loaded = LoadCharacterForAccount(Db, AccountId, CharacterId, CurrentState, CurrentCheckpoint, DbErr);
		if (Loaded == ELookupStatus::Missing)
		{
			Out.bOk = false;
			Out.bExists = false;
			Out.Error = TEXT("Character does not exist for this slot");
			return Out;
		}
		if (Loaded == ELookupStatus::Error)
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		// Check per-character idempotent grant replay BEFORE revision comparison so retried drops
		// carrying the pre-commit revision cleanly return the already-committed authoritative state.
		if (!GrantKey.IsEmpty())
		{
			FCalSqlStatement GrantStmt = Db.PrepareStatement(
				TEXT("SELECT 1 FROM grant_receipts WHERE character_id = ?1 AND grant_key = ?2;"));
			if (!GrantStmt.IsValid() ||
				!GrantStmt.SetBindingValueByIndex(1, CharacterId) ||
				!GrantStmt.SetBindingValueByIndex(2, GrantKey))
			{
				Out.Error = TEXT("Failed to prepare grant replay query");
				return Out;
			}
			const EStepStatus GrantStep = StepStatement(Db, GrantStmt, DbErr);
			GrantStmt.Reset();
			if (GrantStep == EStepStatus::Row)
			{
				uint32 WorldRelays = 0;
				FCalTown Town;
				if (!AddWorldRelays(Db, 0, NowUtc, WorldRelays, DbErr) || (bGift && !LoadTown(Db, Town, DbErr)))
				{
					Out.Error = DbErr.Message;
					return Out;
				}
				Tx.Rollback();
				if (bGift) Out.Town = MoveTemp(Town);
				Out.WorldRelays = WorldRelays;
				Out.bOk = true;
				Out.bExists = true;
				Out.bDuplicate = true;
				Out.State = MoveTemp(CurrentState);
				Out.Checkpoint = CurrentCheckpoint;
				return Out;
			}
			if (GrantStep != EStepStatus::Done)
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		// Optimistic concurrency check on Lane B progression revision.
		if (CleanState.Revision != CurrentState.Revision)
		{
			Out.bOk = false;
			Out.bExists = true;
			Out.bDuplicate = false;
			Out.Error = FString::Printf(TEXT("Revision conflict: expected %d, current %d"), CleanState.Revision, CurrentState.Revision);
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		if (!KeepsProfessionXp(CurrentState, CleanState))
		{
			Out.bExists = true;
			Out.Error = TEXT("Your skills have changed. Please try again.");
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		if (!KeepsParts(CurrentState, CleanState, Action) || !KeepsChoices(CurrentState, CleanState, Action))
		{
			Out.bExists = true;
			Out.Error = TEXT("That does not match what you have saved. Please try again.");
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		// The giver pays exactly what the town is given.
		if (bGift && (CurrentState.Shards - CleanState.Shards != Gift.Sum.Shards
			|| CurrentState.Salvage - CleanState.Salvage != Gift.Sum.Salvage
			|| CountStoredSunleaf(CurrentState) - CountStoredSunleaf(CleanState) != Gift.Sum.Sunleaf))
		{
			Out.bExists = true;
			Out.Error = TEXT("Town gift does not match the payment");
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		// Experience moves only through a gain, so a candidate that was built before the last one cannot take it back.
		if (!Action.StartsWith(DebugActionPrefix))
		{
			CleanState.XP = CurrentState.XP;
		}
		FString GainSummary;
		TArray<FString> GainKeys;
		for (const FCalGain& Gain : Gains)
		{
			bool bPaid = GainKeys.Contains(Gain.Key);
			if (!Gain.Key.IsEmpty() && !bPaid)
			{
				if (!HasReceipt(Db, CharacterId, Gain.Key, Gain.Key + TEXT(" "), bPaid, DbErr)) // No key holds a space.
				{
					Out.Error = DbErr.Message;
					return Out;
				}
				if (!bPaid)
				{
					GainKeys.Add(Gain.Key);
				}
			}
			const int32 Offered = bPaid ? Gain.Again : Gain.Amount;
			const int32 Was = CalyxGear::Level(CleanState.XP), Added = CalyxExperience::Add(CleanState, Offered);
			if (Added > 0)
			{
				GainSummary += FString::Printf(TEXT(" gain:%s:%d:%d:%d"), *Gain.Source, Gain.Level, Was, Added);
				Out.Paid.Add_GetRef(Gain).Amount = Added;
			}
		}
		if (CleanState.XP != Candidate.XP && !CalyxGear::IsValid(CleanState))
		{
			Out.bExists = true;
			Out.Error = TEXT("That does not match what you have saved. Please try again.");
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}
		const auto NothingToSave = [&]()
		{
			FCalProgress Same = CleanState;
			Same.Signatures = CurrentState.Signatures;
			return GrantKey.IsEmpty() && !Gains.IsEmpty() && GainKeys.IsEmpty() && Same == CurrentState;
		};
		if (NothingToSave())
		{
			uint32 WorldRelays = 0;
			if (!AddWorldRelays(Db, 0, NowUtc, WorldRelays, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
			Tx.Rollback();
			Out.WorldRelays = WorldRelays;
			Out.bOk = Out.bExists = Out.bDuplicate = Out.bGainsDone = true;
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		FString AuditSummary;
		if (!AdvanceJournal(CurrentState.Journal, CleanState.Journal, AuditSummary))
		{
			Out.bExists = true;
			Out.Error = TEXT("Your journal has changed. Please try again.");
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		AppendFieldSummary(CurrentState, CleanState, AuditSummary);
		if (!Source.IsEmpty())
		{
			AuditSummary += FString::Printf(TEXT("%sfrom:%s"), AuditSummary.IsEmpty() ? TEXT("") : TEXT(" "), *Source);
		}
		if (bGift)
		{
			AuditSummary += FString::Printf(TEXT(" town:%d"), Gift.Project);
		}
		AuditSummary = (AuditSummary + GainSummary).TrimStart();
		CleanState.Signatures |= CurrentState.Signatures; // Never taken back.

		// Check name uniqueness if the character name changed.
		{
			FCalSqlStatement NameStmt = Db.PrepareStatement(
				TEXT("SELECT id FROM characters WHERE name_key = ?1 AND id != ?2;"));
			if (!NameStmt.IsValid() ||
				!NameStmt.SetBindingValueByIndex(1, NameKey) ||
				!NameStmt.SetBindingValueByIndex(2, CharacterId))
			{
				Out.Error = TEXT("Failed to prepare name conflict check");
				return Out;
			}
			const EStepStatus NameStep = StepStatement(Db, NameStmt, DbErr);
			NameStmt.Reset();
			if (NameStep == EStepStatus::Row)
			{
				Out.bOk = false;
				Out.bExists = true;
				Out.bDuplicate = true;
				Out.Error = TEXT("Character name is already in use");
				Out.State = MoveTemp(CurrentState);
				Out.Checkpoint = CurrentCheckpoint;
				return Out;
			}
			if (NameStep != EStepStatus::Done)
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		const int32 ExpectedRevision = CurrentState.Revision;
		CleanState.Revision = ExpectedRevision + 1;

		const FEquipmentSnapshot EquipSnap = BuildEquipmentSnapshot(CleanState.Items);
		const FString LookJson = SerializeLookJson(CleanState.Look);
		const FString ArmorJson = EquipSnap.ToArmorJson();
		const int32 CharLevel = FMath::Clamp(CalyxGear::Level(CleanState.XP), 1, CalyxGear::MaxLevel);

		// Lane B update: strictly touches progression, appearance, currency, equipment & revision.
		// Never overwrites Lane A checkpoint columns (pos, safe_pos, hp, stamina, active_weapon, checkpoint_revision).
		{
			FCalSqlStatement UpdChar = Db.PrepareStatement(
				TEXT("UPDATE characters SET ")
				TEXT("name = ?1, name_key = ?2, appearance_json = ?3, ")
				TEXT("level = ?4, xp = ?5, shards = ?6, salvage = ?7, revision = ?8, ")
				TEXT("primary_weapon_uid = ?9, secondary_weapon_uid = ?10, armor_slots_json = ?11, updated_utc = ?12 ")
				TEXT("WHERE id = ?13 AND revision = ?14;"));
			const bool bBound =
				UpdChar.IsValid() &&
				UpdChar.SetBindingValueByIndex(1, CleanState.Name) &&
				UpdChar.SetBindingValueByIndex(2, NameKey) &&
				UpdChar.SetBindingValueByIndex(3, LookJson) &&
				UpdChar.SetBindingValueByIndex(4, CharLevel) &&
				UpdChar.SetBindingValueByIndex(5, CleanState.XP) &&
				UpdChar.SetBindingValueByIndex(6, CleanState.Shards) &&
				UpdChar.SetBindingValueByIndex(7, CleanState.Salvage) &&
				UpdChar.SetBindingValueByIndex(8, CleanState.Revision) &&
				UpdChar.SetBindingValueByIndex(9, EquipSnap.PrimaryWeaponUid) &&
				UpdChar.SetBindingValueByIndex(10, EquipSnap.SecondaryWeaponUid) &&
				UpdChar.SetBindingValueByIndex(11, ArmorJson) &&
				UpdChar.SetBindingValueByIndex(12, NowUtc) &&
				UpdChar.SetBindingValueByIndex(13, CharacterId) &&
				UpdChar.SetBindingValueByIndex(14, ExpectedRevision);
			if (!bBound || !StepDone(Db, UpdChar, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		// Progress, rewards, discoveries and the repaired world land together or not at all.
		uint32 WorldRelays = 0;
		if (!UpsertAllWeaponMasteries(Db, CharacterId, CleanState, DbErr) ||
			!SaveProfessions(Db, CharacterId, CleanState, &CurrentState, DbErr) ||
			!SaveParts(Db, CharacterId, CleanState, &CurrentState, DbErr) ||
			!ReplaceCharacterItems(Db, CharacterId, CleanState.Items, DbErr) ||
			(!(CleanState.Journal == CurrentState.Journal) && !SaveJournal(Db, CharacterId, CleanState.Journal, DbErr)) ||
			!SaveSignatures(Db, CharacterId, CleanState, NowUtc, DbErr) ||
			!AddWorldRelays(Db, CleanState.Journal.Discovered, NowUtc, WorldRelays, DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		if (bGift)
		{
			FCalTown Town;
			const EGiftStatus Given = AddTownGift(Db, CharacterId, CleanState.Name, Gift, NowUtc, Town, DbErr);
			if (Given != EGiftStatus::Taken)
			{
				Tx.Rollback(); // and with it the payment
				Out.bExists = true;
				Out.Error = Given == EGiftStatus::Refused ? TEXT("Somebody else just gave that. Look at what is still needed.") : DbErr.Message;
				if (Given == EGiftStatus::Refused) Out.Town = MoveTemp(Town);
				Out.State = MoveTemp(CurrentState);
				Out.Checkpoint = CurrentCheckpoint;
				return Out;
			}
			Out.Town = MoveTemp(Town);
		}
		if (Action == TownResetAction)
		{
			// What had been given goes into the audit row below, in this same transaction.
			FCalTown Town;
			if (!LoadTown(Db, Town, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
			for (const FCalTownWorks& Works : Town.Works)
			{
				AuditSummary += FString::Printf(TEXT(" town_%d:%d/%d/%d:0"), Works.Project, Works.Given.Shards, Works.Given.Salvage, Works.Given.Sunleaf);
			}
			for (const TCHAR* Sql : { TEXT("DELETE FROM town_gifts;"), TEXT("DELETE FROM town_projects;") })
			{
				FCalSqlStatement Clear = Db.PrepareStatement(Sql);
				if (!Clear.IsValid() || !StepDone(Db, Clear, DbErr))
				{
					Out.Error = DbErr.Message;
					return Out;
				}
			}
		}

		if (!GrantKey.IsEmpty())
		{
			FCalSqlStatement InsGrant = Db.PrepareStatement(
				TEXT("INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) ")
				TEXT("VALUES (?1, ?2, ?3, ?4, ?5);"));
			const bool bBound =
				InsGrant.IsValid() &&
				InsGrant.SetBindingValueByIndex(1, CharacterId) &&
				InsGrant.SetBindingValueByIndex(2, GrantKey) &&
				InsGrant.SetBindingValueByIndex(3, Action) &&
				InsGrant.SetBindingValueByIndex(4, CleanState.Revision) &&
				InsGrant.SetBindingValueByIndex(5, NowUtc);
			if (!bBound || !StepDone(Db, InsGrant, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		for (const FString& Key : GainKeys)
		{
			FCalSqlStatement Receipt = Db.PrepareStatement(
				TEXT("INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) VALUES (?1, ?2, 'gain', ?3, ?4);"));
			if (!Receipt.IsValid() || !Receipt.SetBindingValueByIndex(1, CharacterId) || !Receipt.SetBindingValueByIndex(2, Key) ||
				!Receipt.SetBindingValueByIndex(3, CleanState.Revision) || !Receipt.SetBindingValueByIndex(4, NowUtc) ||
				!StepDone(Db, Receipt, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		if (!AppendAuditLog(Db, NowUtc, AccountId, CharacterId, Action, GrantKey, CleanState, AuditSummary, DbErr) ||
			!RenewActiveSession(Db, AccountId, Digest, NowUtc, ExpiresUtc, DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		if (!Tx.Commit(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		Out.bOk = true;
		Out.bExists = true;
		Out.bDuplicate = false;
		Out.bGainsDone = true;
		Out.State = MoveTemp(CleanState);
		Out.Checkpoint = CurrentCheckpoint;
		Out.WorldRelays = WorldRelays;
		return Out;
	}

	FCalSaveResult HandleCheckpoint(int32 Slot, const FGuid& Session, const FCalCheckpoint& Value)
	{
		FCalSaveResult Out;
		if (!ValidateCheckpointValue(Value, Out.Error))
		{
			return Out;
		}

		const FString AccountId = MakeAccountId(Slot);
		const FString Digest = DigestSession(Slot, Session);
		const FDateTime Now = FDateTime::UtcNow();
		const FString NowUtc = Now.ToIso8601();
		const FString ExpiresUtc = (Now + FTimespan::FromDays(SessionTtlDays)).ToIso8601();

		FDbError DbErr;
		FScopedImmediateTx Tx(Db);
		if (!Tx.Begin(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		const ELookupStatus SessStatus = CheckActiveSession(Db, AccountId, Digest, NowUtc, DbErr);
		if (SessStatus != ELookupStatus::Found)
		{
			Out.Error = (SessStatus == ELookupStatus::Missing) ? TEXT("Session is not active for this slot") : DbErr.Message;
			return Out;
		}

		FString CharacterId;
		FCalProgress CurrentState;
		FCalCheckpoint CurrentCheckpoint;
		const ELookupStatus Loaded = LoadCharacterForAccount(Db, AccountId, CharacterId, CurrentState, CurrentCheckpoint, DbErr);
		if (Loaded == ELookupStatus::Missing)
		{
			Out.bOk = false;
			Out.bExists = false;
			Out.Error = TEXT("Character does not exist for this slot");
			return Out;
		}
		if (Loaded == ELookupStatus::Error)
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		// Monotonic Lane A sequence check: stale or duplicate checkpoints never overwrite newer state.
		if (Value.Sequence <= CurrentCheckpoint.Sequence)
		{
			Out.bOk = false;
			Out.bExists = true;
			Out.Error = FString::Printf(
				TEXT("Stale checkpoint sequence: got %lld, current %lld"),
				static_cast<long long>(Value.Sequence),
				static_cast<long long>(CurrentCheckpoint.Sequence));
			Out.State = MoveTemp(CurrentState);
			Out.Checkpoint = CurrentCheckpoint;
			return Out;
		}

		// Lane A update: strictly touches vitals, active weapon slot (0=Primary, 1=Secondary),
		// safe position & checkpoint_revision. Never touches Lane B revision, XP, currency,
		// mastery, appearance, items or grants.
		{
			FCalSqlStatement UpdCp = Db.PrepareStatement(
				TEXT("UPDATE characters SET ")
				TEXT("hp = ?1, stamina = ?2, active_weapon = ?3, ")
				TEXT("pos_x = ?4, pos_y = ?5, pos_z = ?6, ")
				TEXT("safe_pos_x = ?4, safe_pos_y = ?5, safe_pos_z = ?6, ")
				TEXT("checkpoint_revision = ?7, updated_utc = ?8 ")
				TEXT("WHERE id = ?9 AND checkpoint_revision < ?7;"));
			const bool bBound =
				UpdCp.IsValid() &&
				UpdCp.SetBindingValueByIndex(1, Value.Hp) &&
				UpdCp.SetBindingValueByIndex(2, static_cast<double>(Value.Stamina)) &&
				UpdCp.SetBindingValueByIndex(3, Value.bSecondary ? 1 : 0) &&
				UpdCp.SetBindingValueByIndex(4, Value.At.X) &&
				UpdCp.SetBindingValueByIndex(5, Value.At.Y) &&
				UpdCp.SetBindingValueByIndex(6, Value.At.Z) &&
				UpdCp.SetBindingValueByIndex(7, Value.Sequence) &&
				UpdCp.SetBindingValueByIndex(8, NowUtc) &&
				UpdCp.SetBindingValueByIndex(9, CharacterId);
			if (!bBound || !StepDone(Db, UpdCp, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		if (!RenewActiveSession(Db, AccountId, Digest, NowUtc, ExpiresUtc, DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		if (!Tx.Commit(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		Out.bOk = true;
		Out.bExists = true;
		Out.State = MoveTemp(CurrentState);
		Out.Checkpoint = Value;
		return Out;
	}

	FCalSaveResult HandleClose(int32 Slot, const FGuid& Session)
	{
		FCalSaveResult Out;
		const FString AccountId = MakeAccountId(Slot);
		const FString Digest = DigestSession(Slot, Session);
		const FString NowUtc = FDateTime::UtcNow().ToIso8601();

		FDbError DbErr;
		FScopedImmediateTx Tx(Db);
		if (!Tx.Begin(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		const ELookupStatus SessStatus = CheckActiveSession(Db, AccountId, Digest, NowUtc, DbErr);
		if (SessStatus != ELookupStatus::Found)
		{
			Out.Error = (SessStatus == ELookupStatus::Missing) ? TEXT("Session is not active for this slot") : DbErr.Message;
			return Out;
		}

		{
			FCalSqlStatement RevokeStmt = Db.PrepareStatement(
				TEXT("UPDATE sessions SET revoked_at = ?1 WHERE account_id = ?2 AND token_digest = ?3 AND revoked_at IS NULL;"));
			const bool bBound =
				RevokeStmt.IsValid() &&
				RevokeStmt.SetBindingValueByIndex(1, NowUtc) &&
				RevokeStmt.SetBindingValueByIndex(2, AccountId) &&
				RevokeStmt.SetBindingValueByIndex(3, Digest);
			if (!bBound || !StepDone(Db, RevokeStmt, DbErr))
			{
				Out.Error = DbErr.Message;
				return Out;
			}
		}

		if (!Tx.Commit(DbErr))
		{
			Out.Error = DbErr.Message;
			return Out;
		}

		Out.bOk = true;
		return Out;
	}

	FString FileName;
	TSharedRef<FSharedState, ESPMode::ThreadSafe> Shared;
	FCalSqlDatabase Db;
	TUniquePtr<UE::FPlatformSystemWideMutex> Writer;
	bool bWriterBusy = false;
	FString StartupError;
};
} // namespace

struct FCalyxProfileStore::FImpl
{
	explicit FImpl(const FString& InFileName)
		: Shared(MakeShared<FSharedState, ESPMode::ThreadSafe>())
	{
		Shared->WakeEvent = FPlatformProcess::GetSynchEventFromPool(false);
		Worker = MakeUnique<FProfileStoreWorker>(InFileName, Shared);
		static std::atomic<int32> NextWriterId{ 0 };
		const FString ThreadName = FString::Printf(TEXT("CalyxProfileStoreWriter_%d"), ++NextWriterId);
		WorkerThread = FRunnableThread::Create(Worker.Get(), *ThreadName, 0, TPri_Normal);
		if (!WorkerThread)
		{
			UE_LOG(LogCalyx, Error, TEXT("FCalyxProfileStore failed to create writer thread."));
		}
	}

	void Enqueue(FWorkItem&& Item)
	{
		FCalSaveDone RejectedDone;
		{
			FScopeLock Lock(&Shared->QueueMutex);
			if (Shared->bAcceptingRequests && WorkerThread)
			{
				Shared->RequestQueue.Add(MoveTemp(Item));
				Shared->WakeEvent->Trigger();
				return;
			}
			RejectedDone = MoveTemp(Item.Done);
		}

		if (RejectedDone)
		{
			FCalSaveResult Fail;
			Fail.Error = TEXT("Profile store writer is unavailable");
			if (IsInGameThread())
			{
				RejectedDone(MoveTemp(Fail));
			}
			else
			{
				AsyncTask(ENamedThreads::GameThread, [Cb = MoveTemp(RejectedDone), Res = MoveTemp(Fail)]() mutable
				{
					Cb(MoveTemp(Res));
				});
			}
		}
	}

	TSharedRef<FSharedState, ESPMode::ThreadSafe> Shared;
	TUniquePtr<FProfileStoreWorker> Worker;
	FRunnableThread* WorkerThread = nullptr;
};

FCalyxProfileStore::FCalyxProfileStore(const FString& FileName)
	: Impl(MakeUnique<FImpl>(FileName))
{
}

FCalyxProfileStore::~FCalyxProfileStore()
{
	if (!Impl.IsValid())
	{
		return;
	}

	{
		FScopeLock CLock(&Impl->Shared->CompletionMutex);
		Impl->Shared->bCallbacksEnabled = false;
		Impl->Shared->CompletionQueue.Reset();
		Impl->Shared->CompletionReadIndex = 0;
	}

	{
		FScopeLock QLock(&Impl->Shared->QueueMutex);
		Impl->Shared->bAcceptingRequests = false;
		Impl->Shared->bStopWorker = true;
		if (Impl->Shared->WakeEvent)
		{
			Impl->Shared->WakeEvent->Trigger();
		}
	}

	if (Impl->WorkerThread)
	{
		Impl->WorkerThread->WaitForCompletion();
		delete Impl->WorkerThread;
		Impl->WorkerThread = nullptr;
	}
}

void FCalyxProfileStore::Open(int32 Slot, FGuid Session, FCalSaveDone Done)
{
	FWorkItem Item;
	Item.Kind = FWorkItem::EKind::Open;
	Item.Slot = Slot;
	Item.Session = Session;
	Item.Done = MoveTemp(Done);
	Impl->Enqueue(MoveTemp(Item));
}

void FCalyxProfileStore::Create(int32 Slot, FGuid Session, const FCalProgress& Initial, FCalSaveDone Done)
{
	FWorkItem Item;
	Item.Kind = FWorkItem::EKind::Create;
	Item.Slot = Slot;
	Item.Session = Session;
	Item.State = Initial;
	Item.Done = MoveTemp(Done);
	Impl->Enqueue(MoveTemp(Item));
}

void FCalyxProfileStore::Commit(int32 Slot, FGuid Session, const FCalProgress& State, const FString& Action, const FString& GrantKey, FCalSaveDone Done,
	const FString& Source, const FCalTownGift& Gift, const TArray<FCalGain>& Gains)
{
	FWorkItem Item;
	Item.Kind = FWorkItem::EKind::Commit;
	Item.Slot = Slot;
	Item.Session = Session;
	Item.State = State;
	Item.Action = Action;
	Item.GrantKey = GrantKey;
	Item.Source = Source;
	Item.Gift = Gift;
	Item.Gains = Gains;
	Item.Done = MoveTemp(Done);
	Impl->Enqueue(MoveTemp(Item));
}

void FCalyxProfileStore::Checkpoint(int32 Slot, FGuid Session, const FCalCheckpoint& Value, FCalSaveDone Done)
{
	FWorkItem Item;
	Item.Kind = FWorkItem::EKind::Checkpoint;
	Item.Slot = Slot;
	Item.Session = Session;
	Item.CheckpointValue = Value;
	Item.Done = MoveTemp(Done);
	Impl->Enqueue(MoveTemp(Item));
}

void FCalyxProfileStore::Close(int32 Slot, FGuid Session, FCalSaveDone Done)
{
	FWorkItem Item;
	Item.Kind = FWorkItem::EKind::Close;
	Item.Slot = Slot;
	Item.Session = Session;
	Item.Done = MoveTemp(Done);
	Impl->Enqueue(MoveTemp(Item));
}

void FCalyxProfileStore::Flush()
{
	if (!Impl.IsValid() || !Impl->WorkerThread)
	{
		return;
	}

	const TSharedRef<FSharedState, ESPMode::ThreadSafe> SharedRef = Impl->Shared;
	FEvent* BarrierEvent = FPlatformProcess::GetSynchEventFromPool(false);

	constexpr int32 MaxFlushPasses = 64;
	for (int32 Pass = 0; Pass < MaxFlushPasses; ++Pass)
	{
		{
			FScopeLock QLock(&SharedRef->QueueMutex);
			if (!SharedRef->bAcceptingRequests)
			{
				break;
			}
			FWorkItem Barrier;
			Barrier.Kind = FWorkItem::EKind::Barrier;
			Barrier.BarrierEvent = BarrierEvent;
			SharedRef->RequestQueue.Add(MoveTemp(Barrier));
			SharedRef->WakeEvent->Trigger();
		}

		BarrierEvent->Wait();

		if (!IsInGameThread())
		{
			break;
		}

		DrainCompletionsOnGameThread(SharedRef);

		bool bMorePending = false;
		{
			FScopeLock QLock(&SharedRef->QueueMutex);
			if (!SharedRef->bAcceptingRequests)
			{
				break;
			}
			bMorePending = (SharedRef->RequestReadIndex < SharedRef->RequestQueue.Num());
		}
		if (!bMorePending)
		{
			FScopeLock CLock(&SharedRef->CompletionMutex);
			bMorePending = SharedRef->bCallbacksEnabled &&
				(SharedRef->CompletionReadIndex < SharedRef->CompletionQueue.Num());
		}
		if (!bMorePending)
		{
			break;
		}
	}

	FPlatformProcess::ReturnSynchEventToPool(BarrierEvent);
}
