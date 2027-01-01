#include "CalyxHuntLedger.h"

#include "Calyx.h"
#include "Math/NumericLimits.h"
#include "Misc/Char.h"
#include "Misc/DateTime.h"
#include "SQLiteDatabase.h"
#include "SQLitePreparedStatement.h"

namespace
{
constexpr const TCHAR* MemoryDbPath = TEXT(":memory:");

bool IsMemoryPath(const FString& Path)
{
	return Path.Equals(MemoryDbPath, ESearchCase::CaseSensitive);
}

/**
 * Steps a non-row statement once and requires SQLITE_DONE (fails closed on both Error and Busy).
 * Note: FSQLitePreparedStatement::Execute() treats Busy as non-error; stepping directly avoids fail-open.
 */
bool StepDone(FSQLitePreparedStatement& Statement)
{
	if (!Statement.IsValid())
	{
		return false;
	}
	const ESQLitePreparedStatementStepResult Result = Statement.Step();
	Statement.Reset();
	return Result == ESQLitePreparedStatementStepResult::Done;
}

/** Executes a single SQL statement that produces no rows (e.g. DDL, BEGIN IMMEDIATE, COMMIT). */
bool ExecNoRows(FSQLiteDatabase& Db, const TCHAR* Sql)
{
	FSQLitePreparedStatement Statement = Db.PrepareStatement(Sql);
	return StepDone(Statement);
}

/** Executes a single SQL statement that may emit result rows (e.g. PRAGMA) and requires final SQLITE_DONE. */
bool ExecDrainRows(FSQLiteDatabase& Db, const TCHAR* Sql)
{
	FSQLitePreparedStatement Statement = Db.PrepareStatement(Sql);
	if (!Statement.IsValid())
	{
		return false;
	}

	ESQLitePreparedStatementStepResult Result = ESQLitePreparedStatementStepResult::Done;
	while ((Result = Statement.Step()) == ESQLitePreparedStatementStepResult::Row)
	{
	}
	Statement.Reset();
	return Result == ESQLitePreparedStatementStepResult::Done;
}

/** RAII guard for an explicit SQLite BEGIN IMMEDIATE transaction with automatic fail-closed ROLLBACK. */
struct FScopedImmediateTx
{
	explicit FScopedImmediateTx(FSQLiteDatabase& InDb)
		: Db(InDb)
	{
	}

	~FScopedImmediateTx()
	{
		Rollback();
	}

	bool Begin()
	{
		if (bActive)
		{
			return false;
		}
		bActive = ExecNoRows(Db, TEXT("BEGIN IMMEDIATE;"));
		return bActive;
	}

	bool Commit()
	{
		if (!bActive)
		{
			return false;
		}
		if (ExecNoRows(Db, TEXT("COMMIT;")))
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
			ExecNoRows(Db, TEXT("ROLLBACK;"));
			bActive = false;
		}
	}

private:
	FSQLiteDatabase& Db;
	bool bActive = false;
};

enum class EGuestLookupResult : uint8
{
	Found,
	Missing,
	Error,
};

struct FGuestLootRow
{
	int64 SalvageTotal = 0;
	int32 OwnsMantle = 0;
	int32 MantleEquipped = 0;
};

EGuestLookupResult LookupGuestLoot(FSQLiteDatabase& Db, const FString& GuestId, FGuestLootRow& OutRow)
{
	OutRow = {};

	FSQLitePreparedStatement Statement = Db.PrepareStatement(
		TEXT("SELECT salvage_total, owns_mantle, mantle_equipped FROM guest_loot WHERE guest_id = ?1;"));
	if (!Statement.IsValid() || !Statement.SetBindingValueByIndex(1, GuestId))
	{
		return EGuestLookupResult::Error;
	}

	const ESQLitePreparedStatementStepResult StepResult = Statement.Step();
	if (StepResult == ESQLitePreparedStatementStepResult::Done)
	{
		Statement.Reset();
		return EGuestLookupResult::Missing;
	}
	if (StepResult != ESQLitePreparedStatementStepResult::Row)
	{
		Statement.Reset();
		return EGuestLookupResult::Error;
	}

	const bool bReadOk =
		Statement.GetColumnValueByIndex(0, OutRow.SalvageTotal) &&
		Statement.GetColumnValueByIndex(1, OutRow.OwnsMantle) &&
		Statement.GetColumnValueByIndex(2, OutRow.MantleEquipped);
	Statement.Reset();

	if (!bReadOk ||
		OutRow.SalvageTotal < 0 ||
		OutRow.SalvageTotal > static_cast<int64>(TNumericLimits<int32>::Max()) ||
		(OutRow.OwnsMantle != 0 && OutRow.OwnsMantle != 1) ||
		(OutRow.MantleEquipped != 0 && OutRow.MantleEquipped != 1) ||
		(OutRow.MantleEquipped != 0 && OutRow.OwnsMantle == 0))
	{
		return EGuestLookupResult::Error;
	}

	return EGuestLookupResult::Found;
}

