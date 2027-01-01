#pragma once

#include "CoreMinimal.h"

/** Non-secret append-only audit row recorded inside each committed ledger mutation. */
struct FCalHuntAuditRow
{
	int64 Id = 0;
	FString CreatedUtc;
	FString Action;
	FString GuestId;
	FString EncounterKey;
	FString Kind;
	int32 SalvageDelta = 0;
	int32 SalvageTotal = 0;
	uint8 SalvageMask = 0;
	bool bOwnsMantle = false;
	bool bMantleEquipped = false;
};

/**
 * Game-thread-only authority SQLite transaction boundary for Part 4 session-scoped guest hunt loot.
 *
 * Scope & invariants:
 * - Owned once per authoritative server UWorld; never opened on clients.
 * - Defaults to a private in-memory SQLite database (":memory:"); no user files or persistent accounts.
 * - Lazily opens the ":memory:" schema on first operation if not yet connected.
 * - Every mutation executes inside a SQLite BEGIN IMMEDIATE transaction with bound parameters,
 *   writes an append-only audit_log row on state change, and rolls back atomically (fail-closed) on error.
 * - Stores only non-secret session loot state (never guest handles, auth tokens, or display names).
 */
class FCalHuntLedger
{
public:
	static constexpr uint8 EligiblePartMask = 0x03u; // bit 0 and bit 1 only
	static constexpr int32 MaxGuestIdLength = 64;
	static constexpr int32 MaxEncounterKeyLength = 128;
	static constexpr int32 MaxKindLength = 64;

	FCalHuntLedger();
	~FCalHuntLedger();

	FCalHuntLedger(const FCalHuntLedger&) = delete;
	FCalHuntLedger& operator=(const FCalHuntLedger&) = delete;
	FCalHuntLedger(FCalHuntLedger&& Other);
	FCalHuntLedger& operator=(FCalHuntLedger&& Other);

	/**
	 * Opens the SQLite ledger and ensures its schema exists (defaults to ":memory:").
	 * Fails closed if already open, called off the game thread, or given an empty/invalid path.
	 */
	bool Open(const FString& DatabasePath = TEXT(":memory:"));

	/** Closes the SQLite database connection if open. Safe to call repeatedly. */
	void Close();

	/** True when a SQLite connection is currently open and initialized. */
	bool IsOpen() const;

	/**
	 * Atomically grants a personal salvage receipt for (GuestId, EncounterKey) at most once.
	 * Salvage units = 1 base + 1 per eligible detached part bit set in (SalvageMask & 0x03).
	 * When bMantle is true (Scrap-Hound), grants or re-equips the single session mantle.
	 * Appends an audit_log row in the same BEGIN IMMEDIATE transaction.
	 * OutTotal receives the guest's cumulative salvage total only when committed (returns true).
	 */
	bool Grant(
		const FString& GuestId,
		const FString& EncounterKey,
		const FString& Kind,
		uint8 SalvageMask,
		bool bMantle,
		int32& OutTotal);

	/**
	 * Atomically updates a guest's equipped mantle state inside BEGIN IMMEDIATE.
	 * Returns false if the guest is missing or does not own a mantle.
	 * Appends an audit_log row whenever equipped state changes; idempotent (returns true, no new audit row) if unchanged.
	 */
	bool SetMantleEquipped(const FString& GuestId, bool bEquipped);

	/**
	 * Authority reconnect read: populates OutTotal, bOwns, and bEquipped for GuestId.
	 * Always resets outputs to (0, false, false) first. Opens ":memory:" lazily if disconnected.
	 * Returns true only when GuestId has a committed ledger row.
	 */
	bool Restore(const FString& GuestId, int32& OutTotal, bool& bOwns, bool& bEquipped);

	/** Returns the number of committed audit_log rows (0 if unopened, INDEX_NONE on error). */
	int32 AuditRowCount() const;

	/** Reads committed audit_log rows in ascending id order (returns true with empty OutRows if unopened). */
	bool ReadAuditLog(TArray<FCalHuntAuditRow>& OutRows) const;

	/** Computes salvage units for a kill: 1 base + 1 per eligible bit in (SalvageMask & 0x03). */
	static int32 ComputeSalvageUnits(uint8 SalvageMask);

	/** Validates a non-empty, bounded, printable, whitespace-free stable identifier. */
	static bool IsValidStableId(const FString& Value, int32 MaxLength);

#if WITH_EDITOR
	/** Editor-only hook for CalyxHuntLedgerChecks() to inject SQLite triggers for rollback verification. */
	bool ExecuteEditorTestSql(const TCHAR* Sql);
#endif

private:
	bool EnsureOpen();
	void CloseInternal();

	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
