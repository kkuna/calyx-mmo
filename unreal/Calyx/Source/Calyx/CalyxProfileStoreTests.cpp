#include "CalyxProfileStore.h"

#include "CalyxCommission.h"
#include "CalyxGear.h"
#include "CalyxTown.h"
#include "CalyxCraft.h"
#include "CalyxJobs.h"
#include "CalyxProfileComponent.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "CalyxSql.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
struct FTempProfileDb
{
	FString Path;

	FTempProfileDb()
	{
		const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ProfileStoreTests"));
		IFileManager::Get().MakeDirectory(*Dir, true);
		Path = FPaths::Combine(Dir, FString::Printf(TEXT("store_%s.sqlite"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	}

	~FTempProfileDb()
	{
		IFileManager& Fm = IFileManager::Get();
		Fm.Delete(*Path, false, true, true);
		Fm.Delete(*(Path + TEXT("-wal")), false, true, true);
		Fm.Delete(*(Path + TEXT("-shm")), false, true, true);
		Fm.Delete(*(Path + TEXT("-journal")), false, true, true);

		// Clean up any pre-migration backup snapshots created alongside this temporary DB.
		const FString Dir = FPaths::GetPath(Path);
		const FString Pattern = FPaths::GetCleanFilename(Path) + TEXT(".pre-v*.bak*");
		TArray<FString> Backups;
		Fm.FindFiles(Backups, *FPaths::Combine(Dir, Pattern), true, false);
		for (const FString& Name : Backups)
		{
			Fm.Delete(*FPaths::Combine(Dir, Name), false, true, true);
		}
	}
};

FCalLook MakeDistinctLook()
{
	FCalLook Look;
	Look.Build = 2;
	Look.Face = 1;
	Look.Tone = 5;
	Look.Style = 2;
	Look.Hair = 7;
	Look.Iris = 4;
	Look.Freckles = 2;
	Look.Mark = 1;
	Look.Pigment = 3;
	Look.Dye = 6;
	Look.bHideHelmet = true;
	return Look;
}

bool ExecRawSql(FCalSqlDatabase& Db, const TCHAR* Sql)
{
	FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
	if (!Stmt.IsValid())
	{
		return false;
	}
	ECalSqlStepResult Res = ECalSqlStepResult::Done;
	while ((Res = Stmt.Step()) == ECalSqlStepResult::Row)
	{
	}
	Stmt.Reset();
	return Res == ECalSqlStepResult::Done;
}

int64 QueryScalarInt(const FString& DbPath, const TCHAR* Sql)
{
	FCalSqlDatabase Db;
	if (!Db.Open(*DbPath, ECalSqlOpenMode::ReadOnly))
	{
		return -1;
	}
	int64 Value = -1;
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
		if (Stmt.IsValid() && Stmt.Step() == ECalSqlStepResult::Row)
		{
			Stmt.GetColumnValueByIndex(0, Value);
		}
		Stmt.Reset();
	}
	Db.Close();
	return Value;
}

FString QueryScalarString(const FString& DbPath, const TCHAR* Sql)
{
	FCalSqlDatabase Db;
	if (!Db.Open(*DbPath, ECalSqlOpenMode::ReadOnly))
	{
		return FString();
	}
	FString Value;
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(Sql);
		if (Stmt.IsValid() && Stmt.Step() == ECalSqlStepResult::Row)
		{
			Stmt.GetColumnValueByIndex(0, Value);
		}
		Stmt.Reset();
	}
	Db.Close();
	return Value;
}

struct FV1SeededIds
{
	FGuid SpearId;
	FGuid BowId;
	FGuid HeadId;
	FGuid ChestId;
	FGuid GlovesId;
	FGuid LegsId;
	FGuid BackId;
	FGuid SalveId;
};

// Creates an authentic Part 6 v1 SQLite database on disk (user_version = 0, spear+bow only CHECK constraint)
// with one rich character, coils, equipment, XP, checkpoint, grant_receipt, audit_log, and lingering session.
bool CreateRealV1ProfileDatabase(
	const FString& DbPath,
	const FString& CharName,
	const FString& NameKey,
	int32 Xp,
	int32 SpearXp,
	int32 BowXp,
	int32 Shards,
	int32 Salvage,
	int32 Revision,
	int32 ActiveWeaponSlot,
	int64 CheckpointSeq,
	const FVector& CheckpointPos,
	int32 CheckpointHp,
	float CheckpointStamina,
	FV1SeededIds& OutIds)
{
	FCalSqlDatabase Db;
	if (!Db.Open(*DbPath, ECalSqlOpenMode::ReadWriteCreate))
	{
		return false;
	}

	static const TCHAR* V1SchemaStatements[] = {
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
		TEXT("weapon_type TEXT NOT NULL CHECK (weapon_type IN ('spear', 'bow')), ")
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
		TEXT("rarity INTEGER NOT NULL DEFAULT 0 CHECK (rarity >= 0 AND rarity <= 2), ")
		TEXT("quantity INTEGER NOT NULL DEFAULT 1 CHECK (quantity >= 1), ")
		TEXT("coils_json TEXT NOT NULL DEFAULT '[]', ")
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

	OutIds.SpearId = FGuid::NewGuid();
	OutIds.BowId = FGuid::NewGuid();
	OutIds.HeadId = FGuid::NewGuid();
	OutIds.ChestId = FGuid::NewGuid();
	OutIds.GlovesId = FGuid::NewGuid();
	OutIds.LegsId = FGuid::NewGuid();
	OutIds.BackId = FGuid::NewGuid();
	OutIds.SalveId = FGuid::NewGuid();

	const FString SpearUid = OutIds.SpearId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString BowUid = OutIds.BowId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString HeadUid = OutIds.HeadId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString ChestUid = OutIds.ChestId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString GlovesUid = OutIds.GlovesId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString LegsUid = OutIds.LegsId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString BackUid = OutIds.BackId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString SalveUid = OutIds.SalveId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString ArmorJson = FString::Printf(
		TEXT("{\"head\":\"%s\",\"chest\":\"%s\",\"gloves\":\"%s\",\"legs\":\"%s\",\"back\":\"%s\"}"),
		*HeadUid, *ChestUid, *GlovesUid, *LegsUid, *BackUid);

	const FString NowUtc = TEXT("2027-01-01T06:00:00.000Z");
	const FString ExpUtc = TEXT("2027-01-08T06:00:00.000Z");
	const FString LookJson = TEXT("{\"build\":2,\"face\":1,\"tone\":5,\"style\":2,\"hair\":7,\"iris\":4,\"freckles\":2,\"mark\":1,\"pigment\":3,\"dye\":6,\"hideHelmet\":true}");
	const FString LingeringDigest = TEXT("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

	bool bOk = ExecRawSql(Db, TEXT("PRAGMA foreign_keys = ON;"))
		&& ExecRawSql(Db, TEXT("PRAGMA journal_mode = WAL;"))
		&& ExecRawSql(Db, TEXT("BEGIN IMMEDIATE;"));

	for (const TCHAR* Sql : V1SchemaStatements)
	{
		bOk = bOk && ExecRawSql(Db, Sql);
	}

	if (bOk)
	{
		FCalSqlStatement AccStmt = Db.PrepareStatement(
			TEXT("INSERT INTO accounts (id, local_slot, display_name, role, allowlisted, preferences_json, created_utc, updated_utc) ")
			TEXT("VALUES ('local_slot_01', 1, 'Local Slot 1', 'player', 1, '{}', ?1, ?1);"));
		bOk = AccStmt.IsValid() && AccStmt.SetBindingValueByIndex(1, NowUtc) && AccStmt.Step() == ECalSqlStepResult::Done;
	}

	if (bOk)
	{
		FCalSqlStatement SessStmt = Db.PrepareStatement(
			TEXT("INSERT INTO sessions (token_digest, account_id, issued_at, expires_at, revoked_at) ")
			TEXT("VALUES (?1, 'local_slot_01', ?2, ?3, NULL);"));
		bOk = SessStmt.IsValid()
			&& SessStmt.SetBindingValueByIndex(1, LingeringDigest)
			&& SessStmt.SetBindingValueByIndex(2, NowUtc)
			&& SessStmt.SetBindingValueByIndex(3, ExpUtc)
			&& SessStmt.Step() == ECalSqlStepResult::Done;
	}

	if (bOk)
	{
		const int32 CharLevel = FMath::Clamp(CalyxGear::Level(Xp), 1, CalyxGear::MaxLevel);
		FCalSqlStatement CharStmt = Db.PrepareStatement(
			TEXT("INSERT INTO characters (")
			TEXT("id, account_id, name, name_key, appearance_version, appearance_json, ")
			TEXT("level, xp, shards, salvage, revision, ")
			TEXT("hp, stamina, active_weapon, zone_id, pos_x, pos_y, pos_z, ")
			TEXT("safe_zone, safe_pos_x, safe_pos_y, safe_pos_z, checkpoint_revision, ")
			TEXT("primary_weapon_uid, secondary_weapon_uid, armor_slots_json, created_utc, updated_utc) ")
			TEXT("VALUES ('local_char_01', 'local_slot_01', ?1, ?2, 1, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ")
			TEXT("'emerald_reach', ?12, ?13, ?14, 'emerald_reach', ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19, ?19);"));
		bOk = CharStmt.IsValid()
			&& CharStmt.SetBindingValueByIndex(1, CharName)
			&& CharStmt.SetBindingValueByIndex(2, NameKey)
			&& CharStmt.SetBindingValueByIndex(3, LookJson)
			&& CharStmt.SetBindingValueByIndex(4, CharLevel)
			&& CharStmt.SetBindingValueByIndex(5, Xp)
			&& CharStmt.SetBindingValueByIndex(6, Shards)
			&& CharStmt.SetBindingValueByIndex(7, Salvage)
			&& CharStmt.SetBindingValueByIndex(8, Revision)
			&& CharStmt.SetBindingValueByIndex(9, CheckpointHp)
			&& CharStmt.SetBindingValueByIndex(10, static_cast<double>(CheckpointStamina))
			&& CharStmt.SetBindingValueByIndex(11, ActiveWeaponSlot)
			&& CharStmt.SetBindingValueByIndex(12, CheckpointPos.X)
			&& CharStmt.SetBindingValueByIndex(13, CheckpointPos.Y)
			&& CharStmt.SetBindingValueByIndex(14, CheckpointPos.Z)
			&& CharStmt.SetBindingValueByIndex(15, CheckpointSeq)
			&& CharStmt.SetBindingValueByIndex(16, SpearUid)
			&& CharStmt.SetBindingValueByIndex(17, BowUid)
			&& CharStmt.SetBindingValueByIndex(18, ArmorJson)
			&& CharStmt.SetBindingValueByIndex(19, NowUtc)
			&& CharStmt.Step() == ECalSqlStepResult::Done;
	}

	auto InsertMastery = [&](const TCHAR* WeaponKey, int32 Wxp) -> bool
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES ('local_char_01', ?1, ?2, ?3);"));
		return Stmt.IsValid()
			&& Stmt.SetBindingValueByIndex(1, WeaponKey)
			&& Stmt.SetBindingValueByIndex(2, FMath::Clamp(CalyxGear::Mastery(Wxp), 1, CalyxGear::MaxLevel))
			&& Stmt.SetBindingValueByIndex(3, Wxp)
			&& Stmt.Step() == ECalSqlStepResult::Done;
	};
	bOk = bOk && InsertMastery(TEXT("spear"), SpearXp) && InsertMastery(TEXT("bow"), BowXp);

	static const TCHAR* Profs[] = { TEXT("salvaging"), TEXT("foraging"), TEXT("relic_forging"), TEXT("brewing") };
	for (const TCHAR* Prof : Profs)
	{
		if (!bOk) break;
		FCalSqlStatement PStmt = Db.PrepareStatement(
			TEXT("INSERT INTO professions (character_id, profession_type, level, xp) VALUES ('local_char_01', ?1, 1, 0);"));
		bOk = PStmt.IsValid() && PStmt.SetBindingValueByIndex(1, Prof) && PStmt.Step() == ECalSqlStepResult::Done;
	}

	auto InsertItem = [&](const FString& Uid, const TCHAR* OwnerType, ECalItem Kind, int32 Qty, const TCHAR* Coils, int32 SlotNum, int32 SlotIdx) -> bool
	{
		FCalSqlStatement Stmt = Db.PrepareStatement(
			TEXT("INSERT INTO items (uid, owner_type, owner_id, template_id, rarity, quantity, coils_json, equipped_slot, slot_index) ")
			TEXT("VALUES (?1, ?2, 'local_char_01', ?3, ?4, ?5, ?6, ?7, ?8);"));
		return Stmt.IsValid()
			&& Stmt.SetBindingValueByIndex(1, Uid)
			&& Stmt.SetBindingValueByIndex(2, OwnerType)
			&& Stmt.SetBindingValueByIndex(3, static_cast<int32>(Kind))
			&& Stmt.SetBindingValueByIndex(4, FMath::Max(0, static_cast<int32>(CalyxGear::Info(Kind).Rarity) - 1)) // Before version 4 there was no Uncommon.
			&& Stmt.SetBindingValueByIndex(5, Qty)
			&& Stmt.SetBindingValueByIndex(6, Coils)
			&& Stmt.SetBindingValueByIndex(7, SlotNum)
			&& Stmt.SetBindingValueByIndex(8, SlotIdx)
			&& Stmt.Step() == ECalSqlStepResult::Done;
	};

	bOk = bOk
		&& InsertItem(SpearUid, TEXT("equipped"), ECalItem::ArcSpear, 1, TEXT("[13]"), 1, 0)
		&& InsertItem(BowUid, TEXT("equipped"), ECalItem::HunterBow, 1, TEXT("[15]"), 2, 1)
		&& InsertItem(HeadUid, TEXT("equipped"), ECalItem::ForgeVisor, 1, TEXT("[]"), 3, 2)
		&& InsertItem(ChestUid, TEXT("equipped"), ECalItem::WeaverCoat, 1, TEXT("[13]"), 4, 3)
		&& InsertItem(GlovesUid, TEXT("equipped"), ECalItem::BullGauntlets, 1, TEXT("[]"), 5, 4)
		&& InsertItem(LegsUid, TEXT("equipped"), ECalItem::ReedGaiters, 1, TEXT("[]"), 6, 5)
		&& InsertItem(BackUid, TEXT("equipped"), ECalItem::HoundMantle, 1, TEXT("[]"), 7, 6)
		&& InsertItem(SalveUid, TEXT("inventory"), ECalItem::HealingSalve, 3, TEXT("[]"), 0, 7);

	if (bOk)
	{
		FCalSqlStatement GrantStmt = Db.PrepareStatement(
			TEXT("INSERT INTO grant_receipts (character_id, grant_key, action, revision, created_utc) ")
			TEXT("VALUES ('local_char_01', 'v1_bull:run1', 'award', ?1, ?2);"));
		bOk = GrantStmt.IsValid()
			&& GrantStmt.SetBindingValueByIndex(1, Revision)
			&& GrantStmt.SetBindingValueByIndex(2, NowUtc)
			&& GrantStmt.Step() == ECalSqlStepResult::Done;
	}

	if (bOk)
	{
		FCalSqlStatement AuditStmt = Db.PrepareStatement(
			TEXT("INSERT INTO audit_log (created_utc, account_id, character_id, action, grant_key, revision, xp, shards, salvage, item_count, summary) ")
			TEXT("VALUES (?1, 'local_slot_01', 'local_char_01', 'award', 'v1_bull:run1', ?2, ?3, ?4, ?5, 8, 'v1_seed');"));
		bOk = AuditStmt.IsValid()
			&& AuditStmt.SetBindingValueByIndex(1, NowUtc)
			&& AuditStmt.SetBindingValueByIndex(2, Revision)
			&& AuditStmt.SetBindingValueByIndex(3, Xp)
			&& AuditStmt.SetBindingValueByIndex(4, Shards)
			&& AuditStmt.SetBindingValueByIndex(5, Salvage)
			&& AuditStmt.Step() == ECalSqlStepResult::Done;
	}

	bOk = bOk && ExecRawSql(Db, TEXT("COMMIT;"));
	if (!bOk)
	{
		ExecRawSql(Db, TEXT("ROLLBACK;"));
	}
	Db.Close();
	return bOk;
}

bool AddValidEquipAndCoilMutation(FCalProgress& State)
{
	// Ensure character meets level for a wearable variant and a FocusCoil, then equip + socket via CalyxGear.
	const FCalItemInfo& HeadInfo = CalyxGear::Info(ECalItem::ForgeVisor);
	const FCalItemInfo& CoilInfo = CalyxGear::Info(ECalItem::FocusCoil);
	State.XP = FMath::Max(State.XP, CalyxGear::LevelXP(FMath::Max(HeadInfo.Level, CoilInfo.Level)));

	FCalItemRow Visor;
	Visor.Id = FGuid::NewGuid();
	Visor.Kind = ECalItem::ForgeVisor;
	Visor.Equipped = ECalSlot::None;
	Visor.Quantity = 1;
	State.Items.Add(Visor);

	FString Err;
	if (!CalyxGear::Equip(State, Visor.Id, true, Err))
	{
		return false;
	}

	// Find a socketable host item and socket a FocusCoil into it.
	FGuid HostId;
	for (const FCalItemRow& Row : State.Items)
	{
		if (CalyxGear::Info(Row.Kind).Sockets > Row.Coils.Num())
		{
			HostId = Row.Id;
			break;
		}
	}
	if (!HostId.IsValid())
	{
		return false;
	}

	FCalItemRow Coil;
	Coil.Id = FGuid::NewGuid();
	Coil.Kind = ECalItem::FocusCoil;
	Coil.Equipped = ECalSlot::None;
	Coil.Quantity = 1;
	State.Items.Add(Coil);

	return CalyxGear::Socket(State, HostId, Coil.Id, Err);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSingleWriterTest,
	"Calyx.ProfileStore.OneWorldAtATime",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSingleWriterTest::RunTest(const FString&)
{
	FTempProfileDb TempDb;
	TUniquePtr<FCalyxProfileStore> First = MakeUnique<FCalyxProfileStore>(TempDb.Path);
	const FGuid FirstSession = FGuid::NewGuid();
	FCalSaveResult Opened;
	First->Open(1, FirstSession, [&](FCalSaveResult Result) { Opened = MoveTemp(Result); });
	First->Flush();
	if (!TestTrue(TEXT("First world opens the local save"), Opened.bOk)) return false;

	FCalyxProfileStore Other(TempDb.Path);
	const FGuid OtherSession = FGuid::NewGuid();
	FCalSaveResult Busy;
	Other.Open(2, OtherSession, [&](FCalSaveResult Result) { Busy = MoveTemp(Result); });
	Other.Flush();
	TestTrue(TEXT("A second world must wait"), !Busy.bOk && !Busy.Error.IsEmpty());

	FCalSaveResult Closed;
	First->Close(1, FirstSession, [&](FCalSaveResult Result) { Closed = MoveTemp(Result); });
	First->Flush();
	TestTrue(TEXT("The original session is still valid"), Closed.bOk);
	First.Reset();

	FCalSaveResult Retried;
	Other.Open(2, OtherSession, [&](FCalSaveResult Result) { Retried = MoveTemp(Result); });
	Other.Flush();
	TestTrue(TEXT("Retry works without restarting the second world"), Retried.bOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreLifecycleTest,
	"Calyx.ProfileStore.OpenCreateSaveReopenAndSchema",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreLifecycleTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	const FGuid Session1 = FGuid::NewGuid();
	const FGuid Session2 = FGuid::NewGuid();

	FCalProgress SavedState;
	FCalCheckpoint SavedCheckpoint;

	{
		FCalyxProfileStore Store(TempDb.Path);

		// 1. Open empty local slot 1.
		FCalSaveResult OpenRes;
		bool bOpenCalledOnGameThread = false;
		Store.Open(1, Session1, [&](FCalSaveResult Res)
		{
			bOpenCalledOnGameThread = IsInGameThread();
			OpenRes = MoveTemp(Res);
		});
		Store.Flush();

		TestTrue(TEXT("Open callback ran on game thread"), bOpenCalledOnGameThread);
		TestTrue(TEXT("Open empty slot succeeded"), OpenRes.bOk);
		TestFalse(TEXT("Empty slot reports bExists=false"), OpenRes.bExists);

		// Verify WAL mode, schema version 3, normalized tables, and hashed session token (raw Guid never persisted).
		TestEqual(TEXT("SQLite journal_mode is WAL"), QueryScalarString(TempDb.Path, TEXT("PRAGMA journal_mode;")).ToLower(), FString(TEXT("wal")));
		TestEqual(TEXT("Fresh DB schema user_version is 7"), QueryScalarInt(TempDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(7));
		static const TCHAR* RequiredTables[] = {
			TEXT("accounts"), TEXT("sessions"), TEXT("characters"),
			TEXT("weapon_mastery"), TEXT("professions"), TEXT("items"),
			TEXT("grant_receipts"), TEXT("audit_log"), TEXT("journals"), TEXT("journal_jobs"), TEXT("world_state"),
			TEXT("town_projects"), TEXT("town_gifts")
		};
		for (const TCHAR* Table : RequiredTables)
		{
			const FString Sql = FString::Printf(TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='%s';"), Table);
			TestEqual(FString::Printf(TEXT("Table '%s' exists"), Table), QueryScalarInt(TempDb.Path, *Sql), static_cast<int64>(1));
		}
		const FString StoredDigest = QueryScalarString(TempDb.Path, TEXT("SELECT token_digest FROM sessions LIMIT 1;"));
		TestEqual(TEXT("Session digest is 64-char BLAKE3 hex"), StoredDigest.Len(), 64);
		TestFalse(TEXT("Raw session Guid is never stored in sessions"), StoredDigest.Contains(Session1.ToString(EGuidFormats::Digits)));

		// 2. Create fresh character on slot 1: must store 5 mastery tracks and ONLY the 2 starter weapons.
		const FCalProgress Initial = CalyxGear::Starter(TEXT("Rowan"), MakeDistinctLook());
		FCalSaveResult CreateRes;
		Store.Create(1, Session1, Initial, [&](FCalSaveResult Res) { CreateRes = MoveTemp(Res); });
		Store.Flush();

		TestTrue(TEXT("Create succeeded"), CreateRes.bOk);
		TestTrue(TEXT("Create sets bExists"), CreateRes.bExists);
		TestFalse(TEXT("Create sets bDuplicate=false"), CreateRes.bDuplicate);
		TestEqual(TEXT("Created revision is 1"), CreateRes.State.Revision, 1);
		TestTrue(TEXT("Created state matches starter"), CreateRes.State == Initial);
		TestEqual(TEXT("Fresh character has all 5 mastery rows"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM weapon_mastery WHERE character_id = 'local_char_01';")),
			static_cast<int64>(5));
		TestEqual(TEXT("Fresh character has only 2 weapon items until armory selection"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM items WHERE owner_id = 'local_char_01' AND template_id IN (1, 2, 18, 19, 20);")),
			static_cast<int64>(2));
		TestEqual(TEXT("Fresh character has zero Part 8 weapon items before selection"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM items WHERE owner_id = 'local_char_01' AND template_id IN (18, 19, 20);")),
			static_cast<int64>(0));

		// 3. Duplicate create on the same slot fails with bDuplicate=true.
		FCalSaveResult DupSlotCreate;
		Store.Create(1, Session1, Initial, [&](FCalSaveResult Res) { DupSlotCreate = MoveTemp(Res); });
		Store.Flush();
		TestFalse(TEXT("Duplicate create on same slot rejected"), DupSlotCreate.bOk);
		TestTrue(TEXT("Duplicate create reports bExists"), DupSlotCreate.bExists);
		TestTrue(TEXT("Duplicate create reports bDuplicate"), DupSlotCreate.bDuplicate);

		// 4. Duplicate normalized name on another slot fails with bDuplicate=true.
		FCalSaveResult OpenSlot2;
		Store.Open(2, Session2, [&](FCalSaveResult Res) { OpenSlot2 = MoveTemp(Res); });
		FCalProgress DupNameChar = CalyxGear::Starter(TEXT("  ROWAN  "), FCalLook{});
		FCalSaveResult DupNameCreate;
		Store.Create(2, Session2, DupNameChar, [&](FCalSaveResult Res) { DupNameCreate = MoveTemp(Res); });
		Store.Flush();
		TestTrue(TEXT("Slot 2 open succeeded"), OpenSlot2.bOk);
		TestFalse(TEXT("Duplicate normalized name across slots rejected"), DupNameCreate.bOk);
		TestTrue(TEXT("Duplicate normalized name reports bDuplicate"), DupNameCreate.bDuplicate);

		// 5. Commit award + equipment swap + coil socket + checkpoint.
		FCalProgress Candidate = CreateRes.State;
		FString GearErr;
		TestTrue(TEXT("Award bellow_bull succeeded"), CalyxGear::Award(Candidate, TEXT("bellow_bull"), 2, false, GearErr));
		TestTrue(TEXT("Equip + coil socket mutation succeeded"), AddValidEquipAndCoilMutation(Candidate));
		Candidate.Shards += 25;
		Candidate.BowXP += 40;

		FCalSaveResult CommitRes;
		Store.Commit(1, Session1, Candidate, TEXT("award"), TEXT("bellow_bull:run1"), [&](FCalSaveResult Res) { CommitRes = MoveTemp(Res); });

		SavedCheckpoint.At = FVector(-620.5, 140.25, 112.75);
		SavedCheckpoint.Hp = 88;
		SavedCheckpoint.Stamina = 64.5f;
		SavedCheckpoint.bSecondary = true;
		SavedCheckpoint.Sequence = 1;

		FCalSaveResult CpRes;
		Store.Checkpoint(1, Session1, SavedCheckpoint, [&](FCalSaveResult Res) { CpRes = MoveTemp(Res); });

		FCalSaveResult CloseRes;
		Store.Close(1, Session1, [&](FCalSaveResult Res) { CloseRes = MoveTemp(Res); });
		Store.Close(2, Session2);
		Store.Flush();

		TestTrue(TEXT("Commit succeeded"), CommitRes.bOk);
		TestFalse(TEXT("Fresh grant not duplicate"), CommitRes.bDuplicate);
		TestEqual(TEXT("Commit incremented revision to 2"), CommitRes.State.Revision, 2);
		TestTrue(TEXT("Checkpoint succeeded"), CpRes.bOk);
		TestTrue(TEXT("Close succeeded"), CloseRes.bOk);
		SavedState = CommitRes.State;
	}

	// 6. Reopen on a fresh store instance (simulated exit/reopen) and verify lossless round-trip.
	{
		FCalyxProfileStore ReopenedStore(TempDb.Path);
		const FGuid Session3 = FGuid::NewGuid();
		FCalSaveResult ReopenRes;
		ReopenedStore.Open(1, Session3, [&](FCalSaveResult Res) { ReopenRes = MoveTemp(Res); });
		ReopenedStore.Flush();

		TestTrue(TEXT("Reopen succeeded"), ReopenRes.bOk);
		TestTrue(TEXT("Reopen found existing character"), ReopenRes.bExists);
		TestTrue(TEXT("Reopened FCalProgress equals saved state exactly"), ReopenRes.State == SavedState);
		TestTrue(TEXT("Reopened checkpoint position matches"), ReopenRes.Checkpoint.At.Equals(SavedCheckpoint.At, 1e-4));
		TestEqual(TEXT("Reopened checkpoint HP matches"), ReopenRes.Checkpoint.Hp, SavedCheckpoint.Hp);
		TestEqual(TEXT("Reopened checkpoint stamina matches"), ReopenRes.Checkpoint.Stamina, SavedCheckpoint.Stamina, 1e-4f);
		TestEqual(TEXT("Reopened checkpoint active slot matches"), ReopenRes.Checkpoint.bSecondary, SavedCheckpoint.bSecondary);
		TestEqual(TEXT("Reopened checkpoint sequence matches"), ReopenRes.Checkpoint.Sequence, SavedCheckpoint.Sequence);
		TestEqual(TEXT("Audit log has create + commit rows"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM audit_log;")), static_cast<int64>(2));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreOrderingRetriesAndRevisionsTest,
	"Calyx.ProfileStore.AsyncOrderRetriesAndStaleRevisions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreOrderingRetriesAndRevisionsTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	FCalyxProfileStore Store(TempDb.Path);
	const FGuid Session = FGuid::NewGuid();

	// 1. Enqueue multiple dependent async operations without intermediate Flush and verify strict FIFO ordering on GameThread.
	TArray<int32> Order;
	bool bAllGameThread = true;
	auto Record = [&](int32 Tag)
	{
		bAllGameThread &= IsInGameThread();
		Order.Add(Tag);
	};

	FCalProgress Starter = CalyxGear::Starter(TEXT("Sera Vale"), FCalLook{});
	FCalProgress Rev2Candidate = Starter;
	Rev2Candidate.Shards += 10;
	FCalProgress Rev3Candidate = Rev2Candidate;
	Rev3Candidate.Revision = 2;
	Rev3Candidate.Salvage += 5;

	FCalCheckpoint Cp1;
	Cp1.At = FVector(-900.0, 20.0, 95.0);
	Cp1.Sequence = 1;
	FCalCheckpoint Cp2 = Cp1;
	Cp2.At = FVector(-850.0, 40.0, 95.0);
	Cp2.Sequence = 2;

	FCalSaveResult LastCommit;
	Store.Open(1, Session, [&](FCalSaveResult Res) { Record(0); TestTrue(TEXT("Burst Open ok"), Res.bOk); });
	Store.Create(1, Session, Starter, [&](FCalSaveResult Res) { Record(1); TestTrue(TEXT("Burst Create ok"), Res.bOk); });
	Store.Commit(1, Session, Rev2Candidate, TEXT("style"), TEXT(""), [&](FCalSaveResult Res)
	{
		Record(2);
		TestTrue(TEXT("Burst Commit 1->2 ok"), Res.bOk && Res.State.Revision == 2);
	});
	Store.Commit(1, Session, Rev3Candidate, TEXT("style"), TEXT(""), [&](FCalSaveResult Res)
	{
		Record(3);
		LastCommit = MoveTemp(Res);
	});
	Store.Checkpoint(1, Session, Cp1, [&](FCalSaveResult Res) { Record(4); TestTrue(TEXT("Burst Cp1 ok"), Res.bOk); });
	Store.Checkpoint(1, Session, Cp2, [&](FCalSaveResult Res) { Record(5); TestTrue(TEXT("Burst Cp2 ok"), Res.bOk); });
	Store.Flush();

	TestTrue(TEXT("All burst callbacks ran on game thread"), bAllGameThread);
	TestEqual(TEXT("All 6 burst callbacks executed"), Order.Num(), 6);
	for (int32 i = 0; i < Order.Num(); ++i)
	{
		TestEqual(TEXT("Strict FIFO callback order"), Order[i], i);
	}
	TestTrue(TEXT("Burst Commit 2->3 succeeded"), LastCommit.bOk && LastCommit.State.Revision == 3);

	// 2. Drop action with empty GrantKey is rejected.
	FCalProgress DropCandidate = LastCommit.State;
	FString GearErr;
	TestTrue(TEXT("Award hound succeeded"), CalyxGear::Award(DropCandidate, TEXT("hound"), 1, false, GearErr));
	FCalSaveResult MissingKeyRes;
	Store.Commit(1, Session, DropCandidate, TEXT("award"), TEXT(""), [&](FCalSaveResult Res) { MissingKeyRes = MoveTemp(Res); });
	Store.Flush();
	TestFalse(TEXT("Drop action without GrantKey rejected"), MissingKeyRes.bOk);

	// 3. First idempotent grant commits cleanly (revision 3 -> 4).
	FCalSaveResult Grant1;
	Store.Commit(1, Session, DropCandidate, TEXT("award"), TEXT("hound_enc:7"), [&](FCalSaveResult Res) { Grant1 = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Initial grant succeeded"), Grant1.bOk);
	TestFalse(TEXT("Initial grant bDuplicate=false"), Grant1.bDuplicate);
	TestEqual(TEXT("Initial grant advanced revision to 4"), Grant1.State.Revision, 4);
	const int64 AuditAfterGrant = QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM audit_log;"));

	// 4. Retry with stale pre-commit revision (revision 3) returns current state + bDuplicate=true without doubling rewards.
	FCalSaveResult RetryStaleRev;
	Store.Commit(1, Session, DropCandidate, TEXT("award"), TEXT("hound_enc:7"), [&](FCalSaveResult Res) { RetryStaleRev = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Retry grant with pre-commit revision succeeded"), RetryStaleRev.bOk);
	TestTrue(TEXT("Retry grant reports bDuplicate=true"), RetryStaleRev.bDuplicate);
	TestTrue(TEXT("Retry grant returned exact committed state"), RetryStaleRev.State == Grant1.State);
	TestEqual(TEXT("Retry grant wrote no extra audit row"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM audit_log;")), AuditAfterGrant);

	// 5. Retry with current revision (revision 4) also returns bDuplicate=true without mutating state.
	FCalProgress RetryCurrentCand = Grant1.State;
	RetryCurrentCand.Salvage += 99;
	FCalSaveResult RetryCurrentRev;
	Store.Commit(1, Session, RetryCurrentCand, TEXT("award"), TEXT("hound_enc:7"), [&](FCalSaveResult Res) { RetryCurrentRev = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Retry grant with current revision succeeded"), RetryCurrentRev.bOk);
	TestTrue(TEXT("Retry grant with current revision reports bDuplicate=true"), RetryCurrentRev.bDuplicate);
	TestTrue(TEXT("Retry grant did not apply duplicate candidate delta"), RetryCurrentRev.State == Grant1.State);
	TestEqual(TEXT("Retry grant wrote no extra audit row"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM audit_log;")), AuditAfterGrant);

	// 6. Stale revision and future revision on normal commits fail with conflict and leave DB untouched.
	FCalProgress StaleCandidate = Grant1.State;
	StaleCandidate.Revision = 2;
	StaleCandidate.Shards += 500;
	FCalSaveResult StaleRes;
	Store.Commit(1, Session, StaleCandidate, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { StaleRes = MoveTemp(Res); });

	FCalProgress FutureCandidate = Grant1.State;
	FutureCandidate.Revision = 9;
	FutureCandidate.Shards += 500;
	FCalSaveResult FutureRes;
	Store.Commit(1, Session, FutureCandidate, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { FutureRes = MoveTemp(Res); });
	Store.Flush();

	TestFalse(TEXT("Stale revision commit rejected"), StaleRes.bOk);
	TestTrue(TEXT("Stale revision returns current state"), StaleRes.bExists && StaleRes.State == Grant1.State);
	TestFalse(TEXT("Future revision commit rejected"), FutureRes.bOk);
	TestTrue(TEXT("Future revision returns current state"), FutureRes.bExists && FutureRes.State == Grant1.State);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreLanesRestartAndSessionTest,
	"Calyx.ProfileStore.LanesStaleCheckpointRestartAndSessions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreLanesRestartAndSessionTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	const FGuid SessionA = FGuid::NewGuid();
	const FGuid SessionB = FGuid::NewGuid();
	const FGuid SessionC = FGuid::NewGuid();

	FCalProgress ExpectedAfterRestart;
	FCalCheckpoint ExpectedCpAfterRestart;

	{
		FCalyxProfileStore Store(TempDb.Path);
		FCalProgress Starter = CalyxGear::Starter(TEXT("Toren"), FCalLook{});

		FCalSaveResult OpenA, CreateA;
		Store.Open(1, SessionA, [&](FCalSaveResult Res) { OpenA = MoveTemp(Res); });
		Store.Create(1, SessionA, Starter, [&](FCalSaveResult Res) { CreateA = MoveTemp(Res); });
		Store.Flush();
		TestTrue(TEXT("OpenA + CreateA ok"), OpenA.bOk && CreateA.bOk);

		// Active slot lock: another session cannot open slot 1 while SessionA holds it.
		FCalSaveResult StealOpen, WrongCommit, WrongCp, WrongClose;
		Store.Open(1, SessionB, [&](FCalSaveResult Res) { StealOpen = MoveTemp(Res); });
		Store.Commit(1, SessionB, CreateA.State, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { WrongCommit = MoveTemp(Res); });
		FCalCheckpoint CpAttempt;
		CpAttempt.Sequence = 1;
		Store.Checkpoint(1, SessionB, CpAttempt, [&](FCalSaveResult Res) { WrongCp = MoveTemp(Res); });
		Store.Close(1, SessionB, [&](FCalSaveResult Res) { WrongClose = MoveTemp(Res); });
		Store.Flush();

		TestFalse(TEXT("Second session cannot steal locked slot"), StealOpen.bOk);
		TestFalse(TEXT("Wrong session cannot commit"), WrongCommit.bOk);
		TestFalse(TEXT("Wrong session cannot checkpoint"), WrongCp.bOk);
		TestFalse(TEXT("Wrong session cannot close active session"), WrongClose.bOk);

		// Lane separation + stale checkpoint rejection.
		FCalCheckpoint Cp1;
		Cp1.At = FVector(-700.0, 50.0, 100.0);
		Cp1.Hp = 90;
		Cp1.Stamina = 80.0f;
		Cp1.bSecondary = true;
		Cp1.Sequence = 1;

		FCalSaveResult Cp1Res;
		Store.Checkpoint(1, SessionA, Cp1, [&](FCalSaveResult Res) { Cp1Res = MoveTemp(Res); });

		FCalProgress LaneBCand = CreateA.State;
		LaneBCand.Shards += 40;
		LaneBCand.Salvage += 12;
		FCalSaveResult CommitRes;
		Store.Commit(1, SessionA, LaneBCand, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { CommitRes = MoveTemp(Res); });

		FCalCheckpoint Cp2 = Cp1;
		Cp2.At = FVector(-500.0, -80.0, 105.0);
		Cp2.Hp = 75;
		Cp2.Sequence = 2;
		FCalSaveResult Cp2Res;
		Store.Checkpoint(1, SessionA, Cp2, [&](FCalSaveResult Res) { Cp2Res = MoveTemp(Res); });

		// Stale seq=1, duplicate seq=2, zero seq=0 must all be rejected and leave Cp2 + Lane B intact.
		FCalCheckpoint StaleCp = Cp1;
		StaleCp.At = FVector(1234.0, 5678.0, 999.0);
		StaleCp.Hp = 10;
		StaleCp.Sequence = 1;
		FCalSaveResult StaleCpRes, DupCpRes, ZeroCpRes;
		Store.Checkpoint(1, SessionA, StaleCp, [&](FCalSaveResult Res) { StaleCpRes = MoveTemp(Res); });
		Store.Checkpoint(1, SessionA, Cp2, [&](FCalSaveResult Res) { DupCpRes = MoveTemp(Res); });
		FCalCheckpoint ZeroCp = Cp1;
		ZeroCp.Sequence = 0;
		Store.Checkpoint(1, SessionA, ZeroCp, [&](FCalSaveResult Res) { ZeroCpRes = MoveTemp(Res); });
		Store.Flush();

		TestTrue(TEXT("Cp1 ok and did not bump Lane B revision"), Cp1Res.bOk && Cp1Res.State.Revision == 1);
		TestTrue(TEXT("Lane B commit ok and preserved Cp1"), CommitRes.bOk && CommitRes.State.Revision == 2 && CommitRes.Checkpoint.Sequence == 1);
		TestTrue(TEXT("Cp2 ok and preserved Lane B revision=2"), Cp2Res.bOk && Cp2Res.State.Revision == 2 && Cp2Res.State.Shards == 40);
		TestFalse(TEXT("Stale checkpoint seq=1 rejected"), StaleCpRes.bOk);
		TestEqual(TEXT("Stale checkpoint did not overwrite Cp2"), StaleCpRes.Checkpoint.Sequence, static_cast<int64>(2));
		TestFalse(TEXT("Duplicate checkpoint seq=2 rejected"), DupCpRes.bOk);
		TestFalse(TEXT("Zero checkpoint seq=0 rejected"), ZeroCpRes.bOk);

		// Close SessionA -> SessionA can no longer write or be reused; SessionB can now open.
		FCalSaveResult CloseA, PostCloseCommit, ReuseA, OpenB;
		Store.Close(1, SessionA, [&](FCalSaveResult Res) { CloseA = MoveTemp(Res); });
		Store.Commit(1, SessionA, CommitRes.State, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { PostCloseCommit = MoveTemp(Res); });
		Store.Open(1, SessionA, [&](FCalSaveResult Res) { ReuseA = MoveTemp(Res); });
		Store.Open(1, SessionB, [&](FCalSaveResult Res) { OpenB = MoveTemp(Res); });
		Store.Flush();

		TestTrue(TEXT("Close SessionA succeeded"), CloseA.bOk);
		TestFalse(TEXT("Closed SessionA cannot commit"), PostCloseCommit.bOk);
		TestFalse(TEXT("Revoked SessionA cannot be reused in Open"), ReuseA.bOk);
		TestTrue(TEXT("Fresh SessionB opened slot after Close"), OpenB.bOk && OpenB.bExists);

		// Queue final commit + checkpoint and destroy Store WITHOUT calling Flush or Close
		// (verifies destruction drains outstanding DB writes without deadlock and simulates abrupt server restart).
		ExpectedAfterRestart = OpenB.State;
		ExpectedAfterRestart.Shards += 77;
		ExpectedCpAfterRestart = Cp2;
		ExpectedCpAfterRestart.At = FVector(-410.0, 220.0, 98.0);
		ExpectedCpAfterRestart.Hp = 95;
		ExpectedCpAfterRestart.Sequence = 3;

		Store.Commit(1, SessionB, ExpectedAfterRestart, TEXT("style"), TEXT(""), {});
		Store.Checkpoint(1, SessionB, ExpectedCpAfterRestart, {});
		ExpectedAfterRestart.Revision += 1;
	} // Destructor drains queued Commit + Checkpoint and closes SQLite cleanly.

	// Simulated server restart: fresh store revokes lingering SessionB on boot, accepts SessionC, preserves all writes.
	{
		FCalyxProfileStore Restarted(TempDb.Path);

		FCalSaveResult OldSessCommit, OldSessOpen, NewSessOpen;
		Restarted.Commit(1, SessionB, ExpectedAfterRestart, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { OldSessCommit = MoveTemp(Res); });
		Restarted.Open(1, SessionB, [&](FCalSaveResult Res) { OldSessOpen = MoveTemp(Res); });
		Restarted.Open(1, SessionC, [&](FCalSaveResult Res) { NewSessOpen = MoveTemp(Res); });
		Restarted.Flush();

		TestFalse(TEXT("Pre-restart session cannot commit after restart"), OldSessCommit.bOk);
		TestFalse(TEXT("Pre-restart session cannot be reused after restart"), OldSessOpen.bOk);
		TestTrue(TEXT("New session opens slot cleanly after restart"), NewSessOpen.bOk && NewSessOpen.bExists);
		TestTrue(TEXT("Destructor-drained commit persisted across restart"), NewSessOpen.State == ExpectedAfterRestart);
		TestEqual(TEXT("Destructor-drained checkpoint persisted across restart"), NewSessOpen.Checkpoint.Sequence, static_cast<int64>(3));
		TestTrue(TEXT("Checkpoint coords persisted across restart"), NewSessOpen.Checkpoint.At.Equals(ExpectedCpAfterRestart.At, 1e-4));

		// Stale checkpoint from before restart rejected; advancing sequence accepted.
		FCalCheckpoint PreRestartCp = ExpectedCpAfterRestart;
		PreRestartCp.Sequence = 2;
		FCalCheckpoint NextCp = ExpectedCpAfterRestart;
		NextCp.Sequence = 4;

		FCalSaveResult StaleAfterRestart, NextAfterRestart;
		Restarted.Checkpoint(1, SessionC, PreRestartCp, [&](FCalSaveResult Res) { StaleAfterRestart = MoveTemp(Res); });
		Restarted.Checkpoint(1, SessionC, NextCp, [&](FCalSaveResult Res) { NextAfterRestart = MoveTemp(Res); });
		Restarted.Flush();

		TestFalse(TEXT("Stale checkpoint seq=2 rejected after restart"), StaleAfterRestart.bOk);
		TestTrue(TEXT("Monotonic checkpoint seq=4 accepted after restart"), NextAfterRestart.bOk);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreSlotSeparationAndValidationTest,
	"Calyx.ProfileStore.SlotSeparationAndInvalidStateRejection",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreSlotSeparationAndValidationTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	FCalyxProfileStore Store(TempDb.Path);

	const FGuid Sess1 = FGuid::NewGuid();
	const FGuid Sess2 = FGuid::NewGuid();

	// 1. Reject invalid slots and invalid session Guid.
	FCalSaveResult BadSlot0, BadSlot21, BadGuid;
	Store.Open(0, Sess1, [&](FCalSaveResult Res) { BadSlot0 = MoveTemp(Res); });
	Store.Open(21, Sess1, [&](FCalSaveResult Res) { BadSlot21 = MoveTemp(Res); });
	Store.Open(1, FGuid(), [&](FCalSaveResult Res) { BadGuid = MoveTemp(Res); });
	Store.Flush();
	TestFalse(TEXT("Slot 0 rejected"), BadSlot0.bOk);
	TestFalse(TEXT("Slot 21 rejected"), BadSlot21.bOk);
	TestFalse(TEXT("Invalid FGuid rejected"), BadGuid.bOk);

	// 2. Open and create independent characters in Slot 1 and Slot 2.
	FCalSaveResult Create1, Create2;
	Store.Open(1, Sess1, {});
	Store.Open(2, Sess2, {});
	Store.Create(1, Sess1, CalyxGear::Starter(TEXT("Kaelen"), FCalLook{}), [&](FCalSaveResult Res) { Create1 = MoveTemp(Res); });
	Store.Create(2, Sess2, CalyxGear::Starter(TEXT("Lyra"), MakeDistinctLook()), [&](FCalSaveResult Res) { Create2 = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Slot 1 & Slot 2 created independently"), Create1.bOk && Create2.bOk);

	// 3. Per-character idempotent grant: BOTH Slot 1 and Slot 2 can claim the exact same encounter GrantKey.
	FCalProgress Drop1 = Create1.State;
	FCalProgress Drop2 = Create2.State;
	FString GearErr;
	TestTrue(TEXT("Award Slot 1"), CalyxGear::Award(Drop1, TEXT("fanear"), 1, false, GearErr));
	TestTrue(TEXT("Award Slot 2"), CalyxGear::Award(Drop2, TEXT("fanear"), 2, true, GearErr));

	FCalSaveResult Grant1, Grant2;
	Store.Commit(1, Sess1, Drop1, TEXT("award"), TEXT("shared_fanear:1"), [&](FCalSaveResult Res) { Grant1 = MoveTemp(Res); });
	Store.Commit(2, Sess2, Drop2, TEXT("award"), TEXT("shared_fanear:1"), [&](FCalSaveResult Res) { Grant2 = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Slot 1 claimed shared_fanear:1"), Grant1.bOk && !Grant1.bDuplicate);
	TestTrue(TEXT("Slot 2 independently claimed shared_fanear:1"), Grant2.bOk && !Grant2.bDuplicate);

	// 4. Cross-slot item UUID collision rejected atomically (Slot 2 cannot steal Slot 1's item UUID).
	if (Grant1.State.Items.Num() > 0)
	{
		FCalProgress StealUuid = Grant2.State;
		FCalItemRow Stolen;
		Stolen.Id = Grant1.State.Items[0].Id;
		Stolen.Kind = ECalItem::HealingSalve;
		Stolen.Equipped = ECalSlot::None;
		Stolen.Quantity = 1;
		StealUuid.Items.Add(Stolen);

		FCalSaveResult StealRes;
		Store.Commit(2, Sess2, StealUuid, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { StealRes = MoveTemp(Res); });
		Store.Flush();
		TestFalse(TEXT("Cross-slot duplicate item UUID rejected"), StealRes.bOk);
	}

	// 5. Invalid candidate states rejected without altering DB state.
	auto TestRejectState = [&](const TCHAR* Label, TFunctionRef<void(FCalProgress&)> Corrupt)
	{
		FCalProgress Bad = Grant1.State;
		Corrupt(Bad);
		FCalSaveResult Res;
		Store.Commit(1, Sess1, Bad, TEXT("style"), TEXT(""), [&](FCalSaveResult R) { Res = MoveTemp(R); });
		Store.Flush();
		TestFalse(Label, Res.bOk);
	};

	TestRejectState(TEXT("Negative XP rejected"), [](FCalProgress& S) { S.XP = -5; });
	TestRejectState(TEXT("Negative MaulXP rejected"), [](FCalProgress& S) { S.MaulXP = -1; });
	TestRejectState(TEXT("Negative PulseXP rejected"), [](FCalProgress& S) { S.PulseXP = -1; });
	TestRejectState(TEXT("Negative MenderXP rejected"), [](FCalProgress& S) { S.MenderXP = -1; });
	TestRejectState(TEXT("Negative Shards rejected"), [](FCalProgress& S) { S.Shards = -1; });
	TestRejectState(TEXT("Invalid Look build rejected"), [](FCalProgress& S) { S.Look.Build = 99; });
	TestRejectState(TEXT("Empty Name rejected"), [](FCalProgress& S) { S.Name.Empty(); });
	TestRejectState(TEXT("Wrong slot equip rejected"), [](FCalProgress& S)
	{
		FCalItemRow BadRow;
		BadRow.Id = FGuid::NewGuid();
		BadRow.Kind = ECalItem::ReedCrown;
		BadRow.Equipped = ECalSlot::Chest; // ReedCrown is Head, not Chest
		S.Items.Add(BadRow);
	});
	TestRejectState(TEXT("Weapon equipped in armor slot rejected"), [](FCalProgress& S)
	{
		FCalItemRow BadWeapon;
		BadWeapon.Id = FGuid::NewGuid();
		BadWeapon.Kind = ECalItem::ShockMaul;
		BadWeapon.Equipped = ECalSlot::Head;
		S.Items.Add(BadWeapon);
	});
	TestRejectState(TEXT("Non-weapon equipped in Primary weapon slot rejected"), [](FCalProgress& S)
	{
		for (FCalItemRow& Row : S.Items)
		{
			if (Row.Equipped == ECalSlot::Primary)
			{
				Row.Kind = ECalItem::ReedCrown;
				break;
			}
		}
	});
	TestRejectState(TEXT("Duplicate weapon kind in Primary and Secondary rejected"), [](FCalProgress& S)
	{
		for (FCalItemRow& Row : S.Items)
		{
			if (Row.Equipped == ECalSlot::Secondary)
			{
				Row.Kind = ECalItem::ArcSpear;
				break;
			}
		}
	});
	TestRejectState(TEXT("Duplicate equipped slot rejected"), [](FCalProgress& S)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			FCalItemRow Crown;
			Crown.Id = FGuid::NewGuid();
			Crown.Kind = ECalItem::ReedCrown;
			Crown.Equipped = ECalSlot::Head;
			S.Items.Add(Crown);
		}
	});
	TestRejectState(TEXT("Non-coil socketed rejected"), [](FCalProgress& S)
	{
		for (FCalItemRow& Row : S.Items)
		{
			if (CalyxGear::Info(Row.Kind).Sockets > 0)
			{
				Row.Coils.Add(ECalItem::HealingSalve);
				break;
			}
		}
	});
	TestRejectState(TEXT("Duplicate item Guid within candidate rejected"), [](FCalProgress& S)
	{
		if (S.Items.Num() > 0)
		{
			FCalItemRow Dup = S.Items[0];
			Dup.Equipped = ECalSlot::None;
			S.Items.Add(Dup);
		}
	});
	TestRejectState(TEXT("Bag overflow rejected"), [](FCalProgress& S)
	{
		for (int32 i = 0; i <= CalyxGear::BagSize; ++i)
		{
			FCalItemRow Extra;
			Extra.Id = FGuid::NewGuid();
			Extra.Kind = ECalItem::ReedCrown;
			Extra.Equipped = ECalSlot::None;
			S.Items.Add(Extra);
		}
	});

	// Invalid checkpoints rejected.
	FCalCheckpoint BadCpNaN;
	BadCpNaN.At = FVector(std::numeric_limits<double>::quiet_NaN(), 0.0, 95.0);
	BadCpNaN.Sequence = 1;
	FCalCheckpoint BadCpInf;
	BadCpInf.At = FVector(0.0, std::numeric_limits<double>::infinity(), 95.0);
	BadCpInf.Sequence = 1;
	FCalCheckpoint BadCpHp;
	BadCpHp.Hp = -10;
	BadCpHp.Sequence = 1;

	FCalSaveResult BadCp1, BadCp2, BadCp3;
	Store.Checkpoint(1, Sess1, BadCpNaN, [&](FCalSaveResult Res) { BadCp1 = MoveTemp(Res); });
	Store.Checkpoint(1, Sess1, BadCpInf, [&](FCalSaveResult Res) { BadCp2 = MoveTemp(Res); });
	Store.Checkpoint(1, Sess1, BadCpHp, [&](FCalSaveResult Res) { BadCp3 = MoveTemp(Res); });
	Store.Flush();
	TestFalse(TEXT("NaN checkpoint rejected"), BadCp1.bOk);
	TestFalse(TEXT("Infinite checkpoint rejected"), BadCp2.bOk);
	TestFalse(TEXT("Negative HP checkpoint rejected"), BadCp3.bOk);

	// Verify Slot 1 state is completely intact after all rejected mutations.
	FCalSaveResult VerifySlot1;
	Store.Open(1, Sess1, [&](FCalSaveResult Res) { VerifySlot1 = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Slot 1 state untouched after rejected mutations"), VerifySlot1.bOk && VerifySlot1.State == Grant1.State);

	// Closing Slot 1 does not affect Slot 2.
	Store.Close(1, Sess1);
	FCalCheckpoint Slot2Cp;
	Slot2Cp.Sequence = 1;
	FCalSaveResult Slot2CpRes;
	Store.Checkpoint(2, Sess2, Slot2Cp, [&](FCalSaveResult Res) { Slot2CpRes = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Slot 2 remains active after Slot 1 closes"), Slot2CpRes.bOk);

	// Invalid database path fails cleanly without hanging.
	{
		FCalyxProfileStore BadStore(TEXT("   "));
		FCalSaveResult BadPathRes;
		BadStore.Open(1, FGuid::NewGuid(), [&](FCalSaveResult Res) { BadPathRes = MoveTemp(Res); });
		BadStore.Flush();
		TestFalse(TEXT("Invalid whitespace DB path fails cleanly"), BadPathRes.bOk);
		TestEqual(TEXT("The request returned the specific path error"), BadPathRes.Error, FString(TEXT("Invalid profile database path")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreRollbackAndBusyTest,
	"Calyx.ProfileStore.AtomicRollbackAndBusyHandling",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreRollbackAndBusyTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	const FGuid Session = FGuid::NewGuid();
	FCalyxProfileStore Store(TempDb.Path);

	FCalSaveResult OpenRes;
	Store.Open(1, Session, [&](FCalSaveResult Res) { OpenRes = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Open succeeded"), OpenRes.bOk);

	auto InjectFailAuditTrigger = [&]() -> bool
	{
		FCalSqlDatabase Db;
		if (!Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite))
		{
			return false;
		}
		const bool bOk = ExecRawSql(Db,
			TEXT("CREATE TRIGGER cal_test_fail_audit BEFORE INSERT ON audit_log ")
			TEXT("BEGIN SELECT RAISE(ABORT, 'injected_audit_failure'); END;"));
		Db.Close();
		return bOk;
	};

	auto DropFailAuditTrigger = [&]() -> bool
	{
		FCalSqlDatabase Db;
		if (!Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite))
		{
			return false;
		}
		const bool bOk = ExecRawSql(Db, TEXT("DROP TRIGGER IF EXISTS cal_test_fail_audit;"));
		Db.Close();
		return bOk;
	};

	// 1. Mid-transaction rollback on Create (audit_log is the final write inside BEGIN IMMEDIATE).
	TestTrue(TEXT("Injected audit failure trigger for Create"), InjectFailAuditTrigger());
	const FCalProgress Initial = CalyxGear::Starter(TEXT("Maren"), MakeDistinctLook());
	FCalSaveResult FailedCreate;
	Store.Create(1, Session, Initial, [&](FCalSaveResult Res) { FailedCreate = MoveTemp(Res); });
	Store.Flush();

	TestFalse(TEXT("Create failed when audit_log trigger aborted"), FailedCreate.bOk);
	TestEqual(TEXT("Create rollback left 0 characters"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM characters;")), static_cast<int64>(0));
	TestEqual(TEXT("Create rollback left 0 items"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM items;")), static_cast<int64>(0));
	TestEqual(TEXT("Create rollback left 0 mastery rows"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM weapon_mastery;")), static_cast<int64>(0));

	TestTrue(TEXT("Dropped trigger after Create rollback"), DropFailAuditTrigger());
	FCalSaveResult RetryCreate;
	Store.Create(1, Session, Initial, [&](FCalSaveResult Res) { RetryCreate = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Create retry succeeded after rollback"), RetryCreate.bOk && RetryCreate.State.Revision == 1);

	// 2. Mid-transaction rollback on Commit (characters, mastery, items, grant_receipts all roll back together).
	TestTrue(TEXT("Injected audit failure trigger for Commit"), InjectFailAuditTrigger());
	FCalProgress Candidate = RetryCreate.State;
	FString GearErr;
	TestTrue(TEXT("Award sower succeeded"), CalyxGear::Award(Candidate, TEXT("sower"), 2, true, GearErr));
	TestTrue(TEXT("Equip + coil mutation succeeded"), AddValidEquipAndCoilMutation(Candidate));

	FCalSaveResult FailedCommit;
	Store.Commit(1, Session, Candidate, TEXT("award"), TEXT("rollback_grant:1"), [&](FCalSaveResult Res) { FailedCommit = MoveTemp(Res); });
	Store.Flush();

	TestFalse(TEXT("Commit failed when audit_log trigger aborted"), FailedCommit.bOk);
	TestEqual(TEXT("Commit rollback preserved revision=1"), QueryScalarInt(TempDb.Path, TEXT("SELECT revision FROM characters;")), static_cast<int64>(1));
	TestEqual(TEXT("Commit rollback left 0 grant_receipts"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM grant_receipts;")), static_cast<int64>(0));
	TestEqual(TEXT("Commit rollback preserved item count"), QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM items;")), static_cast<int64>(RetryCreate.State.Items.Num()));

	TestTrue(TEXT("Dropped trigger after Commit rollback"), DropFailAuditTrigger());
	FCalSaveResult RetryCommit;
	Store.Commit(1, Session, Candidate, TEXT("award"), TEXT("rollback_grant:1"), [&](FCalSaveResult Res) { RetryCommit = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Rolled-back grant key retried cleanly as fresh commit"), RetryCommit.bOk && !RetryCommit.bDuplicate && RetryCommit.State.Revision == 2);

	// 3. Real SQLITE_BUSY handling under an external exclusive lock.
	struct FScopedLockDb
	{
		FCalSqlDatabase Db;
		bool bLocked = false;
		~FScopedLockDb()
		{
			if (Db.IsValid())
			{
				if (bLocked)
				{
					ExecRawSql(Db, TEXT("ROLLBACK;"));
					bLocked = false;
				}
				Db.Close();
			}
		}
	};

	{
		FScopedLockDb LockGuard;
		TestTrue(TEXT("Opened external lock DB handle"), LockGuard.Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
		LockGuard.bLocked = ExecRawSql(LockGuard.Db, TEXT("BEGIN EXCLUSIVE;"));
		TestTrue(TEXT("Acquired BEGIN EXCLUSIVE lock"), LockGuard.bLocked);

		FCalProgress BusyCandidate = RetryCommit.State;
		BusyCandidate.Shards += 15;
		FCalSaveResult BusyRes;
		Store.Commit(1, Session, BusyCandidate, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { BusyRes = MoveTemp(Res); });
		Store.Flush();

		TestFalse(TEXT("Commit failed closed on SQLITE_BUSY"), BusyRes.bOk);
		TestTrue(TEXT("Busy error message reported"), BusyRes.Error.Contains(TEXT("busy"), ESearchCase::IgnoreCase));

		TestTrue(TEXT("Released exclusive lock"), ExecRawSql(LockGuard.Db, TEXT("ROLLBACK;")));
		LockGuard.bLocked = false;
		TestTrue(TEXT("Closed external lock handle"), LockGuard.Db.Close());
	}

	// Confirm state was untouched and retry now succeeds cleanly.
	FCalProgress AfterBusyCandidate = RetryCommit.State;
	AfterBusyCandidate.Shards += 15;
	FCalSaveResult AfterBusyRes;
	Store.Commit(1, Session, AfterBusyCandidate, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { AfterBusyRes = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Commit succeeded after lock release"), AfterBusyRes.bOk && AfterBusyRes.State.Revision == 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWinSqliteAdapterPrimitivesTest,
	"Calyx.ProfileStore.WinSqliteAdapterPrimitives",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWinSqliteAdapterPrimitivesTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;

	// Verify move semantics, WAL on disk, SQLITE_TRANSIENT copy, Unicode UTF-8, NULLs, and typed columns.
	FCalSqlDatabase OriginalDb;
	if (!TestTrue(TEXT("Open temp DB via WinSQLite3 adapter"), OriginalDb.Open(*TempDb.Path, ECalSqlOpenMode::ReadWriteCreate)))
	{
		return false;
	}

	FCalSqlDatabase MovedDb(MoveTemp(OriginalDb));
	TestFalse(TEXT("Moved-from DB is invalid"), OriginalDb.IsValid());
	TestTrue(TEXT("Moved-to DB is valid"), MovedDb.IsValid());

	FCalSqlDatabase Db;
	Db = MoveTemp(MovedDb);
	TestFalse(TEXT("Move-assigned-from DB is invalid"), MovedDb.IsValid());
	TestTrue(TEXT("Move-assigned-to DB is valid"), Db.IsValid());

	{
		FCalSqlStatement WalStmt = Db.PrepareStatement(TEXT("PRAGMA journal_mode = WAL;"));
		FCalSqlStatement MovedWal(MoveTemp(WalStmt));
		TestFalse(TEXT("Moved-from statement is invalid"), WalStmt.IsValid());
		TestTrue(TEXT("Moved-to statement is valid"), MovedWal.IsValid());

		FString Mode;
		TestTrue(TEXT("WAL pragma returns row"), MovedWal.Step() == ECalSqlStepResult::Row);
		TestTrue(TEXT("Read WAL journal_mode string"), MovedWal.GetColumnValueByIndex(0, Mode));
		TestEqual(TEXT("WinSQLite3 enabled real WAL mode"), Mode.ToLower(), FString(TEXT("wal")));
	}

	TestTrue(TEXT("Create test table"), ExecRawSql(Db,
		TEXT("CREATE TABLE sample (id INTEGER PRIMARY KEY, i64 INTEGER, flt REAL, txt TEXT, opt TEXT);")));

	// Bind transient FString, mutate source buffer before Step(), and verify SQLITE_TRANSIENT preserved original UTF-8 text.
	const FString ExpectedUnicode = TEXT("S\u00F3r\u00EBn-\u00C5sa \u65E5\u672C\u8A9E");
	const int64 BigInt64 = 5000000000LL;
	{
		FCalSqlStatement Ins = Db.PrepareStatement(
			TEXT("INSERT INTO sample (id, i64, flt, txt, opt) VALUES (?1, ?2, ?3, ?4, ?5);"));
		FCalSqlStatement Ins2;
		Ins2 = MoveTemp(Ins);
		TestTrue(TEXT("Move-assigned statement is valid"), Ins2.IsValid());

		FString MutableText = ExpectedUnicode;
		const bool bBound =
			Ins2.SetBindingValueByIndex(1, 42) &&
			Ins2.SetBindingValueByIndex(2, BigInt64) &&
			Ins2.SetBindingValueByIndex(3, 3.25) &&
			Ins2.SetBindingValueByIndex(4, MutableText) &&
			Ins2.SetBindingValueByIndex(5); // SQL NULL
		MutableText = TEXT("CORRUPTED_BEFORE_STEP");

		TestTrue(TEXT("All parameter bindings succeeded"), bBound);
		TestTrue(TEXT("Insert stepped to Done"), Ins2.Step() == ECalSqlStepResult::Done);
		Ins2.Reset();
		Ins2.ClearBindings();
	}

	{
		FCalSqlStatement Sel = Db.PrepareStatement(TEXT("SELECT id, i64, flt, txt, opt FROM sample WHERE id = ?1;"));
		TestTrue(TEXT("Bind int32 filter"), Sel.SetBindingValueByIndex(1, 42));
		TestTrue(TEXT("Select returned row"), Sel.Step() == ECalSqlStepResult::Row);

		ECalSqlColumnType T0 = ECalSqlColumnType::Null;
		ECalSqlColumnType T2 = ECalSqlColumnType::Null;
		ECalSqlColumnType T3 = ECalSqlColumnType::Null;
		ECalSqlColumnType T4 = ECalSqlColumnType::String;
		TestTrue(TEXT("Column 0 type"), Sel.GetColumnTypeByIndex(0, T0) && T0 == ECalSqlColumnType::Integer);
		TestTrue(TEXT("Column 2 type"), Sel.GetColumnTypeByIndex(2, T2) && T2 == ECalSqlColumnType::Float);
		TestTrue(TEXT("Column 3 type"), Sel.GetColumnTypeByIndex(3, T3) && T3 == ECalSqlColumnType::String);
		TestTrue(TEXT("Column 4 type is NULL"), Sel.GetColumnTypeByIndex(4, T4) && T4 == ECalSqlColumnType::Null);

		int32 OutId = 0;
		int64 OutBig = 0;
		int32 OverflowCheck = 0;
		float OutFlt = 0.0f;
		double OutDbl = 0.0;
		FString OutTxt;
		FString OutNullStr = TEXT("nonempty");

		TestTrue(TEXT("Read int32 column"), Sel.GetColumnValueByIndex(0, OutId) && OutId == 42);
		TestTrue(TEXT("Read int64 column"), Sel.GetColumnValueByIndex(1, OutBig) && OutBig == BigInt64);
		TestFalse(TEXT("int32 getter rejects int64 overflow"), Sel.GetColumnValueByIndex(1, OverflowCheck));
		TestTrue(TEXT("Read float column"), Sel.GetColumnValueByIndex(2, OutFlt));
		TestEqual(TEXT("Float value matches"), OutFlt, 3.25f, 1e-5f);
		TestTrue(TEXT("Read double column"), Sel.GetColumnValueByIndex(2, OutDbl));
		TestTrue(TEXT("Double value matches"), FMath::IsNearlyEqual(OutDbl, 3.25, 1e-9));
		TestTrue(TEXT("Unicode transient text round-tripped"), Sel.GetColumnValueByIndex(3, OutTxt) && OutTxt == ExpectedUnicode);
		TestTrue(TEXT("NULL text column reads empty"), Sel.GetColumnValueByIndex(4, OutNullStr) && OutNullStr.IsEmpty());
		TestTrue(TEXT("Select completes with Done"), Sel.Step() == ECalSqlStepResult::Done);
	}

	TestTrue(TEXT("Close WinSQLite3 database cleanly"), Db.Close());
	TestFalse(TEXT("Closed DB is invalid"), Db.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreExpiredSessionAndUnsocketTest,
	"Calyx.ProfileStore.ExpiredSessionReclaimVsLiveLockAndUnsocket",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreExpiredSessionAndUnsocketTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	FCalyxProfileStore Store(TempDb.Path);

	const FGuid SessionA = FGuid::NewGuid();
	const FGuid SessionB = FGuid::NewGuid();
	const FGuid SessionC = FGuid::NewGuid();

	auto SetActiveExpiryUtc = [&](const FString& NewExpiresUtc) -> bool
	{
		FCalSqlDatabase Db;
		if (!Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite))
		{
			return false;
		}
		bool bOk = false;
		{
			FCalSqlStatement Stmt = Db.PrepareStatement(
				TEXT("UPDATE sessions SET expires_at = ?1 WHERE account_id = 'local_slot_01' AND revoked_at IS NULL;"));
			bOk = Stmt.IsValid() && Stmt.SetBindingValueByIndex(1, NewExpiresUtc) && Stmt.Step() == ECalSqlStepResult::Done;
			Stmt.Reset();
		}
		Db.Close();
		return bOk;
	};

	// 1. Open slot 1, create character, socket a FocusCoil (rev 1 -> 2), checkpoint seq 1.
	FCalSaveResult OpenA, CreateA;
	Store.Open(1, SessionA, [&](FCalSaveResult Res) { OpenA = MoveTemp(Res); });
	Store.Create(1, SessionA, CalyxGear::Starter(TEXT("Orin"), MakeDistinctLook()), [&](FCalSaveResult Res) { CreateA = MoveTemp(Res); });
	Store.Flush();
	if (!TestTrue(TEXT("OpenA + CreateA succeeded"), OpenA.bOk && CreateA.bOk))
	{
		return false;
	}

	FCalProgress Socketed = CreateA.State;
	TestTrue(TEXT("Equip + socket FocusCoil succeeded"), AddValidEquipAndCoilMutation(Socketed));
	FGuid SocketedHostId;
	for (const FCalItemRow& Row : Socketed.Items)
	{
		if (Row.Coils.Num() > 0)
		{
			SocketedHostId = Row.Id;
			break;
		}
	}
	TestTrue(TEXT("Found socketed host item"), SocketedHostId.IsValid());

	FCalSaveResult SocketCommit;
	Store.Commit(1, SessionA, Socketed, TEXT("socket"), TEXT(""), [&](FCalSaveResult Res) { SocketCommit = MoveTemp(Res); });
	FCalCheckpoint Cp1;
	Cp1.At = FVector(-780.0, 60.0, 96.0);
	Cp1.Hp = 92;
	Cp1.Sequence = 1;
	FCalSaveResult Cp1Res;
	Store.Checkpoint(1, SessionA, Cp1, [&](FCalSaveResult Res) { Cp1Res = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Socket commit + Cp1 succeeded"), SocketCommit.bOk && SocketCommit.State.Revision == 2 && Cp1Res.bOk);

	// 2. Live duplicate open is rejected while SessionA is active and non-expired.
	FCalSaveResult LiveDupOpen;
	Store.Open(1, SessionB, [&](FCalSaveResult Res) { LiveDupOpen = MoveTemp(Res); });
	Store.Flush();
	TestFalse(TEXT("Live duplicate open rejected while SessionA is active"), LiveDupOpen.bOk);

	// 3. Long-session activity monotonically renews TTL + 'unsocket' audit action & coil persistence.
	const FString NearFutureCommit = (FDateTime::UtcNow() + FTimespan::FromSeconds(120)).ToIso8601();
	TestTrue(TEXT("Shortened active session expiry to near-future"), SetActiveExpiryUtc(NearFutureCommit));

	FCalProgress Unsocketed = SocketCommit.State;
	ECalItem RemovedCoil = ECalItem::None;
	for (FCalItemRow& Row : Unsocketed.Items)
	{
		if (Row.Id == SocketedHostId && Row.Coils.Num() > 0)
		{
			RemovedCoil = Row.Coils.Pop();
			break;
		}
	}
	TestTrue(TEXT("Removed coil from host candidate"), RemovedCoil != ECalItem::None);
	FCalItemRow ReturnedCoil;
	ReturnedCoil.Id = FGuid::NewGuid();
	ReturnedCoil.Kind = RemovedCoil;
	ReturnedCoil.Equipped = ECalSlot::None;
	ReturnedCoil.Quantity = 1;
	Unsocketed.Items.Add(ReturnedCoil);

	FCalSaveResult UnsocketRes;
	Store.Commit(1, SessionA, Unsocketed, TEXT("unsocket"), TEXT(""), [&](FCalSaveResult Res) { UnsocketRes = MoveTemp(Res); });
	Store.Flush();

	TestTrue(TEXT("'unsocket' commit succeeded with empty GrantKey"), UnsocketRes.bOk && !UnsocketRes.bDuplicate && UnsocketRes.State.Revision == 3);
	TestEqual(TEXT("Audit log recorded 'unsocket' action"),
		QueryScalarString(TempDb.Path, TEXT("SELECT action FROM audit_log ORDER BY id DESC LIMIT 1;")),
		FString(TEXT("unsocket")));
	const FString HostCoilsSql = FString::Printf(
		TEXT("SELECT coils_json FROM items WHERE uid = '%s';"),
		*SocketedHostId.ToString(EGuidFormats::DigitsWithHyphensLower));
	TestEqual(TEXT("Host coils_json cleared atomically on unsocket"), QueryScalarString(TempDb.Path, *HostCoilsSql), FString(TEXT("[]")));

	const FString RenewedAfterCommit = QueryScalarString(TempDb.Path,
		TEXT("SELECT expires_at FROM sessions WHERE account_id = 'local_slot_01' AND revoked_at IS NULL;"));
	TestTrue(TEXT("Commit monotonically extended active session expiry"), RenewedAfterCommit > NearFutureCommit);

	// Periodic checkpoint also monotonically renews active session expiry.
	const FString NearFutureCp = (FDateTime::UtcNow() + FTimespan::FromSeconds(90)).ToIso8601();
	TestTrue(TEXT("Shortened active session expiry before checkpoint"), SetActiveExpiryUtc(NearFutureCp));
	FCalCheckpoint Cp2 = Cp1;
	Cp2.At = FVector(-640.0, 110.0, 98.0);
	Cp2.Sequence = 2;
	FCalSaveResult Cp2Res;
	Store.Checkpoint(1, SessionA, Cp2, [&](FCalSaveResult Res) { Cp2Res = MoveTemp(Res); });
	Store.Flush();
	TestTrue(TEXT("Checkpoint Cp2 succeeded"), Cp2Res.bOk);
	const FString RenewedAfterCp = QueryScalarString(TempDb.Path,
		TEXT("SELECT expires_at FROM sessions WHERE account_id = 'local_slot_01' AND revoked_at IS NULL;"));
	TestTrue(TEXT("Checkpoint monotonically extended active session expiry"), RenewedAfterCp > NearFutureCp);

	// Still live after activity renewal -> duplicate open remains rejected.
	FCalSaveResult LiveDupAfterRenewal;
	Store.Open(1, SessionB, [&](FCalSaveResult Res) { LiveDupAfterRenewal = MoveTemp(Res); });
	Store.Flush();
	TestFalse(TEXT("Renewed live session still blocks duplicate open"), LiveDupAfterRenewal.bOk);

	// 4. Simulate expired abandoned session (revoked_at still NULL, expires_at in the past).
	TestTrue(TEXT("Expired SessionA in DB"), SetActiveExpiryUtc(TEXT("2000-01-01T00:00:00.000Z")));

	FCalSaveResult ExpiredCommit, ExpiredCp, ExpiredClose, ExpiredReopen;
	FCalCheckpoint Cp3 = Cp2;
	Cp3.Sequence = 3;
	Store.Commit(1, SessionA, UnsocketRes.State, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { ExpiredCommit = MoveTemp(Res); });
	Store.Checkpoint(1, SessionA, Cp3, [&](FCalSaveResult Res) { ExpiredCp = MoveTemp(Res); });
	Store.Close(1, SessionA, [&](FCalSaveResult Res) { ExpiredClose = MoveTemp(Res); });
	Store.Open(1, SessionA, [&](FCalSaveResult Res) { ExpiredReopen = MoveTemp(Res); });
	Store.Flush();

	TestFalse(TEXT("Expired SessionA cannot commit"), ExpiredCommit.bOk);
	TestFalse(TEXT("Expired SessionA cannot checkpoint"), ExpiredCp.bOk);
	TestFalse(TEXT("Expired SessionA cannot close"), ExpiredClose.bOk);
	TestFalse(TEXT("Expired SessionA cannot resurrect via Open"), ExpiredReopen.bOk);

	// 5. Fresh SessionB transactionally expires SessionA and reclaims slot 1 cleanly.
	FCalSaveResult ReclaimOpen;
	Store.Open(1, SessionB, [&](FCalSaveResult Res) { ReclaimOpen = MoveTemp(Res); });
	Store.Flush();

	TestTrue(TEXT("Fresh SessionB reclaimed expired abandoned slot"), ReclaimOpen.bOk && ReclaimOpen.bExists);
	TestTrue(TEXT("Reclaimed slot preserved exact unsocketed state"), ReclaimOpen.State == UnsocketRes.State);
	TestEqual(TEXT("Reclaimed slot preserved checkpoint seq=2"), ReclaimOpen.Checkpoint.Sequence, static_cast<int64>(2));
	TestEqual(TEXT("Exactly 1 active unrevoked session for slot 1"),
		QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sessions WHERE account_id = 'local_slot_01' AND revoked_at IS NULL;")),
		static_cast<int64>(1));
	TestEqual(TEXT("Expired SessionA was transactionally revoked"),
		QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sessions WHERE account_id = 'local_slot_01' AND revoked_at IS NOT NULL;")),
		static_cast<int64>(1));

	// 6. Monotonic post-reclaim checks: SessionA stays dead and SessionC cannot steal live SessionB.
	FCalSaveResult PostReclaimOldCommit, PostReclaimOldClose, LiveStealC;
	Store.Commit(1, SessionA, ReclaimOpen.State, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { PostReclaimOldCommit = MoveTemp(Res); });
	Store.Close(1, SessionA, [&](FCalSaveResult Res) { PostReclaimOldClose = MoveTemp(Res); });
	Store.Open(1, SessionC, [&](FCalSaveResult Res) { LiveStealC = MoveTemp(Res); });
	Store.Flush();

	TestFalse(TEXT("Revoked expired SessionA cannot commit after reclaim"), PostReclaimOldCommit.bOk);
	TestFalse(TEXT("Revoked expired SessionA cannot close SessionB"), PostReclaimOldClose.bOk);
	TestFalse(TEXT("SessionC cannot steal live SessionB"), LiveStealC.bOk);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreDurableCloseAfterBusyTest,
	"Calyx.ProfileStore.DurableCloseAfterBusyRollback",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreDurableCloseAfterBusyTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	const FGuid SessionA = FGuid::NewGuid();
	const FGuid SessionB = FGuid::NewGuid();

	FCalyxProfileStore Store(TempDb.Path);
	FCalSaveResult OpenA, CreateA;
	Store.Open(1, SessionA, [&](FCalSaveResult Res) { OpenA = MoveTemp(Res); });
	Store.Create(1, SessionA, CalyxGear::Starter(TEXT("Bram"), MakeDistinctLook()), [&](FCalSaveResult Res) { CreateA = MoveTemp(Res); });
	Store.Flush();
	if (!TestTrue(TEXT("OpenA + CreateA succeeded"), OpenA.bOk && CreateA.bOk))
	{
		return false;
	}

	struct FScopedCloseLockDb
	{
		FCalSqlDatabase Db;
		bool bLocked = false;
		~FScopedCloseLockDb()
		{
			if (Db.IsValid())
			{
				if (bLocked)
				{
					ExecRawSql(Db, TEXT("ROLLBACK;"));
					bLocked = false;
				}
				Db.Close();
			}
		}
	};

	// 1. Hold an external BEGIN EXCLUSIVE lock and verify Close fails closed on SQLITE_BUSY without revoking.
	{
		FScopedCloseLockDb LockGuard;
		TestTrue(TEXT("Opened external lock DB handle"), LockGuard.Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
		LockGuard.bLocked = ExecRawSql(LockGuard.Db, TEXT("BEGIN EXCLUSIVE;"));
		TestTrue(TEXT("Acquired BEGIN EXCLUSIVE lock"), LockGuard.bLocked);

		FCalSaveResult BusyClose;
		Store.Close(1, SessionA, [&](FCalSaveResult Res) { BusyClose = MoveTemp(Res); });
		Store.Flush();

		TestFalse(TEXT("Close failed closed on SQLITE_BUSY"), BusyClose.bOk);
		TestTrue(TEXT("Busy close reported busy error"), BusyClose.Error.Contains(TEXT("busy"), ESearchCase::IgnoreCase));

		TestTrue(TEXT("Released exclusive lock"), ExecRawSql(LockGuard.Db, TEXT("ROLLBACK;")));
		LockGuard.bLocked = false;
		TestTrue(TEXT("Closed external lock handle"), LockGuard.Db.Close());
	}

	// SessionA must still be active on disk after the busy rollback, so SessionB cannot open yet.
	TestEqual(TEXT("SessionA still unrevoked after busy rollback"),
		QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sessions WHERE account_id = 'local_slot_01' AND revoked_at IS NULL;")),
		static_cast<int64>(1));
	FCalSaveResult BlockedB;
	Store.Open(1, SessionB, [&](FCalSaveResult Res) { BlockedB = MoveTemp(Res); });
	Store.Flush();
	TestFalse(TEXT("Slot 1 still locked after failed busy Close"), BlockedB.bOk);

	// 2. Retry Close after lock release -> commits durably, revokes SessionA, and unlocks slot for SessionB.
	FCalSaveResult RetryClose, PostCloseCommit, OpenB;
	Store.Close(1, SessionA, [&](FCalSaveResult Res) { RetryClose = MoveTemp(Res); });
	Store.Commit(1, SessionA, CreateA.State, TEXT("style"), TEXT(""), [&](FCalSaveResult Res) { PostCloseCommit = MoveTemp(Res); });
	Store.Open(1, SessionB, [&](FCalSaveResult Res) { OpenB = MoveTemp(Res); });
	Store.Flush();

	TestTrue(TEXT("Retried Close succeeded durably"), RetryClose.bOk);
	TestFalse(TEXT("Closed SessionA cannot commit"), PostCloseCommit.bOk);
	TestTrue(TEXT("Fresh SessionB opened slot cleanly after durable Close"), OpenB.bOk && OpenB.bExists && OpenB.State == CreateA.State);
	TestEqual(TEXT("SessionA durably revoked while SessionB is active"),
		QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sessions WHERE account_id = 'local_slot_01' AND revoked_at IS NOT NULL;")),
		static_cast<int64>(1));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreV1MigrationAndFiveTrackRoundTripTest,
	"Calyx.ProfileStore.V1MigrationAndFiveTrackRoundTrip",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreV1MigrationAndFiveTrackRoundTripTest::RunTest(const FString& Parameters)
{
	FTempProfileDb TempDb;
	FV1SeededIds V1Ids;
	const FVector V1CheckpointPos(-510.5, 225.25, 102.5);

	if (!TestTrue(
		TEXT("Seeded authentic Part 6 v1 DB with spear+bow only CHECK constraint"),
		CreateRealV1ProfileDatabase(
			TempDb.Path,
			TEXT("Vesper"),
			TEXT("vesper"),
			900,
			360,
			140,
			145,
			6,
			5,
			1, // Secondary slot active
			4,
			V1CheckpointPos,
			77,
			58.25f,
			V1Ids)))
	{
		return false;
	}

	// Confirm the seeded DB genuinely enforces the old spear+bow CHECK constraint before migration.
	TestEqual(TEXT("Pre-migration v1 user_version is 0"), QueryScalarInt(TempDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(0));
	{
		FCalSqlDatabase ProbeDb;
		TestTrue(TEXT("Opened v1 DB for pre-migration CHECK probe"), ProbeDb.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
		TestFalse(TEXT("Old v1 CHECK constraint rejects 'maul' prior to migration"),
			ExecRawSql(ProbeDb, TEXT("INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES ('local_char_01', 'maul', 1, 0);")));
		ProbeDb.Close();
	}

	const FString ExpectedBackupPath = TempDb.Path + TEXT(".pre-v2.bak.sqlite");
	FCalProgress RoundTripSaved;
	FCalCheckpoint RoundTripCheckpoint;

	// 1. Open v1 DB via FCalyxProfileStore -> creates recoverable backup, migrates atomically to v2,
	//    preserves old equipment/coils/XP/checkpoint/indexes/grants, and adds no new weapon items.
	{
		FCalyxProfileStore Store(TempDb.Path);
		const FGuid Session1 = FGuid::NewGuid();
		FCalSaveResult OpenRes;
		Store.Open(1, Session1, [&](FCalSaveResult Res) { OpenRes = MoveTemp(Res); });
		Store.Flush();

		if (!TestTrue(TEXT("v1 migration Open succeeded"), OpenRes.bOk && OpenRes.bExists))
		{
			return false;
		}

		// Verify recoverable pre-migration backup on disk still holds intact v1 schema & data.
		TestTrue(TEXT("Recoverable pre-migration backup exists on disk"), IFileManager::Get().FileExists(*ExpectedBackupPath));
		TestEqual(TEXT("Pre-migration backup passes integrity_check"),
			QueryScalarString(ExpectedBackupPath, TEXT("PRAGMA integrity_check;")), FString(TEXT("ok")));
		TestEqual(TEXT("Pre-migration backup retains v1 user_version=0"),
			QueryScalarInt(ExpectedBackupPath, TEXT("PRAGMA user_version;")), static_cast<int64>(0));
		TestEqual(TEXT("Pre-migration backup retains original 2 mastery rows"),
			QueryScalarInt(ExpectedBackupPath, TEXT("SELECT COUNT(*) FROM weapon_mastery;")), static_cast<int64>(2));
		TestFalse(TEXT("Pre-migration backup still has old v1 CHECK constraint"),
			QueryScalarString(ExpectedBackupPath, TEXT("SELECT sql FROM sqlite_master WHERE type='table' AND name='weapon_mastery';"))
				.Contains(TEXT("'maul'"), ESearchCase::CaseSensitive));

		// Verify migrated live DB schema, version, and indexes.
		TestEqual(TEXT("Migrated DB user_version is 7"), QueryScalarInt(TempDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(7));
		const FString MigratedMasterySql = QueryScalarString(TempDb.Path, TEXT("SELECT sql FROM sqlite_master WHERE type='table' AND name='weapon_mastery';"));
		TestTrue(TEXT("Migrated weapon_mastery CHECK allows maul/pulse/mender"),
			MigratedMasterySql.Contains(TEXT("'maul'"), ESearchCase::CaseSensitive)
			&& MigratedMasterySql.Contains(TEXT("'pulse'"), ESearchCase::CaseSensitive)
			&& MigratedMasterySql.Contains(TEXT("'mender'"), ESearchCase::CaseSensitive));
		TestEqual(TEXT("idx_sessions_active_account preserved"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name='idx_sessions_active_account';")), static_cast<int64>(1));
		TestEqual(TEXT("idx_items_owner preserved"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name='idx_items_owner';")), static_cast<int64>(1));
		TestEqual(TEXT("idx_items_equipped_slot preserved"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name='idx_items_equipped_slot';")), static_cast<int64>(1));

		// Verify old progress, equipment, coils, XP, checkpoint, and zero synthesized weapon items.
		TestEqual(TEXT("Migrated character name preserved"), OpenRes.State.Name, FString(TEXT("Vesper")));
		TestEqual(TEXT("Migrated XP keeps its level and share on the longer table"), OpenRes.State.XP, 1650 + 59); // 25 of 750, now of 1775
		TestEqual(TEXT("Migrated SpearXP preserved"), OpenRes.State.SpearXP, 360);
		TestEqual(TEXT("Migrated BowXP preserved"), OpenRes.State.BowXP, 140);
		TestEqual(TEXT("Migrated MaulXP initialized to 0"), OpenRes.State.MaulXP, 0);
		TestEqual(TEXT("Migrated PulseXP initialized to 0"), OpenRes.State.PulseXP, 0);
		TestEqual(TEXT("Migrated MenderXP initialized to 0"), OpenRes.State.MenderXP, 0);
		TestEqual(TEXT("Migrated Shards preserved"), OpenRes.State.Shards, 145);
		TestEqual(TEXT("Migrated Salvage preserved"), OpenRes.State.Salvage, 6);
		TestEqual(TEXT("Migrated Revision preserved"), OpenRes.State.Revision, 5);
		TestEqual(TEXT("Migration added no new item rows"), OpenRes.State.Items.Num(), 8);
		TestEqual(TEXT("Migrated Primary weapon is still Spear"), CalyxGear::WeaponAt(OpenRes.State, false), ECalyxWeapon::Spear);
		TestEqual(TEXT("Migrated Secondary weapon is still Bow"), CalyxGear::WeaponAt(OpenRes.State, true), ECalyxWeapon::Bow);
		TestTrue(TEXT("Migrated checkpoint position preserved"), OpenRes.Checkpoint.At.Equals(V1CheckpointPos, 1e-4));
		TestEqual(TEXT("Migrated checkpoint HP preserved"), OpenRes.Checkpoint.Hp, 77);
		TestEqual(TEXT("Migrated checkpoint stamina preserved"), OpenRes.Checkpoint.Stamina, 58.25f, 1e-4f);
		TestEqual(TEXT("Migrated checkpoint active slot preserved as bSecondary=true"), OpenRes.Checkpoint.bSecondary, true);
		TestEqual(TEXT("Migrated checkpoint sequence preserved"), OpenRes.Checkpoint.Sequence, static_cast<int64>(4));

		// Verify old v1 grant receipt still deduplicates after migration.
		FCalSaveResult OldGrantReplay;
		Store.Commit(1, Session1, OpenRes.State, TEXT("award"), TEXT("v1_bull:run1"), [&](FCalSaveResult Res) { OldGrantReplay = MoveTemp(Res); });
		Store.Flush();
		TestTrue(TEXT("Old v1 grant_receipt still deduplicates"), OldGrantReplay.bOk && OldGrantReplay.bDuplicate && OldGrantReplay.State.Revision == 5);

		// 2. Equip two other Part 8 weapons (ShockMaul in Primary, MenderStaff in Secondary),
		//    verify displaced Spear/Bow keep their coils in bag, earn mastery on Maul + Mender + Pulse, and checkpoint.
		FCalProgress Candidate = OpenRes.State;
		FString GearErr;
		TestTrue(TEXT("Select ShockMaul into Primary slot"), CalyxGear::SetWeapon(Candidate, ECalyxWeapon::Maul, false, GearErr));
		TestTrue(TEXT("Select MenderStaff into Secondary slot"), CalyxGear::SetWeapon(Candidate, ECalyxWeapon::Mender, true, GearErr));

		// Socket a FocusCoil into the newly issued ShockMaul.
		FGuid MaulId;
		for (const FCalItemRow& Row : Candidate.Items)
		{
			if (Row.Kind == ECalItem::ShockMaul && Row.Equipped == ECalSlot::Primary)
			{
				MaulId = Row.Id;
				break;
			}
		}
		TestTrue(TEXT("Found newly issued equipped ShockMaul"), MaulId.IsValid());
		FCalItemRow NewCoil;
		NewCoil.Id = FGuid::NewGuid();
		NewCoil.Kind = ECalItem::FocusCoil;
		NewCoil.Equipped = ECalSlot::None;
		NewCoil.Quantity = 1;
		Candidate.Items.Add(NewCoil);
		TestTrue(TEXT("Socketed FocusCoil into ShockMaul"), CalyxGear::Socket(Candidate, MaulId, NewCoil.Id, GearErr));

		TestTrue(TEXT("Award using Maul succeeded"), CalyxGear::Award(Candidate, TEXT("hound"), 1, ECalyxWeapon::Maul, GearErr));
		TestTrue(TEXT("Award using Mender succeeded"), CalyxGear::Award(Candidate, TEXT("fanear"), 2, ECalyxWeapon::Mender, GearErr));
		Candidate.PulseXP += 55;

		FCalSaveResult CommitRes;
		Store.Commit(1, Session1, Candidate, TEXT("award"), TEXT("v2_roles_award:1"), [&](FCalSaveResult Res) { CommitRes = MoveTemp(Res); });

		RoundTripCheckpoint.At = FVector(-412.25, 180.5, 99.0);
		RoundTripCheckpoint.Hp = 94;
		RoundTripCheckpoint.Stamina = 76.5f;
		RoundTripCheckpoint.bSecondary = true; // Active slot 1 = MenderStaff
		RoundTripCheckpoint.Sequence = 5;

		FCalSaveResult CpRes;
		Store.Checkpoint(1, Session1, RoundTripCheckpoint, [&](FCalSaveResult Res) { CpRes = MoveTemp(Res); });
		FCalSaveResult CloseRes;
		Store.Close(1, Session1, [&](FCalSaveResult Res) { CloseRes = MoveTemp(Res); });
		Store.Flush();

		TestTrue(TEXT("Commit of Maul+Mender loadout and 5 mastery tracks succeeded"), CommitRes.bOk && !CommitRes.bDuplicate && CommitRes.State.Revision == 6);
		TestTrue(TEXT("Checkpoint with active Secondary slot succeeded"), CpRes.bOk);
		TestTrue(TEXT("Close succeeded"), CloseRes.bOk);
		RoundTripSaved = CommitRes.State;
	}

	// 3. Reopen on a fresh store instance and verify lossless round-trip of all 5 tracks,
	//    displaced weapons with coils, new weapons with coils, and active_weapon slot index 0/1.
	{
		FCalyxProfileStore Reopened(TempDb.Path);
		const FGuid Session2 = FGuid::NewGuid();
		FCalSaveResult ReopenRes;
		Reopened.Open(1, Session2, [&](FCalSaveResult Res) { ReopenRes = MoveTemp(Res); });
		Reopened.Flush();

		TestTrue(TEXT("Reopen after v1->v2 migration succeeded"), ReopenRes.bOk && ReopenRes.bExists);
		TestTrue(TEXT("Reopened 5-track state matches saved state exactly"), ReopenRes.State == RoundTripSaved);
		TestEqual(TEXT("Reopened Primary weapon is Maul"), CalyxGear::WeaponAt(ReopenRes.State, false), ECalyxWeapon::Maul);
		TestEqual(TEXT("Reopened Secondary weapon is Mender"), CalyxGear::WeaponAt(ReopenRes.State, true), ECalyxWeapon::Mender);
		TestEqual(TEXT("Reopened SpearXP intact"), ReopenRes.State.SpearXP, 360);
		TestEqual(TEXT("Reopened BowXP intact"), ReopenRes.State.BowXP, 140);
		TestTrue(TEXT("Reopened MaulXP persisted > 0"), ReopenRes.State.MaulXP > 0);
		TestEqual(TEXT("Reopened PulseXP persisted"), ReopenRes.State.PulseXP, 55);
		TestTrue(TEXT("Reopened MenderXP persisted > 0"), ReopenRes.State.MenderXP > 0);
		TestEqual(TEXT("Reopened checkpoint active slot is bSecondary=true"), ReopenRes.Checkpoint.bSecondary, true);
		TestEqual(TEXT("Reopened checkpoint sequence is 5"), ReopenRes.Checkpoint.Sequence, static_cast<int64>(5));
		TestEqual(TEXT("SQLite active_weapon remains slot index 1"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT active_weapon FROM characters WHERE id = 'local_char_01';")),
			static_cast<int64>(1));

		// Confirm displaced Spear and Bow are preserved in bag with their original coils.
		const FCalItemRow* BagSpear = CalyxGear::Find(ReopenRes.State, V1Ids.SpearId);
		const FCalItemRow* BagBow = CalyxGear::Find(ReopenRes.State, V1Ids.BowId);
		TestTrue(TEXT("Displaced Spear kept original Guid in bag with FocusCoil"),
			BagSpear != nullptr && BagSpear->Equipped == ECalSlot::None && BagSpear->Coils.Num() == 1 && BagSpear->Coils[0] == ECalItem::FocusCoil);
		TestTrue(TEXT("Displaced Bow kept original Guid in bag with TearCoil"),
			BagBow != nullptr && BagBow->Equipped == ECalSlot::None && BagBow->Coils.Num() == 1 && BagBow->Coils[0] == ECalItem::TearCoil);

		// Confirm reopening an already-migrated v3 DB did NOT create a second pre-v2 backup.
		TestFalse(TEXT("Reopening migrated v2 DB does not create duplicate backup"),
			IFileManager::Get().FileExists(*(TempDb.Path + TEXT(".pre-v2.bak.2.sqlite"))));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreFailedMigrationRollbackTest,
	"Calyx.ProfileStore.FailedMigrationRollbackAndRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreFailedMigrationRollbackTest::RunTest(const FString& Parameters)
{
	// Case A: Mid-transaction abort at the final statement of the v1->v2 migration transaction
	// (after weapon_mastery rebuild, 3-track backfill, journal setup and PRAGMA user_version = 3) must roll back DDL + DML completely.
	{
		FTempProfileDb TempDb;
		FV1SeededIds V1Ids;
		const FVector CpPos(-600.0, 80.0, 96.0);
		if (!TestTrue(
			TEXT("Seeded v1 DB for mid-migration rollback test"),
			CreateRealV1ProfileDatabase(
				TempDb.Path, TEXT("Kestrel"), TEXT("kestrel"), 450, 210, 95, 80, 3, 4, 1, 3, CpPos, 85, 70.0f, V1Ids)))
		{
			return false;
		}

		// Inject an abort trigger on the final step (session revocation) inside the migration BEGIN IMMEDIATE tx.
		{
			FCalSqlDatabase Db;
			TestTrue(TEXT("Opened v1 DB to inject migration failure trigger"), Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
			TestTrue(TEXT("Installed migration failure trigger"),
				ExecRawSql(Db,
					TEXT("CREATE TRIGGER cal_test_fail_migration BEFORE UPDATE ON sessions ")
					TEXT("BEGIN SELECT RAISE(ABORT, 'injected_migration_failure'); END;")));
			Db.Close();
		}

		{
			AddExpectedMessage(TEXT("FCalyxProfileStore schema initialization failed: injected_migration_failure"),
				ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			FCalyxProfileStore FailingStore(TempDb.Path);
			FCalSaveResult FailedOpen;
			FailingStore.Open(1, FGuid::NewGuid(), [&](FCalSaveResult Res) { FailedOpen = MoveTemp(Res); });
			FailingStore.Flush();
			TestFalse(TEXT("Open failed closed when migration transaction aborted"), FailedOpen.bOk);
			TestFalse(TEXT("Failure returned non-empty error"), FailedOpen.Error.IsEmpty());
		}

		// Verify full atomic rollback of DDL, DML, and user_version.
		TestEqual(TEXT("Failed migration rolled back user_version to 0"),
			QueryScalarInt(TempDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(0));
		TestEqual(TEXT("Failed migration left no temporary weapon_mastery_v2 table"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='weapon_mastery_v2';")), static_cast<int64>(0));
		const FString RolledBackSql = QueryScalarString(TempDb.Path, TEXT("SELECT sql FROM sqlite_master WHERE type='table' AND name='weapon_mastery';"));
		TestFalse(TEXT("Failed migration restored original v1 weapon_mastery CHECK constraint"),
			RolledBackSql.Contains(TEXT("'maul'"), ESearchCase::CaseSensitive));
		TestEqual(TEXT("Failed migration left exactly original 2 mastery rows"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM weapon_mastery;")), static_cast<int64>(2));
		TestEqual(TEXT("Failed migration preserved SpearXP=210"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT xp FROM weapon_mastery WHERE weapon_type='spear';")), static_cast<int64>(210));
		TestEqual(TEXT("Failed migration preserved BowXP=95"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT xp FROM weapon_mastery WHERE weapon_type='bow';")), static_cast<int64>(95));
		TestEqual(TEXT("Failed migration rolled back session revocation"),
			QueryScalarInt(TempDb.Path, TEXT("SELECT COUNT(*) FROM sessions WHERE revoked_at IS NULL;")), static_cast<int64>(1));
		TestTrue(TEXT("Recoverable pre-migration backup survived failed migration"),
			IFileManager::Get().FileExists(*(TempDb.Path + TEXT(".pre-v2.bak.sqlite"))));

		// Remove the injected trigger and confirm migration retries cleanly on the rolled-back v1 DB.
		{
			FCalSqlDatabase Db;
			TestTrue(TEXT("Opened DB to drop migration failure trigger"), Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
			TestTrue(TEXT("Dropped migration failure trigger"), ExecRawSql(Db, TEXT("DROP TRIGGER IF EXISTS cal_test_fail_migration;")));
			Db.Close();
		}

		{
			FCalyxProfileStore RecoveredStore(TempDb.Path);
			FCalSaveResult RetryOpen;
			RecoveredStore.Open(1, FGuid::NewGuid(), [&](FCalSaveResult Res) { RetryOpen = MoveTemp(Res); });
			RecoveredStore.Flush();
			TestTrue(TEXT("Retry migration succeeded cleanly after rollback"), RetryOpen.bOk && RetryOpen.bExists);
			TestEqual(TEXT("Recovered DB user_version is now 7"),
				QueryScalarInt(TempDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(7));
			TestEqual(TEXT("Recovered SpearXP=210"), RetryOpen.State.SpearXP, 210);
			TestEqual(TEXT("Recovered BowXP=95"), RetryOpen.State.BowXP, 95);
			TestEqual(TEXT("Recovered MaulXP=0"), RetryOpen.State.MaulXP, 0);
			TestEqual(TEXT("Recovered PulseXP=0"), RetryOpen.State.PulseXP, 0);
			TestEqual(TEXT("Recovered MenderXP=0"), RetryOpen.State.MenderXP, 0);
			TestEqual(TEXT("Recovered checkpoint bSecondary=true"), RetryOpen.Checkpoint.bSecondary, true);
			TestTrue(TEXT("Retry allocated non-overwriting second pre-migration backup"),
				IFileManager::Get().FileExists(*(TempDb.Path + TEXT(".pre-v2.bak.2.sqlite"))));
		}
	}

	// Case B: Corrupt v1 DB (character missing required 'bow' row) fails migration cleanly and rolls back.
	{
		FTempProfileDb CorruptDb;
		FV1SeededIds V1Ids;
		if (!TestTrue(
			TEXT("Seeded v1 DB for corrupt mastery rollback test"),
			CreateRealV1ProfileDatabase(
				CorruptDb.Path, TEXT("Soren"), TEXT("soren"), 200, 50, 25, 20, 1, 2, 0, 1, FVector(-950.0, 0.0, 95.0), 100, 100.0f, V1Ids)))
		{
			return false;
		}
		{
			FCalSqlDatabase Db;
			TestTrue(TEXT("Opened v1 DB to remove required bow mastery"), Db.Open(*CorruptDb.Path, ECalSqlOpenMode::ReadWrite));
			TestTrue(TEXT("Deleted bow mastery row"), ExecRawSql(Db, TEXT("DELETE FROM weapon_mastery WHERE weapon_type = 'bow';")));
			Db.Close();
		}

		AddExpectedMessage(TEXT("FCalyxProfileStore schema initialization failed: Pre-migration v1 database has characters missing required spear/bow weapon_mastery rows"),
			ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		FCalyxProfileStore Store(CorruptDb.Path);
		FCalSaveResult Res;
		Store.Open(1, FGuid::NewGuid(), [&](FCalSaveResult R) { Res = MoveTemp(R); });
		Store.Flush();
		TestFalse(TEXT("Corrupt v1 DB missing bow mastery fails migration closed"), Res.bOk);
		TestEqual(TEXT("Corrupt v1 DB remains at user_version=0"),
			QueryScalarInt(CorruptDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(0));
		TestEqual(TEXT("Corrupt v1 DB received no partial maul/pulse/mender rows"),
			QueryScalarInt(CorruptDb.Path, TEXT("SELECT COUNT(*) FROM weapon_mastery;")), static_cast<int64>(1));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxProfileStoreStrictStoredIdentityVerificationTest,
	"Calyx.ProfileStore.StrictStoredIdentityVerification",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxProfileStoreStrictStoredIdentityVerificationTest::RunTest(const FString& Parameters)
{
	// 1. Tampered name_key mismatch fails closed on load.
	{
		FTempProfileDb TempDb;
		const FGuid Sess = FGuid::NewGuid();
		{
			FCalyxProfileStore Store(TempDb.Path);
			FCalSaveResult OpenRes, CreateRes;
			Store.Open(1, Sess, [&](FCalSaveResult R) { OpenRes = MoveTemp(R); });
			Store.Create(1, Sess, CalyxGear::Starter(TEXT("Dara"), MakeDistinctLook()), [&](FCalSaveResult R) { CreateRes = MoveTemp(R); });
			Store.Close(1, Sess);
			Store.Flush();
			if (!TestTrue(TEXT("Created baseline v2 profile"), OpenRes.bOk && CreateRes.bOk)) return false;
		}
		{
			FCalSqlDatabase Db;
			TestTrue(TEXT("Opened DB to tamper name_key"), Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
			// Also confirm v2 CHECK constraint rejects unrecognized weapon_type strings.
			TestFalse(TEXT("v2 CHECK constraint rejects unknown weapon_type 'sword'"),
				ExecRawSql(Db, TEXT("INSERT INTO weapon_mastery (character_id, weapon_type, level, xp) VALUES ('local_char_01', 'sword', 1, 0);")));
			TestTrue(TEXT("Tampered characters.name_key"),
				ExecRawSql(Db, TEXT("UPDATE characters SET name_key = 'tampered' WHERE id = 'local_char_01';")));
			Db.Close();
		}
		{
			FCalyxProfileStore Store(TempDb.Path);
			FCalSaveResult Res;
			Store.Open(1, FGuid::NewGuid(), [&](FCalSaveResult R) { Res = MoveTemp(R); });
			Store.Flush();
			TestFalse(TEXT("Mismatched stored name_key fails closed"), Res.bOk);
		}
	}

	// 2. Non-canonical uppercase item Guid fails closed on load.
	{
		FTempProfileDb TempDb;
		const FGuid Sess = FGuid::NewGuid();
		FString LowerPrimaryUid;
		{
			FCalyxProfileStore Store(TempDb.Path);
			FCalSaveResult CreateRes;
			Store.Open(1, Sess, {});
			Store.Create(1, Sess, CalyxGear::Starter(TEXT("Nadia"), MakeDistinctLook()), [&](FCalSaveResult R) { CreateRes = MoveTemp(R); });
			Store.Close(1, Sess);
			Store.Flush();
			if (!TestTrue(TEXT("Created profile for Guid identity test"), CreateRes.bOk)) return false;
			LowerPrimaryUid = QueryScalarString(TempDb.Path, TEXT("SELECT primary_weapon_uid FROM characters WHERE id = 'local_char_01';"));
		}
		{
			const FString UpperUid = LowerPrimaryUid.ToUpper();
			FCalSqlDatabase Db;
			TestTrue(TEXT("Opened DB to tamper Guid casing"), Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
			{
				FCalSqlStatement S1 = Db.PrepareStatement(TEXT("UPDATE characters SET primary_weapon_uid = ?1 WHERE id = 'local_char_01';"));
				FCalSqlStatement S2 = Db.PrepareStatement(TEXT("UPDATE items SET uid = ?1 WHERE uid = ?2;"));
				TestTrue(TEXT("Rewrote primary_weapon_uid to uppercase"), S1.IsValid() && S1.SetBindingValueByIndex(1, UpperUid) && S1.Step() == ECalSqlStepResult::Done);
				TestTrue(TEXT("Rewrote items.uid to uppercase"), S2.IsValid() && S2.SetBindingValueByIndex(1, UpperUid) && S2.SetBindingValueByIndex(2, LowerPrimaryUid) && S2.Step() == ECalSqlStepResult::Done);
			}
			TestTrue(TEXT("Closed DB after tampering Guid casing"), Db.Close());
		}
		{
			FCalyxProfileStore Store(TempDb.Path);
			FCalSaveResult Res;
			Store.Open(1, FGuid::NewGuid(), [&](FCalSaveResult R) { Res = MoveTemp(R); });
			Store.Flush();
			TestFalse(TEXT("Non-canonical uppercase stored item Guid fails closed"), Res.bOk);
		}
	}

	// 3. Unsupported future schema user_version fails closed without modifying DB.
	{
		FTempProfileDb TempDb;
		{
			FCalyxProfileStore Store(TempDb.Path);
			FCalSaveResult OpenRes;
			Store.Open(1, FGuid::NewGuid(), [&](FCalSaveResult R) { OpenRes = MoveTemp(R); });
			Store.Flush();
			if (!TestTrue(TEXT("Initialized v2 DB"), OpenRes.bOk)) return false;
		}
		{
			FCalSqlDatabase Db;
			TestTrue(TEXT("Opened DB to bump user_version to 99"), Db.Open(*TempDb.Path, ECalSqlOpenMode::ReadWrite));
			TestTrue(TEXT("Set user_version=99"), ExecRawSql(Db, TEXT("PRAGMA user_version = 99;")));
			Db.Close();
		}
		{
			AddExpectedMessage(TEXT("FCalyxProfileStore schema initialization failed: Unsupported profile database schema version 99 (max supported 7)"),
				ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			FCalyxProfileStore Store(TempDb.Path);
			FCalSaveResult Res;
			Store.Open(1, FGuid::NewGuid(), [&](FCalSaveResult R) { Res = MoveTemp(R); });
			Store.Flush();
			TestFalse(TEXT("Future schema user_version=99 fails closed"), Res.bOk);
		}
		TestEqual(TEXT("Future schema user_version left untouched"),
			QueryScalarInt(TempDb.Path, TEXT("PRAGMA user_version;")), static_cast<int64>(99));
	}

	return true;
}

// Exercise the real store against the previous five-track save layout without opening a player's database.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxProfileStoreRollTest, "Calyx.ProfileStore.RolledItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCalyxProfileStoreRollTest::RunTest(const FString&)
{
	FTempProfileDb Temp;
	FString Error;
	FCalProgress First = CalyxGear::Starter(TEXT("Roll Keeper"), FCalLook());
	if (!TestTrue(TEXT("Own a rare piece"), CalyxGear::Award(First, TEXT("hound"), 1, ECalyxWeapon::Spear, 0, Error))) return false;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Create(1, Session, First, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Create"), Last.bOk)) return false;
		First = Last.State;
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		// The items table exactly as version 3 had it.
		FCalSqlDatabase Db;
		if (!TestTrue(TEXT("Put the version 3 table back"), Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite)
			&& ExecRawSql(Db, TEXT("CREATE TABLE old (uid TEXT PRIMARY KEY, owner_type TEXT NOT NULL, owner_id TEXT NOT NULL REFERENCES characters(id) ON DELETE CASCADE, "
				"template_id INTEGER NOT NULL, rarity INTEGER NOT NULL CHECK (rarity >= 0 AND rarity <= 2), quantity INTEGER NOT NULL, coils_json TEXT NOT NULL, "
				"equipped_slot INTEGER NOT NULL, slot_index INTEGER NOT NULL);"))
			&& ExecRawSql(Db, TEXT("INSERT INTO old SELECT uid, owner_type, owner_id, template_id, MAX(0, rarity - 1), quantity, coils_json, equipped_slot, slot_index FROM items;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE items;"))
			&& ExecRawSql(Db, TEXT("ALTER TABLE old RENAME TO items;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE town_gifts;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE town_projects;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE machine_parts;"))
			&& ExecRawSql(Db, TEXT("PRAGMA user_version = 3;")))) return false;
	}
	FCalProgress P;
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("The older save opens unchanged"), Last.bOk && Last.State == First)) return false;
		TestEqual(TEXT("A version 3 copy is kept"), QueryScalarInt(Temp.Path + TEXT(".pre-v4.bak.sqlite"), TEXT("PRAGMA user_version;")), int64(3));
		TestEqual(TEXT("The Mantle is still rare"), QueryScalarInt(Temp.Path, TEXT("SELECT rarity FROM items WHERE template_id = 12;")), int64(ECalRarity::Rare));
		P = Last.State;
		FRandomStream Dice(3);
		for (const ECalRarity Quality : { ECalRarity::Common, ECalRarity::Uncommon, ECalRarity::Rare, ECalRarity::Epic })
		{
			FCalItemRow Row = CalyxGear::Roll(ECalItem::ForgeVisor, 2, Quality, Dice);
			Row.Id = FGuid::NewGuid();
			P.Items.Add(Row);
		}
		Store.Commit(1, Session, P, TEXT("award"), TEXT("roll-test"), Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Save four qualities"), Last.bOk)) return false;
		P = Last.State;
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		TestTrue(TEXT("Every roll comes back exactly"), Last.bOk && Last.State == P);
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalSqlDatabase Db;
		if (!Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite) || !ExecRawSql(Db, TEXT("UPDATE items SET roll = '2;1:5,9:9' WHERE rarity = 3;"))) return false;
	}
	FCalyxProfileStore Store(Temp.Path);
	const FGuid Session = FGuid::NewGuid();
	Store.Open(1, Session, Receive);
	Store.Flush();
	TestFalse(TEXT("A damaged roll is refused instead of guessed"), Last.bOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxRoadJobSaveTest, "Calyx.ProfileStore.RoadJobs",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoadJobSaveTest::RunTest(const FString& Parameters)
{
	FTempProfileDb Temp;
	const FCalProgress First = CalyxGear::Starter(TEXT("Nerin"), MakeDistinctLook());
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Open empty save"), Last.bOk && !Last.bExists)) return false;
		Store.Create(1, Session, First, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Create original character"), Last.bOk)) return false;
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalSqlDatabase Db;
		if (!TestTrue(TEXT("Reproduce the previous schema in the fixture"),
			Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite)
			&& ExecRawSql(Db, TEXT("DROP TABLE town_gifts;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE town_projects;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE journal_jobs;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE journals;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE world_state;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE machine_parts;"))
			&& ExecRawSql(Db, TEXT("ALTER TABLE items DROP COLUMN pending;"))
			&& ExecRawSql(Db, TEXT("PRAGMA user_version = 2;")))) return false;
	}
	using V = ECalJobVerb;
	using S = ECalJobSite;
	FString Error;
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Upgraded character keeps its gear and mastery"), Last.bOk && Last.State == First)) return false;
		TestEqual(TEXT("The separately readable recovery snapshot retains v2"),
			QueryScalarInt(Temp.Path + TEXT(".pre-v3.bak.sqlite"), TEXT("PRAGMA user_version;")), int64(2));

		FCalProgress P = Last.State;
		if (!TestTrue(TEXT("Mechanic offers a job"), CalyxJobs::Act(P, V::Accept, S::Mechanic, 1, 0, Error))) return false;
		if (!TestTrue(TEXT("Check cargo"), CalyxJobs::Act(P, V::Use, S::Cart, 0, 0, Error))) return false;
		TestFalse(TEXT("Must also visit the ford"), CalyxJobs::Act(P, V::TurnIn, S::Mechanic, 1, 1, Error));
		Store.Commit(1, Session, P, TEXT("job_use"), FString(), Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Partial progress saved"), Last.bOk && Last.State.Journal == P.Journal)) return false;
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		FCalProgress P = Last.State;
		if (!TestTrue(TEXT("Come back to the same pinned job"), Last.bOk && P.Journal.Pinned == 1)) return false;
		if (!TestTrue(TEXT("Register ford"), CalyxJobs::Act(P, V::Use, S::Relay, 0, 0, Error))) return false;
		TestFalse(TEXT("The board cannot pay for mechanic work"), CalyxJobs::Act(P, V::TurnIn, S::Lodge, 1, 1, Error));
		if (!TestTrue(TEXT("Return to mechanic"), CalyxJobs::Act(P, V::TurnIn, S::Mechanic, 1, 1, Error))) return false;
		const FCalJobDef* Road = CalyxJobs::Find(1);
		if (!TestTrue(TEXT("Correct reward and next offer"), Road && P.XP == First.XP
			&& P.Shards == First.Shards + Road->RewardShards && CalyxJobs::Available(P, 2))) return false;
		const TArray<FCalGain> Pays = { CalyxExperience::Job(*Road, 1) };
		Store.Commit(1, Session, P, TEXT("job_turnin"), TEXT("job:1:1"), Receive, FString(), FCalTownGift(), Pays);
		Store.Flush();
		if (!TestTrue(TEXT("Turn-in paid with shared restore"), Last.bOk && Last.State.XP == First.XP + Road->RewardXP && Last.WorldRelays == CalyxJobs::FordRelay)) return false;
		const FCalProgress Paid = Last.State;
		Store.Commit(1, Session, P, TEXT("job_turnin"), TEXT("job:1:1"), Receive, FString(), FCalTownGift(), Pays);
		Store.Flush();
		TestTrue(TEXT("Retry returns same saved reward"), Last.bOk && Last.bDuplicate && Last.State == Paid);
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(2, Session, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("World repair survives a restart for a new arrival"), Last.bOk && !Last.bExists && Last.WorldRelays == CalyxJobs::FordRelay)) return false;
		FCalProgress Late = CalyxGear::Starter(TEXT("Renna"), MakeDistinctLook());
		Store.Create(2, Session, Late, Receive);
		Store.Flush();
		TestTrue(TEXT("The new player has no discovery or payout"), Last.bOk && Last.State.Journal.Discovered == 0 && Last.State.Journal.Jobs.IsEmpty());
		TestTrue(TEXT("Visit before taking the job"), CalyxJobs::Act(Late, V::Use, S::Relay, 0, 0, Error)
			&& CalyxJobs::Act(Late, V::Accept, S::Mechanic, 1, 0, Error)
			&& CalyxJobs::Act(Late, V::Use, S::Cart, 0, 0, Error)
			&& CalyxJobs::Act(Late, V::TurnIn, S::Mechanic, 1, 1, Error));
		// Each objective consumes only its own event. The bounty stays independent of the mechanic's chain.
		TestFalse(TEXT("A Sower job waits for the Fanear hand-in"), CalyxJobs::Available(Late, 4));
		if (!TestTrue(TEXT("Silence a fan and turn in"), CalyxJobs::Act(Late, V::Accept, S::Mechanic, 2, 0, Error)
			&& !CalyxJobs::Advance(Late, ECalJobEvent::Kill, TEXT("fanear"))
			&& CalyxJobs::Advance(Late, ECalJobEvent::BreakPart, TEXT("fanear_fan"))
			&& CalyxJobs::Act(Late, V::TurnIn, S::Mechanic, 2, 1, Error))) return false;
		if (!TestTrue(TEXT("Claim a personal Sower wreck"), CalyxJobs::Act(Late, V::Accept, S::Mechanic, 4, 0, Error)
			&& !CalyxJobs::Advance(Late, ECalJobEvent::Kill, TEXT("sower"))
			&& !CalyxJobs::Advance(Late, ECalJobEvent::Collect, TEXT("hound"))
			&& CalyxJobs::Advance(Late, ECalJobEvent::Collect, TEXT("sower"))
			&& CalyxJobs::Act(Late, V::TurnIn, S::Mechanic, 4, 1, Error))) return false;
		if (!TestTrue(TEXT("Redrock needs the passage and the Bull"), CalyxJobs::Act(Late, V::Accept, S::Mechanic, 5, 0, Error)
			&& CalyxJobs::Advance(Late, ECalJobEvent::ReachZone, TEXT("foundry"))
			&& !CalyxJobs::Act(Late, V::TurnIn, S::Mechanic, 5, 1, Error)
			&& CalyxJobs::Advance(Late, ECalJobEvent::Kill, TEXT("bull"))
			&& CalyxJobs::Act(Late, V::TurnIn, S::Mechanic, 5, 1, Error)
			&& !CalyxJobs::Available(Late, 5))) return false;
		TestTrue(TEXT("Accept and complete a bounty"), CalyxJobs::Act(Late, V::Accept, S::Lodge, 3, 0, Error)
			&& CalyxJobs::Advance(Late, ECalJobEvent::Kill, TEXT("hound"))
			&& CalyxJobs::Act(Late, V::TurnIn, S::Lodge, 3, 1, Error));
		TestTrue(TEXT("Start a new bounty"), CalyxJobs::Act(Late, V::Accept, S::Lodge, 3, 1, Error));
		TestFalse(TEXT("Old request cannot abandon the new run"), CalyxJobs::Act(Late, V::Abandon, S::None, 3, 1, Error));
		Store.Close(2, Session);
		Store.Flush();
	}
	return true;
}

// The Lodge's second job: open from the start, two clues in either order, each counted once, paid once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxLastShiftJobTest, "Calyx.ProfileStore.LastShift",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxLastShiftJobTest::RunTest(const FString& Parameters)
{
	using V = ECalJobVerb;
	using S = ECalJobSite;
	constexpr int32 Id = 6;
	const FCalJobDef* Job = CalyxJobs::Find(Id);
	if (!TestTrue(TEXT("The job is in the catalogue"), Job && Job->Giver == S::Lodge && !Job->bRepeatable && Job->Goals.Num() == 2)) return false;
	const FCalJobDef* FirstOnBoard = CalyxJobs::All().FindByPredicate([](const FCalJobDef& Def) { return Def.Giver == S::Lodge; });
	TestTrue(TEXT("The bounty is still first on the board"), FirstOnBoard && FirstOnBoard->Id == 3);
	TestTrue(TEXT("Saved site values have not moved"), uint8(S::Camp) == 5 && uint8(S::LostCart) == 6 && uint8(S::WestDepot) == 7);

	const FCalProgress First = CalyxGear::Starter(TEXT("Isha"), MakeDistinctLook());
	FString Error;
	for (const bool bCartFirst : { true, false })
	{
		const S Sites[] = { bCartFirst ? S::LostCart : S::WestDepot, bCartFirst ? S::WestDepot : S::LostCart };
		FTempProfileDb Temp;
		FCalSaveResult Last;
		auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
		{
			FCalyxProfileStore Store(Temp.Path);
			const FGuid Session = FGuid::NewGuid();
			Store.Open(1, Session, Receive);
			Store.Create(1, Session, First, Receive);
			Store.Flush();
			if (!TestTrue(TEXT("Create a new Seeker"), Last.bOk)) return false;

			FCalProgress P = Last.State;
			TestTrue(TEXT("A new Seeker can take it"), CalyxJobs::Available(P, Id));
			TestFalse(TEXT("Looking around without the job counts for nothing"), CalyxJobs::Act(P, V::Use, Sites[0], 0, 0, Error));
			TestFalse(TEXT("Nell does not hand out Lodge work"), CalyxJobs::Act(P, V::Accept, S::Mechanic, Id, 0, Error));
			TestTrue(TEXT("Refused requests change nothing"), P == Last.State);
			if (!TestTrue(TEXT("Take it from the board"), CalyxJobs::Act(P, V::Accept, S::Lodge, Id, 0, Error))) return false;
			TestTrue(TEXT("Nell's job can run beside it"), CalyxJobs::Act(P, V::Accept, S::Mechanic, 1, 0, Error));
			TestFalse(TEXT("Cannot take it twice"), CalyxJobs::Act(P, V::Accept, S::Lodge, Id, 1, Error));

			const FCalJournal Before = P.Journal;
			if (!TestTrue(TEXT("Find the first clue"), CalyxJobs::Act(P, V::Use, Sites[0], 0, 0, Error))) return false;
			const FString Clue = CalyxJobs::Clue(Before, P.Journal);
			TestFalse(TEXT("The first clue has words"), Clue.IsEmpty());
			const FCalJobRun* Road = CalyxJobs::Run(P.Journal, 1);
			TestTrue(TEXT("The old cart is not Nell's cart"), Road && Road->State == ECalJobState::Active && Road->Counts[0] == 0);

			const FCalProgress Once = P;
			TestFalse(TEXT("The same clue never counts twice"), CalyxJobs::Act(P, V::Use, Sites[0], 0, 0, Error));
			TestTrue(TEXT("A second look repeats the clue and saves nothing"), Error == Clue && P == Once && CalyxJobs::Clue(Once.Journal, P.Journal).IsEmpty());
			TestFalse(TEXT("One clue is not enough"), CalyxJobs::Act(P, V::TurnIn, S::Lodge, Id, 1, Error));

			Store.Commit(1, Session, P, TEXT("job_use"), FString(), Receive);
			Store.Flush();
			if (!TestTrue(TEXT("The first clue is saved"), Last.bOk && Last.State.Journal == P.Journal)) return false;
			Store.Close(1, Session);
			Store.Flush();
		}
		{
			FCalyxProfileStore Store(Temp.Path);
			const FGuid Session = FGuid::NewGuid();
			Store.Open(1, Session, Receive);
			Store.Flush();
			FCalProgress P = Last.State;
			const FCalJournal Before = P.Journal;
			if (!TestTrue(TEXT("Find the second clue after coming back"), Last.bOk && CalyxJobs::Act(P, V::Use, Sites[1], 0, 0, Error))) return false;
			TestFalse(TEXT("The second clue has words"), CalyxJobs::Clue(Before, P.Journal).IsEmpty());
			const FCalJobRun* Run = CalyxJobs::Run(P.Journal, Id);
			TestTrue(TEXT("Ready to hand in"), Run && Run->State == ECalJobState::Ready);
			TestFalse(TEXT("Nell does not pay for Lodge work"), CalyxJobs::Act(P, V::TurnIn, S::Mechanic, Id, 1, Error));
			if (!TestTrue(TEXT("Hand in at the board"), CalyxJobs::Act(P, V::TurnIn, S::Lodge, Id, 1, Error))) return false;
			TestTrue(TEXT("Paid exactly once"), P.XP == First.XP && P.Shards == First.Shards + Job->RewardShards);
			TestFalse(TEXT("No second payout"), CalyxJobs::Act(P, V::TurnIn, S::Lodge, Id, 1, Error));
			TestFalse(TEXT("Not offered again"), CalyxJobs::Available(P, Id));
			TestTrue(TEXT("The bounty is still open"), CalyxJobs::Available(P, 3));

			const TArray<FCalGain> Pays = { CalyxExperience::Job(*Job, 1) };
			Store.Commit(1, Session, P, TEXT("job_turnin"), TEXT("job:6:1"), Receive, FString(), FCalTownGift(), Pays);
			Store.Flush();
			if (!TestTrue(TEXT("The turn-in is saved and opens no relay"), Last.bOk && Last.State.XP == First.XP + Job->RewardXP && Last.WorldRelays == 0 && Last.State.Journal.Discovered == 0)) return false;
			const FCalProgress Paid = Last.State;
			Store.Commit(1, Session, P, TEXT("job_turnin"), TEXT("job:6:1"), Receive, FString(), FCalTownGift(), Pays);
			Store.Flush();
			TestTrue(TEXT("A retry cannot pay again"), Last.bOk && Last.bDuplicate && Last.State == Paid);
			Store.Close(1, Session);
			Store.Flush();
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxWorkshopSaveTest, "Calyx.ProfileStore.Workshop",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWorkshopSaveTest::RunTest(const FString& Parameters)
{
	FTempProfileDb Temp;
	const FCalProgress First = CalyxGear::Starter(TEXT("Tern"), MakeDistinctLook());
	const int32 Salves = CalyxGear::ItemCount(First, ECalItem::HealingSalve);
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	FString Error;
	for (int32 Visit = 0; Visit < 3; ++Visit)
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Open workshop save"), Last.bOk && Last.bExists == (Visit > 0))) return false;
		if (Visit == 0)
		{
			Store.Create(1, Session, First, Receive);
			Store.Flush();
			if (!TestTrue(TEXT("Create field worker"), Last.bOk)) return false;
		}

		FCalProgress P = Last.State;
		if (Visit > 0)
		{
			TestEqual(TEXT("Gathering skill survives relog"), P.ForagingXP, 50);
			TestEqual(TEXT("Stored ingredients"), CalyxCraft::LeafCount(P), Visit == 1 ? 2 : 0);
			TestEqual(TEXT("Stored salves"), CalyxGear::ItemCount(P, ECalItem::HealingSalve), Salves + Visit - 1);
			TestEqual(TEXT("Brewing skill survives relog"), P.BrewingXP, Visit == 1 ? 0 : 50);
		}
		if (Visit < 2)
		{
			const bool bGather = Visit == 0;
			const TCHAR* Action = bGather ? TEXT("gather") : TEXT("craft");
			const TCHAR* Receipt = bGather ? TEXT("gather:7:1") : TEXT("craft:1:2");
			if (!TestTrue(TEXT("Apply workshop rules"),
				bGather ? CalyxCraft::Gather(P, true, Error) : CalyxCraft::Make(P, 1, Error))) return false;
			Store.Commit(1, Session, P, Action, FString(), Receive);
			Store.Flush();
			TestFalse(TEXT("A receipt is required"), Last.bOk);
			Store.Commit(1, Session, P, Action, Receipt, Receive);
			Store.Flush();
			if (!TestTrue(TEXT("Write action once"), Last.bOk && !Last.bDuplicate)) return false;
			const FCalProgress After = Last.State;
			Store.Commit(1, Session, P, Action, Receipt, Receive);
			Store.Flush();
			TestTrue(TEXT("A retry cannot pay or charge twice"), Last.bOk && Last.bDuplicate && Last.State == After);
		}
		Store.Close(1, Session);
		Store.Flush();
	}
	TestEqual(TEXT("One receipt per action"), QueryScalarInt(Temp.Path,
		TEXT("SELECT COUNT(*) FROM grant_receipts WHERE grant_key IN ('gather:7:1','craft:1:2');")), int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxSignatureSaveTest, "Calyx.ProfileStore.SignatureReceipts",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSignatureSaveTest::RunTest(const FString& Parameters)
{
	FTempProfileDb Temp;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	FString Error;
	const uint32 Mantle = CalyxGear::SignatureBit(ECalItem::HoundMantle);
	auto AddMantle = [](FCalProgress& P)
	{
		FCalItemRow& Row = P.Items.AddDefaulted_GetRef();
		Row.Id = FGuid::NewGuid();
		Row.Kind = ECalItem::HoundMantle;
	};
	auto Visit = [&](TFunctionRef<void(FCalyxProfileStore&, const FGuid&)> Work)
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		const bool bOpened = TestTrue(TEXT("Open"), Last.bOk);
		if (bOpened) Work(Store, Session);
		Store.Close(1, Session);
		Store.Flush();
		return bOpened;
	};

	if (!Visit([&](FCalyxProfileStore& Store, const FGuid& Session)
	{
		FCalProgress First = CalyxGear::Starter(TEXT("Keeper"), FCalLook());
		AddMantle(First);
		Store.Create(1, Session, First, Receive);
		Store.Flush();
	})) return false;
	if (!Visit([&](FCalyxProfileStore& Store, const FGuid& Session)
	{
		TestEqual(TEXT("Owning a copy without a kill is not the reward"), Last.State.Signatures, 0u);
		FCalProgress P = Last.State;
		TestTrue(TEXT("First kill"), CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, 0, Error));
		Store.Commit(1, Session, P, TEXT("award"), TEXT("wreck-1"), Receive);
		Store.Flush();
		TestTrue(TEXT("Saved with the loot"), Last.bOk && Last.State.Signatures == Mantle);
		P = Last.State;
		while (const FCalItemRow* Row = P.Items.FindByPredicate([](const FCalItemRow& Item) { return Item.Kind == ECalItem::HoundMantle; }))
		{
			const FGuid Id = Row->Id;
			if (!TestTrue(TEXT("Scrap"), CalyxGear::Scrap(P, Id, Error))) return;
		}
		P.Signatures = 0; // A careless candidate cannot take it back.
		Store.Commit(1, Session, P, TEXT("scrap"), TEXT("scrap:test:3"), Receive);
		Store.Flush();
		TestTrue(TEXT("Never cleared"), Last.bOk && Last.State.Signatures == Mantle);
	})) return false;
	if (!Visit([&](FCalyxProfileStore& Store, const FGuid& Session)
	{
		FCalProgress P = Last.State;
		TestTrue(TEXT("Remembered after a restart"), P.Signatures == Mantle && !CalyxGear::Owns(P, ECalItem::HoundMantle));
		TestTrue(TEXT("Second kill"), CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, 0, Error)
			&& !CalyxGear::Owns(P, ECalItem::HoundMantle));
		AddMantle(P);
		Store.Commit(1, Session, P, TEXT("award"), TEXT("wreck-2"), Receive);
		Store.Flush();
		TestTrue(TEXT("Save a later copy"), Last.bOk);
	})) return false;
	TestEqual(TEXT("One receipt for the piece"), QueryScalarInt(Temp.Path,
		TEXT("SELECT COUNT(*) FROM grant_receipts WHERE grant_key = 'signature:12' AND action = 'signature';")), int64(1));

	// A save from before these receipts: awards, the piece in the bag, and nothing that says it was the reward.
	{
		FCalSqlDatabase Db;
		if (!TestTrue(TEXT("Make it an older save"), Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite)
			&& ExecRawSql(Db, TEXT("DELETE FROM grant_receipts WHERE action = 'signature';")))) return false;
		Db.Close();
	}
	if (!Visit([&](FCalyxProfileStore& Store, const FGuid& Session)
	{
		FCalProgress P = Last.State;
		TestEqual(TEXT("What an older character owns counts as received"), P.Signatures, Mantle);
		const FGuid Id = P.Items.FindByPredicate([](const FCalItemRow& Item) { return Item.Kind == ECalItem::HoundMantle; })->Id;
		TestTrue(TEXT("Scrap the last one"), CalyxGear::Scrap(P, Id, Error));
		Store.Commit(1, Session, P, TEXT("scrap"), TEXT("scrap:test:5"), Receive);
		Store.Flush();
		TestTrue(TEXT("Saved"), Last.bOk);
	})) return false;
	return Visit([&](FCalyxProfileStore&, const FGuid&)
	{
		TestEqual(TEXT("And stays received once it is gone"), Last.State.Signatures, Mantle);
	});
}

// The smith requests share one path: an accepted revision, one receipt, one saved change.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxSmithSaveTest, "Calyx.ProfileStore.SmithPresses",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSmithSaveTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("The current revision is accepted"), UCalyxProfileComponent::AcceptsPress(7, 7, 7));
	TestTrue(TEXT("Background job credit does not spoil a press"), UCalyxProfileComponent::AcceptsPress(7, 7, 9));
	TestFalse(TEXT("A press from before the last change is stale"), UCalyxProfileComponent::AcceptsPress(6, 7, 7));
	TestFalse(TEXT("A revision from the future is refused"), UCalyxProfileComponent::AcceptsPress(8, 7, 7));

	FTempProfileDb Temp;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	FString Error;
	FRandomStream Dice(5);
	FCalProgress First = CalyxGear::Starter(TEXT("Smith"), FCalLook());
	First.XP = CalyxGear::LevelXP(8);
	First.Shards = 20000;
	First.Salvage = 100;
	FCalItemRow Row = CalyxGear::Roll(ECalItem::ForgeVisor, 3, ECalRarity::Rare, Dice);
	Row.Id = FGuid::NewGuid();
	First.Items.Add(Row);

	FGuid Bought;
	FCalProgress Final;
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Create(1, Session, First, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Create"), Last.bOk)) return false;
		const CalyxGear::FShelfItem Offer = CalyxGear::Shelf(Last.State)[0];
		Bought = Offer.Row.Id;
		struct FPress { const TCHAR* Action; FGuid Item; };
		for (const FPress& Press : { FPress{ TEXT("temper"), Row.Id }, FPress{ TEXT("retune"), Row.Id }, FPress{ TEXT("retune_choice"), Row.Id }, FPress{ TEXT("buy"), Bought },
			FPress{ TEXT("scrap"), Row.Id }, FPress{ TEXT("scrap"), Bought } })
		{
			const FCalProgress Seen = Last.State;
			FCalProgress P = Seen;
			const FString Action = Press.Action;
			const bool bDone = Action == TEXT("temper") ? CalyxGear::Temper(P, Press.Item, Error)
				: Action == TEXT("retune") ? CalyxGear::Retune(P, Press.Item, 77, Error)
				: Action == TEXT("retune_choice") ? CalyxGear::Choose(P, Press.Item, true, Error)
				: Action == TEXT("buy") ? CalyxGear::Buy(P, 0, Press.Item, Error) : CalyxGear::Scrap(P, Press.Item, Error);
			if (!TestTrue(Action + TEXT(" is allowed"), bDone)) return false;
			const FString Receipt = UCalyxProfileComponent::SmithReceipt(Press.Action, Press.Item, Seen.Revision);
			Store.Commit(1, Session, P, Action, Receipt, Receive);
			Store.Flush();
			if (!TestTrue(Action + TEXT(" is saved once"), Last.bOk && !Last.bDuplicate && Last.State.Revision == Seen.Revision + 1)) return false;
			const FCalProgress After = Last.State;
			Store.Commit(1, Session, P, Action, Receipt, Receive);
			Store.Flush();
			TestTrue(Action + TEXT(": a double press changes nothing"), Last.bOk && Last.bDuplicate && Last.State == After);
			Store.Commit(1, Session, P, Action, Receipt + TEXT("x"), Receive);
			Store.Flush();
			TestTrue(Action + TEXT(": a stale revision is refused"), !Last.bOk && Last.State == After);
			TestFalse(Action + TEXT(": the client's old revision is refused first"),
				UCalyxProfileComponent::AcceptsPress(Seen.Revision, After.Revision, After.Revision));
		}
		// The shard report needs to know what each change was worth, and which machine paid.
		const int32 Had = Last.State.Shards;
		FCalProgress P = Last.State;
		TestTrue(TEXT("Claim a wreck"), CalyxGear::Award(P, TEXT("hound"), 0, ECalyxWeapon::Spear, 21, Error));
		Store.Commit(1, Session, P, TEXT("award"), TEXT("wreck-21"), Receive, TEXT("two words"));
		Store.Flush();
		TestFalse(TEXT("A source is one plain word"), Last.bOk);
		Store.Commit(1, Session, P, TEXT("award"), TEXT("wreck-21"), Receive, TEXT("hound"));
		Store.Flush();
		if (!TestTrue(TEXT("Claim is saved"), Last.bOk)) return false;
		const FString Note = QueryScalarString(Temp.Path, TEXT("SELECT summary FROM audit_log WHERE action = 'award';"));
		TestTrue(TEXT("The audit log names the machine"), Note.EndsWith(TEXT(" from:hound"), ESearchCase::CaseSensitive));
		TestTrue(TEXT("And the change"), Note.Contains(FString::Printf(TEXT("shards:%d:%d "), Had, Last.State.Shards), ESearchCase::CaseSensitive));
		TestEqual(TEXT("Every press that moved shards says so"), QueryScalarInt(Temp.Path,
			TEXT("SELECT COUNT(*) FROM audit_log WHERE summary LIKE '%shards:%';")), int64(6));
		Final = Last.State;
		Store.Close(1, Session);
		Store.Flush();
	}
	FCalyxProfileStore Store(Temp.Path);
	const FGuid Session = FGuid::NewGuid();
	Store.Open(1, Session, Receive);
	Store.Flush();
	TestTrue(TEXT("Everything survives a restart"), Last.bOk && Last.State == Final);
	TestTrue(TEXT("A scrapped purchase is still sold"), !CalyxGear::Find(Last.State, Bought)
		&& CalyxGear::Shelf(Last.State)[0].Row.Id == Bought && CalyxGear::Shelf(Last.State)[0].bSold);
	FCalProgress Again = Last.State;
	TestFalse(TEXT("Nell does not sell it twice"), CalyxGear::Buy(Again, 0, Bought, Error));
	Store.Close(1, Session);
	Store.Flush();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxTownSaveTest, "Calyx.ProfileStore.Town",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxTownSaveTest::RunTest(const FString& Parameters)
{
	using S = ECalTownSupply;
	constexpr int32 Id = CalyxTown::Lanterns;
	const FCalTownSum Bill = CalyxTown::Find(Id)->Bill;
	FTempProfileDb Temp;
	FString Error;
	FRandomStream Dice(11);
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	auto Count = [&Temp](const TCHAR* Sql) { return QueryScalarInt(Temp.Path, Sql); };

	FCalProgress First = CalyxGear::Starter(TEXT("Ada"), FCalLook());
	First.Shards = Bill.Shards + 1000;
	First.Salvage = Bill.Salvage + 10;
	FCalItemRow Row = CalyxGear::Roll(ECalItem::ForgeVisor, 9, ECalRarity::Epic, Dice);
	Row.Id = FGuid::NewGuid();
	First.Items.Add(Row);
	Row = FCalItemRow();
	Row.Id = FGuid::NewGuid();
	Row.Kind = ECalItem::Sunleaf;
	Row.Quantity = CalyxGear::MaxSunleaf;
	First.Items.Add(Row);
	FCalProgress Second = CalyxGear::Starter(TEXT("Bram"), FCalLook());
	Second.Shards = 5000;
	Second.Items.Add(Row);
	Second.Items.Last().Id = FGuid::NewGuid();
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		TestTrue(TEXT("A new world has an untouched board"), Last.Town.IsSet() && Last.Town->bKnown && Last.Town->Works.IsEmpty());
		Store.Create(1, Session, First, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Create"), Last.bOk)) return false;
		First = Last.State;
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalSqlDatabase Db;
		if (!TestTrue(TEXT("Put version 4 back"), Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite)
			&& ExecRawSql(Db, TEXT("DROP TABLE town_gifts;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE town_projects;"))
			&& ExecRawSql(Db, TEXT("DROP TABLE machine_parts;"))
			&& ExecRawSql(Db, TEXT("ALTER TABLE items DROP COLUMN pending;"))
			&& ExecRawSql(Db, TEXT("PRAGMA user_version = 4;")))) return false;
	}

	FCalProgress BramEnd;
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Ada = FGuid::NewGuid(), Bram = FGuid::NewGuid();
		Store.Open(1, Ada, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("A version 4 save keeps every item, quality and roll"), Last.bOk && Last.State == First)) return false;
		TestEqual(TEXT("It is version 7 now"), Count(TEXT("PRAGMA user_version;")), int64(7));
		TestEqual(TEXT("A version 4 copy is kept"), QueryScalarInt(Temp.Path + TEXT(".pre-v5.bak.sqlite"), TEXT("PRAGMA user_version;")), int64(4));
		Store.Open(2, Bram, Receive);
		Store.Create(2, Bram, Second, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("A second Seeker"), Last.bOk)) return false;
		Second = Last.State;

		// What a press does: take it from the giver, and put the same on the board.
		auto Give = [&](int32 Slot, FGuid Session, const FCalProgress& From, S Supply, int32 Amount, int32 Claim, const FString& Receipt)
		{
			FCalProgress P = From;
			CalyxTown::Take(P, Supply, Amount, Error);
			FCalTownGift Gift;
			Gift.Project = Id;
			Gift.Sum.Of(Supply) = Claim;
			Store.Commit(Slot, Session, P, TEXT("town_give"), Receipt, Receive, FString(), Gift);
			Store.Flush();
			return P;
		};

		const FCalProgress Paid = Give(1, Ada, First, S::Shards, 500, 500, TEXT("town_give:1:a"));
		if (!TestTrue(TEXT("The first gift is saved"), Last.bOk && !Last.bDuplicate && Last.State.Shards == First.Shards - 500)) return false;
		First = Last.State;
		TestTrue(TEXT("And is on the board under the giver's name"), Last.Town.IsSet() && Last.Town->Works.Num() == 1
			&& Last.Town->Works[0].Given == FCalTownSum(500, 0, 0) && Last.Town->Works[0].Givers.Num() == 1 && Last.Town->Works[0].Givers[0].Name == TEXT("Ada"));
		TestTrue(TEXT("The audit log says where the shards went"), QueryScalarString(Temp.Path,
			TEXT("SELECT summary FROM audit_log WHERE action = 'town_give';")).EndsWith(TEXT(" town:1"), ESearchCase::CaseSensitive));

		FCalTownGift Same;
		Same.Project = Id;
		Same.Sum.Shards = 500;
		Store.Commit(1, Ada, Paid, TEXT("town_give"), TEXT("town_give:1:a"), Receive, FString(), Same);
		Store.Flush();
		TestTrue(TEXT("The same press again pays nothing and adds nothing"), Last.bOk && Last.bDuplicate && Last.State == First
			&& Count(TEXT("SELECT shards FROM town_projects;")) == 500);

		Give(1, Ada, First, S::Shards, 10, 400, TEXT("town_give:1:lie"));
		TestTrue(TEXT("The board cannot be given more than was paid"), !Last.bOk && Last.State == First);
		Give(1, Ada, First, S::Shards, 400, 10, TEXT("town_give:1:loss"));
		TestTrue(TEXT("Nor less"), !Last.bOk && Last.State == First);
		FCalProgress Quiet = First;
		Quiet.Shards -= 50;
		Store.Commit(1, Ada, Quiet, TEXT("town_give"), TEXT("town_give:1:none"), Receive);
		Store.Flush();
		TestFalse(TEXT("A gift has to name its project"), Last.bOk);
		Store.Commit(1, Ada, Quiet, TEXT("craft"), TEXT("craft:x"), Receive, FString(), Same);
		Store.Flush();
		TestFalse(TEXT("Nothing else can put a gift on the board"), Last.bOk);

		Give(2, Bram, Second, S::Sunleaf, 30, 30, TEXT("town_give:1:b"));
		if (!TestTrue(TEXT("Somebody else gives Sunleaf"), Last.bOk)) return false;
		Second = Last.State;
		Give(1, Ada, First, S::Sunleaf, 30, 30, TEXT("town_give:1:c"));
		First = Last.State;
		TestTrue(TEXT("Both are on the same bill"), Last.bOk && Last.Town->Works[0].Given == FCalTownSum(500, 0, 60) && Last.Town->Works[0].Givers.Num() == 2);

		// Two people press for the last shards at once. The first is taken; the second keeps theirs.
		Give(1, Ada, First, S::Shards, Bill.Shards - 600, Bill.Shards - 600, TEXT("town_give:1:d"));
		First = Last.State;
		Give(1, Ada, First, S::Shards, 100, 100, TEXT("town_give:1:e"));
		First = Last.State;
		TestTrue(TEXT("The shards are all there"), Last.bOk && CalyxTown::Left(*Last.Town, Id) == FCalTownSum(0, Bill.Salvage, 0) && !Last.Town->Works[0].bDone);
		const int64 Receipts = Count(TEXT("SELECT COUNT(*) FROM grant_receipts;")), Audits = Count(TEXT("SELECT COUNT(*) FROM audit_log;"));
		Give(2, Bram, Second, S::Shards, 100, 100, TEXT("town_give:1:f"));
		TestTrue(TEXT("A gift that came too late stays in the giver's pocket"), !Last.bOk && Last.State == Second && !Last.Error.IsEmpty());
		TestTrue(TEXT("They are shown the board as it is now"), Last.Town.IsSet() && Last.Town->Works[0].Given.Shards == Bill.Shards);
		TestTrue(TEXT("And nothing of it was written"), Count(TEXT("SELECT COUNT(*) FROM grant_receipts;")) == Receipts
			&& Count(TEXT("SELECT COUNT(*) FROM audit_log;")) == Audits && Count(TEXT("SELECT shards FROM town_projects;")) == Bill.Shards);

		Give(1, Ada, First, S::Salvage, Bill.Salvage, Bill.Salvage, TEXT("town_give:1:g"));
		First = Last.State;
		TestTrue(TEXT("The last gift finishes it"), Last.bOk && CalyxTown::IsDone(*Last.Town, Id));
		const FString Finished = QueryScalarString(Temp.Path, TEXT("SELECT completed_utc FROM town_projects;"));
		for (const S Supply : { S::Shards, S::Salvage })
		{
			Give(1, Ada, First, Supply, 1, 1, FString::Printf(TEXT("town_give:1:h%d"), int32(Supply)));
			TestTrue(TEXT("A finished project takes nothing more"), !Last.bOk && Last.State == First);
		}
		TestTrue(TEXT("It was finished once"), !Finished.IsEmpty() && QueryScalarString(Temp.Path, TEXT("SELECT completed_utc FROM town_projects;")) == Finished);
		TestEqual(TEXT("The board holds exactly what its givers gave"), Count(
			TEXT("SELECT COUNT(*) FROM town_projects p WHERE shards = (SELECT SUM(shards) FROM town_gifts WHERE project_id = p.project_id) ")
			TEXT("AND salvage = (SELECT SUM(salvage) FROM town_gifts) AND sunleaf = (SELECT SUM(sunleaf) FROM town_gifts);")), int64(1));
		BramEnd = Second;
		Store.Close(1, Ada);
		Store.Close(2, Bram);
		Store.Flush();
	}
	FCalyxProfileStore Store(Temp.Path);
	const FGuid Session = FGuid::NewGuid();
	Store.Open(2, Session, Receive);
	Store.Flush();
	TestTrue(TEXT("After a restart the next Seeker finds it finished"), Last.bOk && Last.State == BramEnd && Last.Town.IsSet() && CalyxTown::IsDone(*Last.Town, Id)
		&& Last.Town->Works[0].Given == Bill && Last.Town->Works[0].Givers.Num() == 2 && Last.Town->Works[0].Givers[0].Name == TEXT("Ada"));
	TestTrue(TEXT("No second copy of the save is made"), !IFileManager::Get().FileExists(*(Temp.Path + TEXT(".pre-v5.bak.2.sqlite"))));
	Store.Close(2, Session);
	Store.Flush();
	return true;
}

// Machine parts: earned with the wreck's own receipt, spent once, and never made up or lost along the way.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxCommissionSaveTest, "Calyx.ProfileStore.Commission",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCommissionSaveTest::RunTest(const FString& Parameters)
{
	constexpr int32 Valve = CalyxCommission::BullValve;
	const FCalCommission Order = CalyxCommission::Orders()[0];
	FTempProfileDb Temp;
	FString Error;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	auto Count = [&Temp](const TCHAR* Sql) { return QueryScalarInt(Temp.Path, Sql); };
	FCalProgress First = CalyxGear::Starter(TEXT("Vale"), FCalLook());
	First.XP = CalyxGear::LevelXP(6);
	First.Shards = 9000;
	First.Salvage = 200;
	FRandomStream Dice(4);
	FCalItemRow Row = CalyxGear::Roll(ECalItem::ForgeVisor, 6, ECalRarity::Epic, Dice);
	Row.Id = FGuid::NewGuid();
	First.Items.Add(Row);
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Create(1, Session, First, Receive);
		Store.Flush();
		if (!TestTrue(TEXT("Create"), Last.bOk)) return false;
		First = Last.State;
		Store.Close(1, Session);
		Store.Flush();
	}
	{
		FCalSqlDatabase Db;
		if (!TestTrue(TEXT("Put version 5 back, with a fault in the way"), Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite)
			&& ExecRawSql(Db, TEXT("DROP TABLE machine_parts;"))
			&& ExecRawSql(Db, TEXT("ALTER TABLE items DROP COLUMN pending;"))
			&& ExecRawSql(Db, TEXT("CREATE VIEW machine_parts AS SELECT 1 AS x;"))
			&& ExecRawSql(Db, *FString::Printf(TEXT("UPDATE characters SET xp = %d;"), CalyxGear::SkillLevelXP(6))) // level 6 on the table of that time
			&& ExecRawSql(Db, TEXT("PRAGMA user_version = 5;")))) return false;
	}
	{
		AddExpectedMessage(TEXT("FCalyxProfileStore schema initialization failed"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0, false);
		FCalyxProfileStore Store(Temp.Path);
		Store.Open(1, FGuid::NewGuid(), Receive);
		Store.Flush();
		TestFalse(TEXT("A migration that fails does not open the save"), Last.bOk);
	}
	TestTrue(TEXT("And leaves all of version 5 as it was"), Count(TEXT("PRAGMA user_version;")) == 5
		&& Count(TEXT("SELECT COUNT(*) FROM pragma_table_info('items') WHERE name = 'pending';")) == 0);
	{
		FCalSqlDatabase Db;
		if (!TestTrue(TEXT("Clear the fault"), Db.Open(*Temp.Path, ECalSqlOpenMode::ReadWrite) && ExecRawSql(Db, TEXT("DROP VIEW machine_parts;")))) return false;
	}

	auto Copies = [&Temp]()
	{
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *(Temp.Path + TEXT(".pre-v*")), true, false);
		return Found.Num();
	};
	int32 CopiesMade = 0;
	FCalProgress Final;
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		CopiesMade = Copies();
		if (!TestTrue(TEXT("The second try keeps every item, quality and roll"), Last.bOk && Last.State == First)) return false;
		TestEqual(TEXT("It is version 7 now"), Count(TEXT("PRAGMA user_version;")), int64(7));
		TestEqual(TEXT("A version 5 copy is kept"), QueryScalarInt(Temp.Path + TEXT(".pre-v6.bak.sqlite"), TEXT("PRAGMA user_version;")), int64(5));
		auto Save = [&](const FCalProgress& P, const TCHAR* Action, const FString& Receipt)
		{
			Store.Commit(1, Session, P, Action, Receipt, Receive, FString(Action) == TEXT("award") ? FString(TEXT("bellow_bull")) : FString());
			Store.Flush();
			return Last.bOk && !Last.bDuplicate;
		};

		FCalProgress P = First;
		TestTrue(TEXT("Claim a Bull with both valves broken"), CalyxGear::Award(P, TEXT("bellow_bull"), 3, ECalyxWeapon::Spear, 21, Error));
		if (!TestTrue(TEXT("It gives two valves"), Save(P, TEXT("award"), TEXT("bull-1")) && CalyxCommission::Count(Last.State, Valve) == 2)) return false;
		const FCalProgress Claimed = Last.State;
		Save(P, TEXT("award"), TEXT("bull-1"));
		TestTrue(TEXT("The same wreck gives them once"), Last.bDuplicate && Last.State == Claimed && Count(TEXT("SELECT quantity FROM machine_parts;")) == 2);
		TestTrue(TEXT("The audit log counts them"), QueryScalarString(Temp.Path, TEXT("SELECT summary FROM audit_log WHERE grant_key = 'bull-1';")).Contains(TEXT("part_1:0:2"), ESearchCase::CaseSensitive));

		P = Last.State;
		P.Parts[0].Count = Order.Count + 5;
		for (const TCHAR* Action : { TEXT("scrap"), TEXT("buy"), TEXT("commission"), TEXT("equip") })
			TestTrue(FString::Printf(TEXT("%s cannot add a part"), Action), !Save(P, Action, FString(TEXT("x:")) + Action) && Last.State == Claimed);
		if (!TestTrue(TEXT("More wrecks can"), Save(P, TEXT("award"), TEXT("bull-2")))) return false;

		const FCalProgress Rich = Last.State;
		P = Rich;
		P.Parts[0].Count -= Order.Count;
		for (const TCHAR* Action : { TEXT("scrap"), TEXT("award"), TEXT("equip") })
			TestTrue(FString::Printf(TEXT("%s cannot spend a part"), Action), !Save(P, Action, FString(TEXT("y:")) + Action) && Last.State == Rich);

		FGuid Made;
		P = Rich;
		if (!TestTrue(TEXT("Order a Reed Crown"), CalyxCommission::Make(P, Order.Id, ECalItem::ReedCrown, 5, Made, Error))) return false;
		FCalProgress Cheat = P;
		Cheat.Parts = Rich.Parts;
		TestTrue(TEXT("An order that keeps its parts is refused"), !Save(Cheat, TEXT("commission"), TEXT("commission:1:cheat")) && Last.State == Rich);
		Cheat.Parts[0].Count -= 1;
		TestTrue(TEXT("So is one that pays too few"), !Save(Cheat, TEXT("commission"), TEXT("commission:1:cheap")) && Last.State == Rich);
		TestTrue(TEXT("And one without a receipt"), !Save(P, TEXT("commission"), FString()) && Count(TEXT("SELECT quantity FROM machine_parts;")) == CalyxCommission::Count(Rich, Valve));
		const FString Receipt = UCalyxProfileComponent::SmithReceipt(TEXT("commission"), FString::FromInt(Order.Id), Rich.Revision);
		if (!TestTrue(TEXT("The order is saved"), Save(P, TEXT("commission"), Receipt))) return false;
		const FCalProgress Paid = Last.State;
		const CalyxGear::FPrice Price = CalyxCommission::Price(Rich, Order);
		TestTrue(TEXT("For exactly its price"), CalyxCommission::Count(Paid, Valve) == 5 && Paid.Shards == Rich.Shards - Price.Shards
			&& Paid.Salvage == Rich.Salvage - Price.Salvage && CalyxGear::Find(Paid, Made));
		Save(P, TEXT("commission"), Receipt);
		TestTrue(TEXT("A double press makes one piece"), Last.bDuplicate && Last.State == Paid);
		TestTrue(TEXT("The same parts under another receipt are refused"), !Save(P, TEXT("commission"), Receipt + TEXT("x")) && Last.State == Paid);
		TestFalse(TEXT("The client's old revision is refused first"), UCalyxProfileComponent::AcceptsPress(Rich.Revision, Paid.Revision, Paid.Revision));
		P = Paid;
		TestTrue(TEXT("What is left does not pay for another"), !CalyxCommission::Make(P, Order.Id, ECalItem::ReedCrown, 5, Made, Error) && P == Paid);
		TestEqual(TEXT("One receipt, one audit row"), Count(TEXT("SELECT (SELECT COUNT(*) FROM grant_receipts WHERE action = 'commission') * 10 + (SELECT COUNT(*) FROM audit_log WHERE action = 'commission');")), int64(11));
		Final = Paid;
		Store.Close(1, Session);
		Store.Flush();
	}
	FCalyxProfileStore Store(Temp.Path);
	const FGuid Session = FGuid::NewGuid();
	Store.Open(1, Session, Receive);
	Store.Flush();
	TestTrue(TEXT("Parts and piece survive a restart"), Last.bOk && Last.State == Final);
	TestEqual(TEXT("Opening it again makes no further copy"), Copies(), CopiesMade);
	Store.Close(1, Session);
	Store.Flush();
	return true;
}

// A retune that is paid for waits in the save. Nothing but the choice itself may end it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxRetuneSaveTest, "Calyx.ProfileStore.Retune",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRetuneSaveTest::RunTest(const FString& Parameters)
{
	FTempProfileDb Temp;
	FString Error;
	FCalSaveResult Last;
	auto Receive = [&Last](FCalSaveResult Result) { Last = MoveTemp(Result); };
	FCalProgress First = CalyxGear::Starter(TEXT("Wren"), FCalLook());
	First.XP = CalyxGear::LevelXP(10);
	First.Shards = 9000;
	First.Salvage = 200;
	FRandomStream Dice(8);
	FCalItemRow Made = CalyxGear::Roll(ECalItem::ForgeVisor, 9, ECalRarity::Epic, Dice);
	Made.Id = FGuid::NewGuid();
	const FGuid Id = Made.Id;
	First.Items.Add(Made);
	int32 Receipts = 0;

	// Each visit is a new store on the same file: a restart.
	auto Visit = [&](TFunctionRef<bool(TFunctionRef<bool(const FCalProgress&, const TCHAR*)>)> Do)
	{
		FCalyxProfileStore Store(Temp.Path);
		const FGuid Session = FGuid::NewGuid();
		Store.Open(1, Session, Receive);
		Store.Flush();
		if (!Last.bExists)
		{
			Store.Create(1, Session, First, Receive);
			Store.Flush();
		}
		if (!TestTrue(TEXT("The Seeker is there"), Last.bOk)) return false;
		const bool bDone = Do([&](const FCalProgress& P, const TCHAR* Action)
		{
			Store.Commit(1, Session, P, Action, FString::Printf(TEXT("%s:test:%d"), Action, ++Receipts), Receive);
			Store.Flush();
			return Last.bOk && !Last.bDuplicate;
		});
		Store.Close(1, Session);
		Store.Flush();
		return bDone;
	};
	const auto Piece = [&Id](FCalProgress& P) -> FCalItemRow& { return *P.Items.FindByPredicate([&Id](const FCalItemRow& It) { return It.Id == Id; }); };

	FCalProgress Waiting;
	if (!Visit([&](auto Save)
	{
		const FCalProgress Before = Last.State;
		FCalProgress P = Before;
		if (!TestTrue(TEXT("Retune, holding a stat"), CalyxGear::Retune(P, Id, 31, Error, Piece(P).Affixes[1].Stat))) return false;
		FCalProgress Cheat = P;
		Piece(Cheat).Affixes = Piece(Cheat).Pending;
		TestTrue(TEXT("A retune cannot put the new stats on at once"), !Save(Cheat, TEXT("retune")) && Last.State == Before);
		TestTrue(TEXT("No other work can offer new stats"), !Save(P, TEXT("temper")) && Last.State == Before);
		if (!TestTrue(TEXT("The retune is saved"), Save(P, TEXT("retune")))) return false;
		Waiting = Last.State;
		return TestTrue(TEXT("Paid, and waiting"), Waiting.Shards == Before.Shards - CalyxGear::RetunePrice(Piece(P), true).Shards && Piece(Waiting).Pending == Piece(P).Pending);
	})) return false;

	for (const bool bNew : { false, true })
	{
		if (!Visit([&](auto Save)
		{
			if (!TestTrue(TEXT("The choice survives a restart, roll for roll"), Last.State == Waiting && Piece(Last.State).Pending.Num() == 3)) return false;
			for (const TCHAR* Action : { TEXT("equip"), TEXT("temper"), TEXT("scrap"), TEXT("retune") })
			{
				FCalProgress P = Waiting;
				Piece(P).Pending.Reset();
				TestTrue(FString(Action) + TEXT(" cannot drop the choice"), !Save(P, Action) && Last.State == Waiting);
				Piece(P).Affixes = Piece(Waiting).Pending;
				TestTrue(FString(Action) + TEXT(" cannot make it"), !Save(P, Action) && Last.State == Waiting);
				P = Waiting;
				P.Items.RemoveAll([&Id](const FCalItemRow& It) { return It.Id == Id; });
				TestTrue(FString(Action) + TEXT(" cannot lose the piece"), !Save(P, Action) && Last.State == Waiting);
			}
			FCalProgress P = Waiting;
			Piece(P).Pending = Piece(P).Affixes;
			TestTrue(TEXT("The offer cannot be swapped for another"), !Save(P, TEXT("retune")) && Last.State == Waiting);
			P = Waiting;
			Piece(P).Affixes[0].Value = Piece(P).Affixes[0].Value > 1 ? Piece(P).Affixes[0].Value - 1 : 2;
			Piece(P).Pending.Reset();
			TestTrue(TEXT("A choice is one of the two, nothing else"), !Save(P, TEXT("retune_choice")) && Last.State == Waiting);

			P = Waiting;
			if (!TestTrue(TEXT("Choose"), CalyxGear::Choose(P, Id, bNew, Error) && Save(P, TEXT("retune_choice")))) return false;
			TestTrue(TEXT("The chosen stats are on it"), Piece(Last.State).Pending.IsEmpty() && Piece(Last.State).Affixes == (bNew ? Piece(Waiting).Pending : Piece(Waiting).Affixes)
				&& Last.State.Shards == Waiting.Shards && Last.State.Salvage == Waiting.Salvage);
			TestTrue(TEXT("The audit log says which"), QueryScalarString(Temp.Path, TEXT("SELECT summary FROM audit_log WHERE action = 'retune_choice' ORDER BY rowid DESC LIMIT 1;"))
				.Contains(bNew ? TEXT("kept:new") : TEXT("kept:old"), ESearchCase::CaseSensitive));
			if (bNew) return true;
			// Once more for the other answer.
			P = Last.State;
			if (!TestTrue(TEXT("Retune again"), CalyxGear::Retune(P, Id, 47, Error) && Save(P, TEXT("retune")))) return false;
			Waiting = Last.State;
			return true;
		})) return false;
	}
	return Visit([&](auto) { return TestTrue(TEXT("The new stats survive a restart"), Piece(Last.State).Pending.IsEmpty() && Piece(Last.State).Affixes == Piece(Waiting).Pending); });
}

#endif // WITH_DEV_AUTOMATION_TESTS