bool InsertAuditRow(
	FSQLiteDatabase& Db,
	const FString& CreatedUtc,
	const TCHAR* Action,
	const FString& GuestId,
	const FString& EncounterKey,
	const FString& Kind,
	int32 SalvageDelta,
	int64 SalvageTotal,
	uint8 SalvageMask,
	int32 OwnsMantle,
	int32 MantleEquipped)
{
	if (!Action || *Action == TEXT('\0'))
	{
		return false;
	}

	FSQLitePreparedStatement Statement = Db.PrepareStatement(
		TEXT("INSERT INTO audit_log (created_utc, action, guest_id, encounter_key, kind, salvage_delta, salvage_total, salvage_mask, owns_mantle, mantle_equipped) ")
		TEXT("VALUES (?1, ?2, ?3, COALESCE(?4, ''), COALESCE(?5, ''), ?6, ?7, ?8, ?9, ?10);"));
	if (!Statement.IsValid())
	{
		return false;
	}

	const bool bBound =
		Statement.SetBindingValueByIndex(1, CreatedUtc) &&
		Statement.SetBindingValueByIndex(2, Action) &&
		Statement.SetBindingValueByIndex(3, GuestId) &&
		Statement.SetBindingValueByIndex(4, EncounterKey) &&
		Statement.SetBindingValueByIndex(5, Kind) &&
		Statement.SetBindingValueByIndex(6, SalvageDelta) &&
		Statement.SetBindingValueByIndex(7, SalvageTotal) &&
		Statement.SetBindingValueByIndex(8, static_cast<int32>(SalvageMask & FCalHuntLedger::EligiblePartMask)) &&
		Statement.SetBindingValueByIndex(9, OwnsMantle) &&
		Statement.SetBindingValueByIndex(10, MantleEquipped);
	if (!bBound)
	{
		return false;
	}

	return StepDone(Statement);
}

