#pragma once

#if WITH_EDITOR

#include "Calyx.h"
#include "CalyxHuntLedger.h"

/**
 * Self-contained editor rules check for FCalHuntLedger.
 * Verifies lazy :memory: open, salvage mask math, unique grants, split guests,
 * mantle ownership/toggles/re-equip, reconnect restore, true SQLite transaction rollback,
 * independent per-world ledgers, bound-parameter safety, and audit_log integrity.
 */
inline bool CalyxHuntLedgerChecks()
{
	auto Require = [](bool bCondition, const TCHAR* Label) -> bool
	{
		if (!bCondition)
		{
			UE_LOG(LogCalyx, Error, TEXT("CalyxHuntLedgerChecks failed: %s"), Label);
			return false;
		}
		return true;
	};

	// 1. Lazy open on first operation (Restore, SetMantleEquipped, and Grant).
	{
		FCalHuntLedger LazyRestore;
		if (!Require(!LazyRestore.IsOpen(), TEXT("Fresh ledger starts closed"))) return false;
		int32 Total = 99;
		bool bOwns = true;
		bool bEquipped = true;
		if (!Require(!LazyRestore.Restore(TEXT("g_missing"), Total, bOwns, bEquipped), TEXT("Missing guest Restore returns false"))) return false;
		if (!Require(LazyRestore.IsOpen(), TEXT("Restore lazily opens :memory: schema"))) return false;
		if (!Require(Total == 0 && !bOwns && !bEquipped, TEXT("Missing guest Restore zeroes outputs"))) return false;
		if (!Require(LazyRestore.AuditRowCount() == 0, TEXT("No audit rows after Restore miss"))) return false;

		FCalHuntLedger LazyToggle;
		if (!Require(!LazyToggle.SetMantleEquipped(TEXT("g_missing"), true), TEXT("SetMantleEquipped fails on missing guest"))) return false;
		if (!Require(LazyToggle.IsOpen(), TEXT("SetMantleEquipped lazily opens :memory: schema"))) return false;
		if (!Require(LazyToggle.AuditRowCount() == 0, TEXT("No audit rows after missing SetMantleEquipped"))) return false;

		FCalHuntLedger LazyGrant;
		int32 GrantTotal = -1;
		if (!Require(LazyGrant.Grant(TEXT("g_lazy"), TEXT("hound_0:1"), TEXT("Scrap-Hound"), 0x00, true, GrantTotal), TEXT("Grant lazily opens :memory: schema"))) return false;
		if (!Require(LazyGrant.IsOpen() && GrantTotal == 1, TEXT("Lazy Grant committed base salvage = 1"))) return false;
		if (!Require(LazyGrant.AuditRowCount() == 1, TEXT("Lazy Grant recorded 1 audit row"))) return false;
	}

	// 2. Open path validation & fail-closed double-open.
	{
		FCalHuntLedger Ledger;
		if (!Require(!Ledger.Open(TEXT("")), TEXT("Empty DB path rejected"))) return false;
		if (!Require(!Ledger.Open(TEXT("   ")), TEXT("Whitespace DB path rejected"))) return false;
		if (!Require(!Ledger.Open(TEXT(" :memory: ")), TEXT("Untrimmed DB path rejected"))) return false;
		if (!Require(Ledger.Open(), TEXT("Default :memory: Open succeeds"))) return false;
		if (!Require(!Ledger.Open(), TEXT("Second Open while already open fails closed"))) return false;
		Ledger.Close();
		if (!Require(!Ledger.IsOpen(), TEXT("Close marks ledger closed"))) return false;
		if (!Require(Ledger.Open(), TEXT("Re-open after Close succeeds"))) return false;
	}

	// 3. Salvage part mask math, duplicate rejection, split guests, toggles, Hound re-equip, Restore, and audit rows.
	{
		FCalHuntLedger Ledger;
		const FString GuestA = TEXT("g_alpha01");
		const FString GuestB = TEXT("g_beta02");
		const FString GuestSpecial = TEXT("g_quote'semi;dash--"); // Bound-parameter safety check

		// Validation rejections write zero audit rows.
		int32 Scratch = 777;
		if (!Require(!Ledger.Grant(TEXT(""), TEXT("enc:1"), TEXT("Fanear"), 0x00, false, Scratch), TEXT("Empty GuestId rejected"))) return false;
		if (!Require(!Ledger.Grant(GuestA, TEXT(""), TEXT("Fanear"), 0x00, false, Scratch), TEXT("Empty EncounterKey rejected"))) return false;
		if (!Require(!Ledger.Grant(GuestA, TEXT("enc:1"), TEXT(""), 0x00, false, Scratch), TEXT("Empty Kind rejected"))) return false;
		if (!Require(!Ledger.Grant(TEXT("bad id"), TEXT("enc:1"), TEXT("Fanear"), 0x00, false, Scratch), TEXT("Whitespace GuestId rejected"))) return false;
		if (!Require(!Ledger.Grant(GuestA, TEXT("bad\nkey"), TEXT("Fanear"), 0x00, false, Scratch), TEXT("Control-char EncounterKey rejected"))) return false;
		if (!Require(Scratch == 777, TEXT("OutTotal untouched on rejected Grant"))) return false;
		if (!Require(Ledger.AuditRowCount() == 0, TEXT("Rejected Grants write 0 audit rows"))) return false;

		// Non-Hound kill for GuestA (Fanear, bit0+bit1 broken plus higher bit2 ignored -> 1 + 2 = 3 salvage, no mantle).
		int32 TotalA = 0;
		if (!Require(Ledger.Grant(GuestA, TEXT("fanear_0:1"), TEXT("Fanear"), 0x07u, false, TotalA), TEXT("Fanear Grant succeeds"))) return false;
		if (!Require(TotalA == 3, TEXT("Fanear 0x07 masks to bit0+bit1 -> 3 salvage"))) return false;

		// Non-owner cannot toggle mantle.
		if (!Require(!Ledger.SetMantleEquipped(GuestA, true), TEXT("Non-owner cannot equip mantle"))) return false;
		if (!Require(!Ledger.SetMantleEquipped(GuestA, false), TEXT("Non-owner cannot unequip mantle"))) return false;
		if (!Require(Ledger.AuditRowCount() == 1, TEXT("Failed mantle toggles add no audit rows"))) return false;

		// Split guests on the same Hound encounter: GuestA and GuestB both claim once with bit0 broken (+2 each).
		if (!Require(Ledger.Grant(GuestA, TEXT("hound_0:1"), TEXT("Scrap-Hound"), 0x01u, true, TotalA), TEXT("GuestA Hound Grant succeeds"))) return false;
		if (!Require(TotalA == 5, TEXT("GuestA cumulative salvage = 3 + 2 = 5"))) return false;

		int32 TotalB = 0;
		if (!Require(Ledger.Grant(GuestB, TEXT("hound_0:1"), TEXT("Scrap-Hound"), 0x02u, true, TotalB), TEXT("GuestB split Hound Grant succeeds"))) return false;
		if (!Require(TotalB == 2, TEXT("GuestB salvage = 1 + 1 (bit1) = 2"))) return false;

		// GuestA toggles mantle off, idempotent off adds no audit row.
		if (!Require(Ledger.SetMantleEquipped(GuestA, false), TEXT("GuestA unequip mantle succeeds"))) return false;
		const int32 AuditBeforeIdempotent = Ledger.AuditRowCount();
		if (!Require(AuditBeforeIdempotent == 4, TEXT("Expected 4 audit rows before idempotent toggle"))) return false;
		if (!Require(Ledger.SetMantleEquipped(GuestA, false), TEXT("Idempotent unequip succeeds"))) return false;
		if (!Require(Ledger.AuditRowCount() == AuditBeforeIdempotent, TEXT("Idempotent unequip adds no audit row"))) return false;

		// Duplicate Grant for GuestA on hound_0:1 must fail, keep OutTotal untouched, keep mantle unequipped, and add no audit row.
		int32 DupOut = 555;
		if (!Require(!Ledger.Grant(GuestA, TEXT("hound_0:1"), TEXT("Scrap-Hound"), 0x03u, true, DupOut), TEXT("Duplicate Grant rejected"))) return false;
		if (!Require(DupOut == 555, TEXT("Duplicate Grant leaves OutTotal untouched"))) return false;
		if (!Require(Ledger.AuditRowCount() == AuditBeforeIdempotent, TEXT("Duplicate Grant adds no audit row"))) return false;

		int32 RestTotal = 0;
		bool bOwns = false;
		bool bEquipped = false;
		if (!Require(Ledger.Restore(GuestA, RestTotal, bOwns, bEquipped), TEXT("Restore GuestA succeeds"))) return false;
		if (!Require(RestTotal == 5 && bOwns && !bEquipped, TEXT("Duplicate Hound claim did not add salvage or re-equip mantle"))) return false;

		// Non-Hound kill (Sower, mask 0x00 -> +1) preserves GuestA's unequipped mantle state.
		if (!Require(Ledger.Grant(GuestA, TEXT("sower_0:1"), TEXT("Sower"), 0x00u, false, TotalA), TEXT("Sower Grant succeeds"))) return false;
		if (!Require(TotalA == 6, TEXT("GuestA cumulative salvage = 5 + 1 = 6"))) return false;
		if (!Require(Ledger.Restore(GuestA, RestTotal, bOwns, bEquipped), TEXT("Restore GuestA after Sower succeeds"))) return false;
		if (!Require(RestTotal == 6 && bOwns && !bEquipped, TEXT("Sower kill keeps mantle unequipped"))) return false;

		// New Hound life (hound_0:2) re-equips GuestA's single session mantle.
		if (!Require(Ledger.Grant(GuestA, TEXT("hound_0:2"), TEXT("Scrap-Hound"), 0x00u, true, TotalA), TEXT("Second Hound Grant succeeds"))) return false;
		if (!Require(TotalA == 7, TEXT("GuestA cumulative salvage = 6 + 1 = 7"))) return false;
		if (!Require(Ledger.Restore(GuestA, RestTotal, bOwns, bEquipped), TEXT("Restore GuestA after second Hound succeeds"))) return false;
		if (!Require(RestTotal == 7 && bOwns && bEquipped, TEXT("Second Hound kill re-equipped mantle"))) return false;

		// Toggle GuestB off then back on and verify Restore.
		if (!Require(Ledger.SetMantleEquipped(GuestB, false), TEXT("GuestB unequip succeeds"))) return false;
		if (!Require(Ledger.SetMantleEquipped(GuestB, true), TEXT("GuestB re-equip succeeds"))) return false;
		if (!Require(Ledger.Restore(GuestB, RestTotal, bOwns, bEquipped), TEXT("Restore GuestB succeeds"))) return false;
		if (!Require(RestTotal == 2 && bOwns && bEquipped, TEXT("GuestB state matches after toggles"))) return false;

		// SQL metacharacter ID safely handled via bound parameters.
		int32 SpecialTotal = 0;
		if (!Require(Ledger.Grant(GuestSpecial, TEXT("sower_1:1'drop;--"), TEXT("Sower"), 0x01u, false, SpecialTotal), TEXT("Bound-param metacharacter Grant succeeds"))) return false;
		if (!Require(SpecialTotal == 2, TEXT("Metacharacter Grant salvage = 2"))) return false;
		if (!Require(Ledger.Restore(GuestSpecial, RestTotal, bOwns, bEquipped), TEXT("Restore metacharacter guest succeeds"))) return false;
		if (!Require(RestTotal == 2 && !bOwns && !bEquipped, TEXT("Metacharacter guest restored cleanly"))) return false;

		// Inspect full audit_log sequence.
		TArray<FCalHuntAuditRow> AuditRows;
		if (!Require(Ledger.ReadAuditLog(AuditRows), TEXT("ReadAuditLog succeeds"))) return false;
		if (!Require(AuditRows.Num() == 9, TEXT("Expected 9 committed audit rows"))) return false;
		for (int32 i = 0; i < AuditRows.Num(); ++i)
		{
			if (!Require(!AuditRows[i].CreatedUtc.IsEmpty(), TEXT("Audit row has non-empty CreatedUtc"))) return false;
			if (i > 0 && !Require(AuditRows[i].Id > AuditRows[i - 1].Id, TEXT("Audit row ids strictly increase"))) return false;
		}
		if (!Require(AuditRows[0].Action == TEXT("hunt_grant") && AuditRows[0].SalvageDelta == 3 && AuditRows[0].SalvageMask == 3 && !AuditRows[0].bOwnsMantle, TEXT("Audit[0] matches Fanear grant"))) return false;
		if (!Require(AuditRows[1].Action == TEXT("hunt_grant") && AuditRows[1].GuestId == GuestA && AuditRows[1].SalvageTotal == 5 && AuditRows[1].bOwnsMantle && AuditRows[1].bMantleEquipped, TEXT("Audit[1] matches GuestA Hound grant"))) return false;
		if (!Require(AuditRows[3].Action == TEXT("mantle_unequip") && AuditRows[3].GuestId == GuestA && AuditRows[3].SalvageDelta == 0 && !AuditRows[3].bMantleEquipped, TEXT("Audit[3] matches GuestA unequip"))) return false;
		if (!Require(AuditRows[7].Action == TEXT("mantle_equip") && AuditRows[7].GuestId == GuestB && AuditRows[7].bMantleEquipped, TEXT("Audit[7] matches GuestB equip"))) return false;
	}

	// 4. Atomic mid-transaction SQLite error rollback (receipt + guest_loot + audit_log all roll back together).
	{
		FCalHuntLedger Ledger;
		const FString Guest = TEXT("g_rollback");
		int32 Total = 0;
		if (!Require(Ledger.Grant(Guest, TEXT("hound_rb:1"), TEXT("Scrap-Hound"), 0x00u, true, Total) && Total == 1, TEXT("Initial rollback-test Grant succeeds"))) return false;
		const int32 BaselineAudit = Ledger.AuditRowCount();

		// Inject failure on audit_log INSERT (the last statement inside BEGIN IMMEDIATE, after receipt & guest_loot writes).
		if (!Require(Ledger.ExecuteEditorTestSql(
				TEXT("CREATE TRIGGER cal_test_fail_audit BEFORE INSERT ON audit_log BEGIN SELECT RAISE(ABORT, 'injected_audit_fail'); END;")),
				TEXT("Injected audit failure trigger")))
		{
			return false;
		}

		// Grant fails atomically -> must roll back BOTH hunt_receipts and guest_loot.
		int32 FailedTotal = 888;
		if (!Require(!Ledger.Grant(Guest, TEXT("fanear_rb:2"), TEXT("Fanear"), 0x03u, false, FailedTotal), TEXT("Injected audit failure fails Grant"))) return false;
		if (!Require(FailedTotal == 888, TEXT("Failed Grant leaves OutTotal untouched"))) return false;

		int32 RestTotal = 0;
		bool bOwns = false;
		bool bEquipped = false;
		if (!Require(Ledger.Restore(Guest, RestTotal, bOwns, bEquipped), TEXT("Restore after failed Grant succeeds"))) return false;
		if (!Require(RestTotal == 1 && bOwns && bEquipped, TEXT("Failed Grant rolled back guest_loot salvage"))) return false;
		if (!Require(Ledger.AuditRowCount() == BaselineAudit, TEXT("Failed Grant added no audit rows"))) return false;

		// SetMantleEquipped fails atomically -> must roll back guest_loot.mantle_equipped.
		if (!Require(!Ledger.SetMantleEquipped(Guest, false), TEXT("Injected audit failure fails SetMantleEquipped"))) return false;
		if (!Require(Ledger.Restore(Guest, RestTotal, bOwns, bEquipped), TEXT("Restore after failed SetMantleEquipped succeeds"))) return false;
		if (!Require(RestTotal == 1 && bOwns && bEquipped, TEXT("Failed SetMantleEquipped rolled back mantle_equipped"))) return false;
		if (!Require(Ledger.AuditRowCount() == BaselineAudit, TEXT("Failed SetMantleEquipped added no audit rows"))) return false;

		// Remove trigger and retry the exact same EncounterKey + toggle -> proves hunt_receipts was rolled back too.
		if (!Require(Ledger.ExecuteEditorTestSql(TEXT("DROP TRIGGER cal_test_fail_audit;")), TEXT("Dropped audit failure trigger"))) return false;
		if (!Require(Ledger.Grant(Guest, TEXT("fanear_rb:2"), TEXT("Fanear"), 0x03u, false, Total), TEXT("Retry of rolled-back EncounterKey succeeds"))) return false;
		if (!Require(Total == 4, TEXT("Retry Grant totaled 1 + 3 = 4"))) return false;
		if (!Require(Ledger.SetMantleEquipped(Guest, false), TEXT("Retry SetMantleEquipped succeeds"))) return false;
		if (!Require(Ledger.Restore(Guest, RestTotal, bOwns, bEquipped) && RestTotal == 4 && bOwns && !bEquipped, TEXT("State matches after retries"))) return false;
		if (!Require(Ledger.AuditRowCount() == BaselineAudit + 2, TEXT("Audit count increased by 2 after retries"))) return false;
	}

	// 5. Independent ledgers (one per server UWorld, isolated :memory: databases).
	{
		FCalHuntLedger WorldA;
		FCalHuntLedger WorldB;

		int32 TotalA = 0;
		int32 TotalB = 0;
		if (!Require(WorldA.Grant(TEXT("g_shared"), TEXT("hound_0:1"), TEXT("Scrap-Hound"), 0x01u, true, TotalA) && TotalA == 2, TEXT("WorldA Grant succeeds"))) return false;

		int32 RestTotal = 0;
		bool bOwns = false;
		bool bEquipped = false;
		if (!Require(!WorldB.Restore(TEXT("g_shared"), RestTotal, bOwns, bEquipped), TEXT("WorldB does not see WorldA guest"))) return false;
		if (!Require(WorldB.AuditRowCount() == 0, TEXT("WorldB audit_log isolated from WorldA"))) return false;

		// WorldB can grant the same (GuestId, EncounterKey) independently.
		if (!Require(WorldB.Grant(TEXT("g_shared"), TEXT("hound_0:1"), TEXT("Scrap-Hound"), 0x00u, false, TotalB) && TotalB == 1, TEXT("WorldB independent Grant succeeds"))) return false;
		if (!Require(WorldA.Restore(TEXT("g_shared"), RestTotal, bOwns, bEquipped) && RestTotal == 2 && bOwns && bEquipped, TEXT("WorldA unaffected by WorldB"))) return false;
		if (!Require(WorldB.Restore(TEXT("g_shared"), RestTotal, bOwns, bEquipped) && RestTotal == 1 && !bOwns && !bEquipped, TEXT("WorldB unaffected by WorldA"))) return false;

		WorldA.Close();
		if (!Require(WorldB.Restore(TEXT("g_shared"), RestTotal, bOwns, bEquipped) && RestTotal == 1, TEXT("Closing WorldA does not affect WorldB"))) return false;
	}

	return true;
}

#endif // WITH_EDITOR
