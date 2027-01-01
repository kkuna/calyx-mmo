#pragma once

#include "CoreMinimal.h"

enum class ECalSqlOpenMode : uint8
{
	ReadOnly,
	ReadWrite,
	ReadWriteCreate,
};

enum class ECalSqlStepResult : uint8
{
	Error,
	Busy,
	Row,
	Done,
};

enum class ECalSqlColumnType : uint8
{
	Integer,
	Float,
	String,
	Blob,
	Null,
};

/**
 * Minimal RAII prepared statement wrapper backed by system WinSQLite3 on Win64.
 * No SQLiteCore symbols are referenced, avoiding symbol collisions in packaged builds.
 */
class FCalSqlStatement
{
public:
	FCalSqlStatement() = default;
	~FCalSqlStatement();

	FCalSqlStatement(const FCalSqlStatement&) = delete;
	FCalSqlStatement& operator=(const FCalSqlStatement&) = delete;

	FCalSqlStatement(FCalSqlStatement&& Other) noexcept;
	FCalSqlStatement& operator=(FCalSqlStatement&& Other) noexcept;

	bool IsValid() const { return StmtHandle != nullptr; }
	bool Destroy();
	void Reset();
	void ClearBindings();

	// 1-based SQLite parameter bindings (?1, ?2, ...). Text uses SQLITE_TRANSIENT.
	bool SetBindingValueByIndex(int32 Index, int32 Value);
	bool SetBindingValueByIndex(int32 Index, int64 Value);
	bool SetBindingValueByIndex(int32 Index, double Value);
	bool SetBindingValueByIndex(int32 Index, const TCHAR* Value);
	bool SetBindingValueByIndex(int32 Index, const FString& Value);
	bool SetBindingValueByIndex(int32 Index); // Binds SQL NULL.

	ECalSqlStepResult Step(int32* OutErrorCode = nullptr);

	// 0-based SQLite result column getters.
	bool GetColumnValueByIndex(int32 Index, int32& OutValue) const;
	bool GetColumnValueByIndex(int32 Index, int64& OutValue) const;
	bool GetColumnValueByIndex(int32 Index, float& OutValue) const;
	bool GetColumnValueByIndex(int32 Index, double& OutValue) const;
	bool GetColumnValueByIndex(int32 Index, FString& OutValue) const;
	bool GetColumnTypeByIndex(int32 Index, ECalSqlColumnType& OutType) const;

private:
	friend class FCalSqlDatabase;
	explicit FCalSqlStatement(void* InStmtHandle) noexcept
		: StmtHandle(InStmtHandle)
	{
	}

	bool IsValidColumnIndex(int32 Index) const;

	void* StmtHandle = nullptr;
};

/**
 * Minimal RAII SQLite database wrapper backed by dynamically resolved System32 winsqlite3.dll on Win64.
 * Supports real OS file locking and WAL mode independently of UE's embedded SQLiteCore VFS.
 */
class FCalSqlDatabase
{
public:
	FCalSqlDatabase() = default;
	~FCalSqlDatabase();

	FCalSqlDatabase(const FCalSqlDatabase&) = delete;
	FCalSqlDatabase& operator=(const FCalSqlDatabase&) = delete;

	FCalSqlDatabase(FCalSqlDatabase&& Other) noexcept;
	FCalSqlDatabase& operator=(FCalSqlDatabase&& Other) noexcept;

	bool IsValid() const { return DbHandle != nullptr; }
	bool Open(const TCHAR* InFilename, ECalSqlOpenMode InOpenMode = ECalSqlOpenMode::ReadWriteCreate);
	bool Close();

	FCalSqlStatement PrepareStatement(const TCHAR* InSql);

	FString GetLastError() const;
	static FString GetErrorForCode(int32 ResultCode);

private:
	void* DbHandle = nullptr;
	FString LastOpenError;
};