bool InitializeSchema(FSQLiteDatabase& Db, bool bIsMemory)
{
	if (!ExecDrainRows(Db, TEXT("PRAGMA foreign_keys = ON;")))
	{
		return false;
	}

	if (!bIsMemory)
	{
		// Scoped hook for a future server-side WAL file without creating files in P4's default :memory: mode.
		if (!ExecDrainRows(Db, TEXT("PRAGMA busy_timeout = 5000;")) ||
			!ExecDrainRows(Db, TEXT("PRAGMA journal_mode = WAL;")) ||
			!ExecDrainRows(Db, TEXT("PRAGMA synchronous = NORMAL;")))
		{
			return false;
		}
	}

	static const TCHAR* SchemaStatements[] = {
		TEXT("CREATE TABLE IF NOT EXISTS guest_loot (")
		TEXT("guest_id TEXT PRIMARY KEY CHECK (length(guest_id) > 0), ")
		TEXT("salvage_total INTEGER NOT NULL DEFAULT 0 CHECK (salvage_total >= 0), ")
		TEXT("owns_mantle INTEGER NOT NULL DEFAULT 0 CHECK (owns_mantle IN (0, 1)), ")
		TEXT("mantle_equipped INTEGER NOT NULL DEFAULT 0 CHECK (mantle_equipped IN (0, 1) AND (mantle_equipped = 0 OR owns_mantle = 1))")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS hunt_receipts (")
		TEXT("guest_id TEXT NOT NULL CHECK (length(guest_id) > 0), ")
		TEXT("encounter_key TEXT NOT NULL CHECK (length(encounter_key) > 0), ")
		TEXT("kind TEXT NOT NULL CHECK (length(kind) > 0), ")
		TEXT("salvage_mask INTEGER NOT NULL CHECK (salvage_mask >= 0 AND salvage_mask <= 3), ")
		TEXT("salvage_units INTEGER NOT NULL CHECK (salvage_units >= 1 AND salvage_units <= 3), ")
		TEXT("granted_mantle INTEGER NOT NULL CHECK (granted_mantle IN (0, 1)), ")
		TEXT("created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), ")
		TEXT("PRIMARY KEY (guest_id, encounter_key)")
		TEXT(");"),

		TEXT("CREATE TABLE IF NOT EXISTS audit_log (")
		TEXT("id INTEGER PRIMARY KEY AUTOINCREMENT, ")
		TEXT("created_utc TEXT NOT NULL CHECK (length(created_utc) > 0), ")
		TEXT("action TEXT NOT NULL CHECK (length(action) > 0), ")
		TEXT("guest_id TEXT NOT NULL CHECK (length(guest_id) > 0), ")
		TEXT("encounter_key TEXT NOT NULL, ")
		TEXT("kind TEXT NOT NULL, ")
		TEXT("salvage_delta INTEGER NOT NULL CHECK (salvage_delta >= 0), ")
		TEXT("salvage_total INTEGER NOT NULL CHECK (salvage_total >= 0), ")
		TEXT("salvage_mask INTEGER NOT NULL CHECK (salvage_mask >= 0 AND salvage_mask <= 3), ")
		TEXT("owns_mantle INTEGER NOT NULL CHECK (owns_mantle IN (0, 1)), ")
		TEXT("mantle_equipped INTEGER NOT NULL CHECK (mantle_equipped IN (0, 1))")
		TEXT(");"),
	};

	for (const TCHAR* Sql : SchemaStatements)
	{
		if (!ExecNoRows(Db, Sql))
		{
			return false;
		}
	}

	return true;
}
} // namespace

struct FCalHuntLedger::FImpl
{
	FSQLiteDatabase Db;
};

FCalHuntLedger::FCalHuntLedger()
	: Impl(MakeUnique<FImpl>())
{
}

FCalHuntLedger::~FCalHuntLedger()
{
	CloseInternal();
}

FCalHuntLedger::FCalHuntLedger(FCalHuntLedger&& Other) = default;
FCalHuntLedger& FCalHuntLedger::operator=(FCalHuntLedger&& Other)
{
	if (this != &Other)
	{
		CloseInternal();
		Impl = MoveTemp(Other.Impl);
	}
	return *this;
}

int32 FCalHuntLedger::ComputeSalvageUnits(uint8 SalvageMask)
{
	const uint8 Masked = SalvageMask & EligiblePartMask;
	const int32 Bonus = ((Masked & 0x01u) ? 1 : 0) + ((Masked & 0x02u) ? 1 : 0);
	return 1 + Bonus;
}

bool FCalHuntLedger::IsValidStableId(const FString& Value, int32 MaxLength)
{
	if (Value.IsEmpty() || Value.Len() > MaxLength)
	{
		return false;
	}

	for (int32 Index = 0; Index < Value.Len(); ++Index)
	{
		const uint32 Code = static_cast<uint32>(Value[Index]);
		if (Code < 0x20u ||
			Code == 0x7Fu ||
			(Code >= 0x80u && Code <= 0x9Fu) ||
			Code == 0x2028u ||
			Code == 0x2029u ||
			(Code >= 0xD800u && Code <= 0xDFFFu) ||
			FChar::IsWhitespace(Value[Index]))
		{
			return false;
		}
	}
	return true;
}

bool FCalHuntLedger::IsOpen() const
{
	return Impl.IsValid() && Impl->Db.IsValid();
}

