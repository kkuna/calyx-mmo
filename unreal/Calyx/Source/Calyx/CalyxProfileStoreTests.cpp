#include "CalyxProfileStore.h"

#include "CalyxGear.h"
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
		IFileManager::Get().Delete(*Path, false, true, true);
		IFileManager::Get().Delete(*(Path + TEXT("-wal")), false, true, true);
		IFileManager::Get().Delete(*(Path + TEXT("-shm")), false, true, true);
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

		// Verify WAL mode, normalized tables, and hashed session token (raw Guid never persisted).
		TestEqual(TEXT("SQLite journal_mode is WAL"), QueryScalarString(TempDb.Path, TEXT("PRAGMA journal_mode;")).ToLower(), FString(TEXT("wal")));
		static const TCHAR* RequiredTables[] = {
			TEXT("accounts"), TEXT("sessions"), TEXT("characters"),
			TEXT("weapon_mastery"), TEXT("professions"), TEXT("items"),
			TEXT("grant_receipts"), TEXT("audit_log")
		};
		for (const TCHAR* Table : RequiredTables)
		{
			const FString Sql = FString::Printf(TEXT("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='%s';"), Table);
			TestEqual(FString::Printf(TEXT("Table '%s' exists"), Table), QueryScalarInt(TempDb.Path, *Sql), static_cast<int64>(1));
		}
		const FString StoredDigest = QueryScalarString(TempDb.Path, TEXT("SELECT token_digest FROM sessions LIMIT 1;"));
		TestEqual(TEXT("Session digest is 64-char BLAKE3 hex"), StoredDigest.Len(), 64);
		TestFalse(TEXT("Raw session Guid is never stored in sessions"), StoredDigest.Contains(Session1.ToString(EGuidFormats::Digits)));

		// 2. Create character on slot 1.
		const FCalProgress Initial = CalyxGear::Starter(TEXT("Rowan"), MakeDistinctLook());
		FCalSaveResult CreateRes;
		Store.Create(1, Session1, Initial, [&](FCalSaveResult Res) { CreateRes = MoveTemp(Res); });
		Store.Flush();

		TestTrue(TEXT("Create succeeded"), CreateRes.bOk);
		TestTrue(TEXT("Create sets bExists"), CreateRes.bExists);
		TestFalse(TEXT("Create sets bDuplicate=false"), CreateRes.bDuplicate);
		TestEqual(TEXT("Created revision is 1"), CreateRes.State.Revision, 1);
		TestTrue(TEXT("Created state matches starter"), CreateRes.State == Initial);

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
		SavedCheckpoint.bBow = true;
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
		TestEqual(TEXT("Reopened checkpoint active weapon matches"), ReopenRes.Checkpoint.bBow, SavedCheckpoint.bBow);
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
	Rev3Candidate.XP += 50;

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
		Cp1.bBow = true;
		Cp1.Sequence = 1;

		FCalSaveResult Cp1Res;
		Store.Checkpoint(1, SessionA, Cp1, [&](FCalSaveResult Res) { Cp1Res = MoveTemp(Res); });

		FCalProgress LaneBCand = CreateA.State;
		LaneBCand.Shards += 40;
		LaneBCand.XP += 120;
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

#endif // WITH_DEV_AUTOMATION_TESTS