bool FCalHuntLedger::Open(const FString& DatabasePath)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::Open must be called on the game thread.")))
	{
		return false;
	}

	if (!Impl.IsValid())
	{
		Impl = MakeUnique<FImpl>();
	}

	if (Impl->Db.IsValid())
	{
		UE_LOG(LogCalyx, Warning, TEXT("FCalHuntLedger::Open rejected because database is already open."));
		return false;
	}

	// Reject empty/whitespace paths so SQLite never silently creates a temporary file on disk.
	const FString Trimmed = DatabasePath.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed != DatabasePath)
	{
		return false;
	}

	const bool bIsMemory = IsMemoryPath(DatabasePath);
	if (!Impl->Db.Open(*DatabasePath, ESQLiteDatabaseOpenMode::ReadWriteCreate))
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger failed to open SQLite database: %s"), *Impl->Db.GetLastError());
		return false;
	}

	if (!InitializeSchema(Impl->Db, bIsMemory))
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger failed to initialize schema: %s"), *Impl->Db.GetLastError());
		Impl->Db.Close();
		return false;
	}

	return true;
}

void FCalHuntLedger::Close()
{
	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::Close must be called on the game thread.")))
	{
		return;
	}
	CloseInternal();
}

void FCalHuntLedger::CloseInternal()
{
	if (Impl.IsValid() && Impl->Db.IsValid())
	{
		if (!Impl->Db.Close())
		{
			UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger failed to close SQLite database cleanly: %s"), *Impl->Db.GetLastError());
		}
	}
}

bool FCalHuntLedger::EnsureOpen()
{
	if (IsOpen())
	{
		return true;
	}
	return Open(MemoryDbPath);
}

bool FCalHuntLedger::Grant(
	const FString& GuestId,
	const FString& EncounterKey,
	const FString& Kind,
	uint8 SalvageMask,
	bool bMantle,
	int32& OutTotal)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::Grant must be called on the game thread.")))
	{
		return false;
	}

	if (!IsValidStableId(GuestId, MaxGuestIdLength) ||
		!IsValidStableId(EncounterKey, MaxEncounterKeyLength) ||
		!IsValidStableId(Kind, MaxKindLength))
	{
		return false;
	}

	if (!EnsureOpen())
	{
		return false;
	}

	const uint8 MaskedParts = SalvageMask & EligiblePartMask;
	const int32 GrantedUnits = ComputeSalvageUnits(MaskedParts);
	const int32 MantleInt = bMantle ? 1 : 0;
	const FString NowUtc = FDateTime::UtcNow().ToIso8601();

	FScopedImmediateTx Tx(Impl->Db);
	if (!Tx.Begin())
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger::Grant failed to begin immediate transaction: %s"), *Impl->Db.GetLastError());
		return false;
	}

	// 1. Record unique personal receipt for (guest_id, encounter_key). Duplicate claims fail here and roll back.
	{
		FSQLitePreparedStatement ReceiptStmt = Impl->Db.PrepareStatement(
			TEXT("INSERT INTO hunt_receipts (guest_id, encounter_key, kind, salvage_mask, salvage_units, granted_mantle, created_utc) ")
			TEXT("VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"));
		const bool bReceiptBound =
			ReceiptStmt.IsValid() &&
			ReceiptStmt.SetBindingValueByIndex(1, GuestId) &&
			ReceiptStmt.SetBindingValueByIndex(2, EncounterKey) &&
			ReceiptStmt.SetBindingValueByIndex(3, Kind) &&
			ReceiptStmt.SetBindingValueByIndex(4, static_cast<int32>(MaskedParts)) &&
			ReceiptStmt.SetBindingValueByIndex(5, GrantedUnits) &&
			ReceiptStmt.SetBindingValueByIndex(6, MantleInt) &&
			ReceiptStmt.SetBindingValueByIndex(7, NowUtc);
		if (!bReceiptBound || !StepDone(ReceiptStmt))
		{
			return false;
		}
	}

	// 2. Accumulate personal salvage total and grant/re-equip the single session mantle when bMantle is true.
	{
		FSQLitePreparedStatement UpsertStmt = Impl->Db.PrepareStatement(
			TEXT("INSERT INTO guest_loot (guest_id, salvage_total, owns_mantle, mantle_equipped) ")
			TEXT("VALUES (?1, ?2, ?3, ?3) ")
			TEXT("ON CONFLICT(guest_id) DO UPDATE SET ")
			TEXT("salvage_total = guest_loot.salvage_total + excluded.salvage_total, ")
			TEXT("owns_mantle = CASE WHEN excluded.owns_mantle != 0 THEN 1 ELSE guest_loot.owns_mantle END, ")
			TEXT("mantle_equipped = CASE WHEN excluded.owns_mantle != 0 THEN 1 ELSE guest_loot.mantle_equipped END;"));
		const bool bUpsertBound =
			UpsertStmt.IsValid() &&
			UpsertStmt.SetBindingValueByIndex(1, GuestId) &&
			UpsertStmt.SetBindingValueByIndex(2, GrantedUnits) &&
			UpsertStmt.SetBindingValueByIndex(3, MantleInt);
		if (!bUpsertBound || !StepDone(UpsertStmt))
		{
			return false;
		}
	}

	// 3. Read updated authoritative totals inside the same transaction and verify int32 bounds.
	FGuestLootRow UpdatedRow;
	if (LookupGuestLoot(Impl->Db, GuestId, UpdatedRow) != EGuestLookupResult::Found)
	{
		return false;
	}

	// 4. Write append-only audit entry in the same transaction.
	if (!InsertAuditRow(
			Impl->Db,
			NowUtc,
			TEXT("hunt_grant"),
			GuestId,
			EncounterKey,
			Kind,
			GrantedUnits,
			UpdatedRow.SalvageTotal,
			MaskedParts,
			UpdatedRow.OwnsMantle,
			UpdatedRow.MantleEquipped))
	{
		return false;
	}

	if (!Tx.Commit())
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger::Grant commit failed: %s"), *Impl->Db.GetLastError());
		return false;
	}

	OutTotal = static_cast<int32>(UpdatedRow.SalvageTotal);
	return true;
}

bool FCalHuntLedger::SetMantleEquipped(const FString& GuestId, bool bEquipped)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::SetMantleEquipped must be called on the game thread.")))
	{
		return false;
	}

	if (!IsValidStableId(GuestId, MaxGuestIdLength))
	{
		return false;
	}

	if (!EnsureOpen())
	{
		return false;
	}

	FScopedImmediateTx Tx(Impl->Db);
	if (!Tx.Begin())
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger::SetMantleEquipped failed to begin immediate transaction: %s"), *Impl->Db.GetLastError());
		return false;
	}

	FGuestLootRow CurrentRow;
	if (LookupGuestLoot(Impl->Db, GuestId, CurrentRow) != EGuestLookupResult::Found || CurrentRow.OwnsMantle == 0)
	{
		return false;
	}

	const int32 DesiredEquipped = bEquipped ? 1 : 0;
	if (CurrentRow.MantleEquipped == DesiredEquipped)
	{
		return Tx.Commit();
	}

	{
		FSQLitePreparedStatement UpdateStmt = Impl->Db.PrepareStatement(
			TEXT("UPDATE guest_loot SET mantle_equipped = ?1 WHERE guest_id = ?2 AND owns_mantle = 1;"));
		const bool bBound =
			UpdateStmt.IsValid() &&
			UpdateStmt.SetBindingValueByIndex(1, DesiredEquipped) &&
			UpdateStmt.SetBindingValueByIndex(2, GuestId);
		if (!bBound || !StepDone(UpdateStmt))
		{
			return false;
		}
	}

	const FString NowUtc = FDateTime::UtcNow().ToIso8601();
	if (!InsertAuditRow(
			Impl->Db,
			NowUtc,
			bEquipped ? TEXT("mantle_equip") : TEXT("mantle_unequip"),
			GuestId,
			FString(),
			TEXT("scrap_hound_mantle"),
			0,
			CurrentRow.SalvageTotal,
			0,
			1,
			DesiredEquipped))
	{
		return false;
	}

	if (!Tx.Commit())
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalHuntLedger::SetMantleEquipped commit failed: %s"), *Impl->Db.GetLastError());
		return false;
	}

	return true;
}

bool FCalHuntLedger::Restore(const FString& GuestId, int32& OutTotal, bool& bOwns, bool& bEquipped)
{
	OutTotal = 0;
	bOwns = false;
	bEquipped = false;

	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::Restore must be called on the game thread.")))
	{
		return false;
	}

	if (!IsValidStableId(GuestId, MaxGuestIdLength))
	{
		return false;
	}

	if (!EnsureOpen())
	{
		return false;
	}

	FGuestLootRow Row;
	if (LookupGuestLoot(Impl->Db, GuestId, Row) != EGuestLookupResult::Found)
	{
		return false;
	}

	OutTotal = static_cast<int32>(Row.SalvageTotal);
	bOwns = Row.OwnsMantle != 0;
	bEquipped = bOwns && (Row.MantleEquipped != 0);
	return true;
}

int32 FCalHuntLedger::AuditRowCount() const
{
	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::AuditRowCount must be called on the game thread.")))
	{
		return INDEX_NONE;
	}

	if (!IsOpen())
	{
		return 0;
	}

	FSQLitePreparedStatement Statement = Impl->Db.PrepareStatement(TEXT("SELECT COUNT(*) FROM audit_log;"));
	if (!Statement.IsValid())
	{
		return INDEX_NONE;
	}

	const ESQLitePreparedStatementStepResult Result = Statement.Step();
	int64 Count64 = 0;
	const bool bOk = Result == ESQLitePreparedStatementStepResult::Row &&
		Statement.GetColumnValueByIndex(0, Count64) &&
		Count64 >= 0 &&
		Count64 <= static_cast<int64>(TNumericLimits<int32>::Max());
	Statement.Reset();
	return bOk ? static_cast<int32>(Count64) : INDEX_NONE;
}

bool FCalHuntLedger::ReadAuditLog(TArray<FCalHuntAuditRow>& OutRows) const
{
	OutRows.Reset();

	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::ReadAuditLog must be called on the game thread.")))
	{
		return false;
	}

	if (!IsOpen())
	{
		return true;
	}

	FSQLitePreparedStatement Statement = Impl->Db.PrepareStatement(
		TEXT("SELECT id, created_utc, action, guest_id, encounter_key, kind, salvage_delta, salvage_total, salvage_mask, owns_mantle, mantle_equipped ")
		TEXT("FROM audit_log ORDER BY id ASC;"));
	if (!Statement.IsValid())
	{
		return false;
	}

	ESQLitePreparedStatementStepResult StepResult = ESQLitePreparedStatementStepResult::Done;
	while ((StepResult = Statement.Step()) == ESQLitePreparedStatementStepResult::Row)
	{
		FCalHuntAuditRow Row;
		int32 MaskInt = 0;
		int32 OwnsInt = 0;
		int32 EquippedInt = 0;
		const bool bReadOk =
			Statement.GetColumnValueByIndex(0, Row.Id) &&
			Statement.GetColumnValueByIndex(1, Row.CreatedUtc) &&
			Statement.GetColumnValueByIndex(2, Row.Action) &&
			Statement.GetColumnValueByIndex(3, Row.GuestId) &&
			Statement.GetColumnValueByIndex(4, Row.EncounterKey) &&
			Statement.GetColumnValueByIndex(5, Row.Kind) &&
			Statement.GetColumnValueByIndex(6, Row.SalvageDelta) &&
			Statement.GetColumnValueByIndex(7, Row.SalvageTotal) &&
			Statement.GetColumnValueByIndex(8, MaskInt) &&
			Statement.GetColumnValueByIndex(9, OwnsInt) &&
			Statement.GetColumnValueByIndex(10, EquippedInt);
		if (!bReadOk)
		{
			Statement.Reset();
			OutRows.Reset();
			return false;
		}

		Row.SalvageMask = static_cast<uint8>(MaskInt & EligiblePartMask);
		Row.bOwnsMantle = OwnsInt != 0;
		Row.bMantleEquipped = EquippedInt != 0;
		OutRows.Add(MoveTemp(Row));
	}

	Statement.Reset();
	if (StepResult != ESQLitePreparedStatementStepResult::Done)
	{
		OutRows.Reset();
		return false;
	}

	return true;
}

#if WITH_EDITOR
bool FCalHuntLedger::ExecuteEditorTestSql(const TCHAR* Sql)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("FCalHuntLedger::ExecuteEditorTestSql must be called on the game thread.")))
	{
		return false;
	}
	if (!Sql || *Sql == TEXT('\0') || !EnsureOpen())
	{
		return false;
	}
	return ExecDrainRows(Impl->Db, Sql);
}
#endif
