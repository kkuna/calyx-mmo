#include "CalyxSql.h"

#include "Calyx.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Math/NumericLimits.h"
#include "Misc/Paths.h"

#include <type_traits>

#if PLATFORM_WINDOWS

#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
// SDK 26100 uses sqlite3_filename in declarations targeting Windows 10,
// but guards the typedef with the newer Windows 11 target version.
#if defined(NTDDI_WIN11_ZN) && NTDDI_VERSION < NTDDI_WIN11_ZN
using sqlite3_filename = const char*;
#endif
#include <winsqlite/winsqlite3.h>
THIRD_PARTY_INCLUDES_END

namespace
{
struct FWinSqliteApi
{
	HMODULE Module = nullptr;
	bool bValid = false;
	FString LoadError;

	decltype(&::sqlite3_initialize) Initialize = nullptr;
	decltype(&::sqlite3_open_v2) OpenV2 = nullptr;
	decltype(&::sqlite3_close) Close = nullptr;
	decltype(&::sqlite3_prepare_v2) PrepareV2 = nullptr;
	decltype(&::sqlite3_finalize) Finalize = nullptr;
	decltype(&::sqlite3_reset) Reset = nullptr;
	decltype(&::sqlite3_clear_bindings) ClearBindings = nullptr;
	decltype(&::sqlite3_step) Step = nullptr;
	decltype(&::sqlite3_bind_int64) BindInt64 = nullptr;
	decltype(&::sqlite3_bind_double) BindDouble = nullptr;
	decltype(&::sqlite3_bind_text) BindText = nullptr;
	decltype(&::sqlite3_bind_null) BindNull = nullptr;
	decltype(&::sqlite3_column_count) ColumnCount = nullptr;
	decltype(&::sqlite3_column_type) ColumnType = nullptr;
	decltype(&::sqlite3_column_int64) ColumnInt64 = nullptr;
	decltype(&::sqlite3_column_double) ColumnDouble = nullptr;
	decltype(&::sqlite3_column_text) ColumnText = nullptr;
	decltype(&::sqlite3_column_bytes) ColumnBytes = nullptr;
	decltype(&::sqlite3_errmsg) Errmsg = nullptr;
	decltype(&::sqlite3_errstr) Errstr = nullptr;

	FWinSqliteApi()
	{
		// Load exclusively from Windows System32 so no untrusted DLL on PATH/CWD can be loaded
		// and no sqlite3_* symbols are linked into the binary (avoiding collisions with SQLiteCore).
		Module = ::LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!Module)
		{
			const DWORD Err = ::GetLastError();
			LoadError = FString::Printf(TEXT("Failed to load System32\\winsqlite3.dll (Win32 error %lu)"), static_cast<unsigned long>(Err));
			UE_LOG(LogCalyx, Error, TEXT("FCalSqlDatabase: %s"), *LoadError);
			return;
		}

		FString Missing;
		auto Resolve = [&](const char* ProcName, auto& OutFn) -> bool
		{
			using FnType = std::remove_reference_t<decltype(OutFn)>;
			OutFn = reinterpret_cast<FnType>(FPlatformProcess::GetDllExport(Module, ANSI_TO_TCHAR(ProcName)));
			if (!OutFn)
			{
				if (!Missing.IsEmpty())
				{
					Missing += TEXT(", ");
				}
				Missing += ANSI_TO_TCHAR(ProcName);
				return false;
			}
			return true;
		};

		bool bAllFound = true;
		bAllFound &= Resolve("sqlite3_initialize", Initialize);
		bAllFound &= Resolve("sqlite3_open_v2", OpenV2);
		bAllFound &= Resolve("sqlite3_close", Close);
		bAllFound &= Resolve("sqlite3_prepare_v2", PrepareV2);
		bAllFound &= Resolve("sqlite3_finalize", Finalize);
		bAllFound &= Resolve("sqlite3_reset", Reset);
		bAllFound &= Resolve("sqlite3_clear_bindings", ClearBindings);
		bAllFound &= Resolve("sqlite3_step", Step);
		bAllFound &= Resolve("sqlite3_bind_int64", BindInt64);
		bAllFound &= Resolve("sqlite3_bind_double", BindDouble);
		bAllFound &= Resolve("sqlite3_bind_text", BindText);
		bAllFound &= Resolve("sqlite3_bind_null", BindNull);
		bAllFound &= Resolve("sqlite3_column_count", ColumnCount);
		bAllFound &= Resolve("sqlite3_column_type", ColumnType);
		bAllFound &= Resolve("sqlite3_column_int64", ColumnInt64);
		bAllFound &= Resolve("sqlite3_column_double", ColumnDouble);
		bAllFound &= Resolve("sqlite3_column_text", ColumnText);
		bAllFound &= Resolve("sqlite3_column_bytes", ColumnBytes);
		bAllFound &= Resolve("sqlite3_errmsg", Errmsg);
		bAllFound &= Resolve("sqlite3_errstr", Errstr);

		if (!bAllFound)
		{
			::FreeLibrary(Module);
			Module = nullptr;
			LoadError = FString::Printf(TEXT("System32\\winsqlite3.dll is missing required exports: %s"), *Missing);
			UE_LOG(LogCalyx, Error, TEXT("FCalSqlDatabase: %s"), *LoadError);
			return;
		}

		const int32 InitCode = Initialize();
		if (InitCode != SQLITE_OK)
		{
			const char* ErrStr = Errstr(InitCode);
			const FString ErrMsg = ErrStr ? FString(StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(ErrStr)).Get()) : FString(TEXT("unknown"));
			LoadError = FString::Printf(TEXT("WinSQLite3 initialization failed (%d: %s)"), InitCode, *ErrMsg);
			::FreeLibrary(Module);
			Module = nullptr;
			UE_LOG(LogCalyx, Error, TEXT("FCalSqlDatabase: %s"), *LoadError);
			return;
		}

		bValid = true;
	}
};

const FWinSqliteApi& GetWinSqliteApi()
{
	static const FWinSqliteApi Api;
	return Api;
}

sqlite3* AsDb(void* Handle)
{
	return static_cast<sqlite3*>(Handle);
}

sqlite3_stmt* AsStmt(void* Handle)
{
	return static_cast<sqlite3_stmt*>(Handle);
}

FString Utf8BytesToFString(const char* Data, int32 NumBytes)
{
	if (!Data || NumBytes <= 0)
	{
		return FString();
	}
	auto Converted = StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Data), NumBytes);
	return FString(FStringView(Converted.Get(), Converted.Length()));
}

bool IsMemoryFilename(const TCHAR* Filename)
{
	return Filename && FCString::Strcmp(Filename, TEXT(":memory:")) == 0;
}
} // namespace

#include "Windows/HideWindowsPlatformTypes.h"

FCalSqlStatement::~FCalSqlStatement()
{
	Destroy();
}

FCalSqlStatement::FCalSqlStatement(FCalSqlStatement&& Other) noexcept
	: StmtHandle(Other.StmtHandle)
{
	Other.StmtHandle = nullptr;
}

FCalSqlStatement& FCalSqlStatement::operator=(FCalSqlStatement&& Other) noexcept
{
	if (this != &Other)
	{
		Destroy();
		StmtHandle = Other.StmtHandle;
		Other.StmtHandle = nullptr;
	}
	return *this;
}

bool FCalSqlStatement::Destroy()
{
	if (!StmtHandle)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	sqlite3_stmt* Stmt = AsStmt(StmtHandle);
	StmtHandle = nullptr;
	if (Api.bValid)
	{
		Api.Finalize(Stmt);
	}
	return true;
}

void FCalSqlStatement::Reset()
{
	if (!StmtHandle)
	{
		return;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (Api.bValid)
	{
		Api.Reset(AsStmt(StmtHandle));
	}
}

void FCalSqlStatement::ClearBindings()
{
	if (!StmtHandle)
	{
		return;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (Api.bValid)
	{
		Api.ClearBindings(AsStmt(StmtHandle));
	}
}

bool FCalSqlStatement::SetBindingValueByIndex(int32 Index, int32 Value)
{
	return SetBindingValueByIndex(Index, static_cast<int64>(Value));
}

bool FCalSqlStatement::SetBindingValueByIndex(int32 Index, int64 Value)
{
	if (!StmtHandle || Index < 1)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	return Api.bValid && Api.BindInt64(AsStmt(StmtHandle), Index, static_cast<sqlite3_int64>(Value)) == SQLITE_OK;
}

bool FCalSqlStatement::SetBindingValueByIndex(int32 Index, double Value)
{
	if (!StmtHandle || Index < 1)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	return Api.bValid && Api.BindDouble(AsStmt(StmtHandle), Index, Value) == SQLITE_OK;
}

bool FCalSqlStatement::SetBindingValueByIndex(int32 Index, const TCHAR* Value)
{
	if (!StmtHandle || Index < 1 || !Value)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (!Api.bValid)
	{
		return false;
	}
	const int32 CharLen = FCString::Strlen(Value);
	auto Utf8 = StringCast<UTF8CHAR>(Value, CharLen);
	const char* Data = (Utf8.Length() > 0) ? reinterpret_cast<const char*>(Utf8.Get()) : "";
	return Api.BindText(AsStmt(StmtHandle), Index, Data, Utf8.Length(), SQLITE_TRANSIENT) == SQLITE_OK;
}

bool FCalSqlStatement::SetBindingValueByIndex(int32 Index, const FString& Value)
{
	if (!StmtHandle || Index < 1)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (!Api.bValid)
	{
		return false;
	}
	auto Utf8 = StringCast<UTF8CHAR>(*Value, Value.Len());
	const char* Data = (Utf8.Length() > 0) ? reinterpret_cast<const char*>(Utf8.Get()) : "";
	return Api.BindText(AsStmt(StmtHandle), Index, Data, Utf8.Length(), SQLITE_TRANSIENT) == SQLITE_OK;
}

bool FCalSqlStatement::SetBindingValueByIndex(int32 Index)
{
	if (!StmtHandle || Index < 1)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	return Api.bValid && Api.BindNull(AsStmt(StmtHandle), Index) == SQLITE_OK;
}

ECalSqlStepResult FCalSqlStatement::Step(int32* OutErrorCode)
{
	if (OutErrorCode)
	{
		*OutErrorCode = SQLITE_OK;
	}
	if (!StmtHandle)
	{
		if (OutErrorCode)
		{
			*OutErrorCode = SQLITE_ERROR;
		}
		return ECalSqlStepResult::Error;
	}

	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (!Api.bValid)
	{
		if (OutErrorCode)
		{
			*OutErrorCode = SQLITE_ERROR;
		}
		return ECalSqlStepResult::Error;
	}

	const int32 Result = Api.Step(AsStmt(StmtHandle));
	switch (Result & 0xff)
	{
	case SQLITE_ROW:
		return ECalSqlStepResult::Row;
	case SQLITE_DONE:
		return ECalSqlStepResult::Done;
	case SQLITE_BUSY:
		if (OutErrorCode)
		{
			*OutErrorCode = Result;
		}
		return ECalSqlStepResult::Busy;
	default:
		if (OutErrorCode)
		{
			*OutErrorCode = Result;
		}
		return ECalSqlStepResult::Error;
	}
}

bool FCalSqlStatement::IsValidColumnIndex(int32 Index) const
{
	if (!StmtHandle || Index < 0)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	return Api.bValid && Index < Api.ColumnCount(AsStmt(StmtHandle));
}

bool FCalSqlStatement::GetColumnValueByIndex(int32 Index, int32& OutValue) const
{
	int64 Val64 = 0;
	if (!GetColumnValueByIndex(Index, Val64))
	{
		return false;
	}
	if (Val64 < static_cast<int64>(TNumericLimits<int32>::Min()) ||
		Val64 > static_cast<int64>(TNumericLimits<int32>::Max()))
	{
		return false;
	}
	OutValue = static_cast<int32>(Val64);
	return true;
}

bool FCalSqlStatement::GetColumnValueByIndex(int32 Index, int64& OutValue) const
{
	if (!IsValidColumnIndex(Index))
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	OutValue = static_cast<int64>(Api.ColumnInt64(AsStmt(StmtHandle), Index));
	return true;
}

bool FCalSqlStatement::GetColumnValueByIndex(int32 Index, float& OutValue) const
{
	double Val = 0.0;
	if (!GetColumnValueByIndex(Index, Val))
	{
		return false;
	}
	OutValue = static_cast<float>(Val);
	return true;
}

bool FCalSqlStatement::GetColumnValueByIndex(int32 Index, double& OutValue) const
{
	if (!IsValidColumnIndex(Index))
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	OutValue = Api.ColumnDouble(AsStmt(StmtHandle), Index);
	return true;
}

bool FCalSqlStatement::GetColumnValueByIndex(int32 Index, FString& OutValue) const
{
	if (!IsValidColumnIndex(Index))
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	sqlite3_stmt* Stmt = AsStmt(StmtHandle);
	if (Api.ColumnType(Stmt, Index) == SQLITE_NULL)
	{
		OutValue.Reset();
		return true;
	}
	const unsigned char* Text = Api.ColumnText(Stmt, Index);
	const int32 Bytes = Api.ColumnBytes(Stmt, Index);
	OutValue = Utf8BytesToFString(reinterpret_cast<const char*>(Text), Bytes);
	return true;
}

bool FCalSqlStatement::GetColumnTypeByIndex(int32 Index, ECalSqlColumnType& OutType) const
{
	if (!IsValidColumnIndex(Index))
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	switch (Api.ColumnType(AsStmt(StmtHandle), Index))
	{
	case SQLITE_INTEGER: OutType = ECalSqlColumnType::Integer; return true;
	case SQLITE_FLOAT:   OutType = ECalSqlColumnType::Float;   return true;
	case SQLITE3_TEXT:   OutType = ECalSqlColumnType::String;  return true;
	case SQLITE_BLOB:    OutType = ECalSqlColumnType::Blob;    return true;
	case SQLITE_NULL:    OutType = ECalSqlColumnType::Null;    return true;
	default:             return false;
	}
}

FCalSqlDatabase::~FCalSqlDatabase()
{
	if (DbHandle && !Close())
	{
		UE_LOG(LogCalyx, Error, TEXT("FCalSqlDatabase destroyed with unclosed handle: %s"), *GetLastError());
	}
}

FCalSqlDatabase::FCalSqlDatabase(FCalSqlDatabase&& Other) noexcept
	: DbHandle(Other.DbHandle)
	, LastOpenError(MoveTemp(Other.LastOpenError))
{
	Other.DbHandle = nullptr;
}

FCalSqlDatabase& FCalSqlDatabase::operator=(FCalSqlDatabase&& Other) noexcept
{
	if (this != &Other)
	{
		Close();
		DbHandle = Other.DbHandle;
		LastOpenError = MoveTemp(Other.LastOpenError);
		Other.DbHandle = nullptr;
	}
	return *this;
}

bool FCalSqlDatabase::Open(const TCHAR* InFilename, ECalSqlOpenMode InOpenMode)
{
	if (DbHandle)
	{
		LastOpenError = TEXT("Database handle is already open");
		return false;
	}
	if (!InFilename || *InFilename == TEXT('\0'))
	{
		LastOpenError = TEXT("Empty database filename");
		return false;
	}

	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (!Api.bValid)
	{
		LastOpenError = Api.LoadError.IsEmpty() ? TEXT("System WinSQLite3 is unavailable") : Api.LoadError;
		return false;
	}

	int32 OpenFlags = SQLITE_OPEN_FULLMUTEX;
	switch (InOpenMode)
	{
	case ECalSqlOpenMode::ReadOnly:
		OpenFlags |= SQLITE_OPEN_READONLY;
		break;
	case ECalSqlOpenMode::ReadWrite:
		OpenFlags |= SQLITE_OPEN_READWRITE;
		break;
	case ECalSqlOpenMode::ReadWriteCreate:
		OpenFlags |= SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
		break;
	default:
		LastOpenError = TEXT("Invalid SQLite open mode");
		return false;
	}

	if ((OpenFlags & SQLITE_OPEN_CREATE) != 0 && !IsMemoryFilename(InFilename))
	{
		const FString Dir = FPaths::GetPath(InFilename);
		if (!Dir.IsEmpty())
		{
			IFileManager::Get().MakeDirectory(*Dir, true);
		}
	}

	auto Utf8Path = StringCast<UTF8CHAR>(InFilename);
	sqlite3* NewDb = nullptr;
	const int32 OpenCode = Api.OpenV2(reinterpret_cast<const char*>(Utf8Path.Get()), &NewDb, OpenFlags, nullptr);
	if (OpenCode != SQLITE_OK || !NewDb)
	{
		if (NewDb)
		{
			const char* Err = Api.Errmsg(NewDb);
			LastOpenError = Err ? FString(StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Err)).Get()) : GetErrorForCode(OpenCode);
			Api.Close(NewDb);
		}
		else
		{
			LastOpenError = GetErrorForCode(OpenCode);
		}
		if (LastOpenError.IsEmpty())
		{
			LastOpenError = TEXT("Failed to open SQLite database");
		}
		return false;
	}

	DbHandle = NewDb;
	LastOpenError.Reset();
	return true;
}

bool FCalSqlDatabase::Close()
{
	if (!DbHandle)
	{
		return false;
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (!Api.bValid)
	{
		DbHandle = nullptr;
		return false;
	}

	const int32 CloseCode = Api.Close(AsDb(DbHandle));
	if (CloseCode != SQLITE_OK)
	{
		return false;
	}

	DbHandle = nullptr;
	return true;
}

FCalSqlStatement FCalSqlDatabase::PrepareStatement(const TCHAR* InSql)
{
	if (!DbHandle || !InSql || *InSql == TEXT('\0'))
	{
		return FCalSqlStatement();
	}
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (!Api.bValid)
	{
		return FCalSqlStatement();
	}

	const int32 SqlLen = FCString::Strlen(InSql);
	auto Utf8Sql = StringCast<UTF8CHAR>(InSql, SqlLen);
	if (Utf8Sql.Length() <= 0)
	{
		return FCalSqlStatement();
	}

	sqlite3_stmt* NewStmt = nullptr;
	const int32 PrepCode = Api.PrepareV2(
		AsDb(DbHandle),
		reinterpret_cast<const char*>(Utf8Sql.Get()),
		Utf8Sql.Length(),
		&NewStmt,
		nullptr);
	if (PrepCode != SQLITE_OK || !NewStmt)
	{
		if (NewStmt)
		{
			Api.Finalize(NewStmt);
		}
		return FCalSqlStatement();
	}

	return FCalSqlStatement(NewStmt);
}

FString FCalSqlDatabase::GetLastError() const
{
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (DbHandle && Api.bValid)
	{
		const char* Err = Api.Errmsg(AsDb(DbHandle));
		if (Err)
		{
			return FString(StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Err)).Get());
		}
	}
	return LastOpenError;
}

FString FCalSqlDatabase::GetErrorForCode(int32 ResultCode)
{
	const FWinSqliteApi& Api = GetWinSqliteApi();
	if (Api.bValid)
	{
		const char* Err = Api.Errstr(ResultCode);
		if (Err)
		{
			return FString(StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Err)).Get());
		}
	}
	return FString();
}

#else

FCalSqlStatement::~FCalSqlStatement() = default;
FCalSqlStatement::FCalSqlStatement(FCalSqlStatement&& Other) noexcept : StmtHandle(Other.StmtHandle) { Other.StmtHandle = nullptr; }
FCalSqlStatement& FCalSqlStatement::operator=(FCalSqlStatement&& Other) noexcept { Other.StmtHandle = nullptr; return *this; }
bool FCalSqlStatement::Destroy() { StmtHandle = nullptr; return false; }
void FCalSqlStatement::Reset() {}
void FCalSqlStatement::ClearBindings() {}
bool FCalSqlStatement::SetBindingValueByIndex(int32, int32) { return false; }
bool FCalSqlStatement::SetBindingValueByIndex(int32, int64) { return false; }
bool FCalSqlStatement::SetBindingValueByIndex(int32, double) { return false; }
bool FCalSqlStatement::SetBindingValueByIndex(int32, const TCHAR*) { return false; }
bool FCalSqlStatement::SetBindingValueByIndex(int32, const FString&) { return false; }
bool FCalSqlStatement::SetBindingValueByIndex(int32) { return false; }
ECalSqlStepResult FCalSqlStatement::Step(int32* OutErrorCode) { if (OutErrorCode) { *OutErrorCode = 1; } return ECalSqlStepResult::Error; }
bool FCalSqlStatement::IsValidColumnIndex(int32) const { return false; }
bool FCalSqlStatement::GetColumnValueByIndex(int32, int32&) const { return false; }
bool FCalSqlStatement::GetColumnValueByIndex(int32, int64&) const { return false; }
bool FCalSqlStatement::GetColumnValueByIndex(int32, float&) const { return false; }
bool FCalSqlStatement::GetColumnValueByIndex(int32, double&) const { return false; }
bool FCalSqlStatement::GetColumnValueByIndex(int32, FString&) const { return false; }
bool FCalSqlStatement::GetColumnTypeByIndex(int32, ECalSqlColumnType&) const { return false; }

FCalSqlDatabase::~FCalSqlDatabase() = default;
FCalSqlDatabase::FCalSqlDatabase(FCalSqlDatabase&& Other) noexcept : DbHandle(Other.DbHandle), LastOpenError(MoveTemp(Other.LastOpenError)) { Other.DbHandle = nullptr; }
FCalSqlDatabase& FCalSqlDatabase::operator=(FCalSqlDatabase&& Other) noexcept { DbHandle = Other.DbHandle; LastOpenError = MoveTemp(Other.LastOpenError); Other.DbHandle = nullptr; return *this; }
bool FCalSqlDatabase::Open(const TCHAR*, ECalSqlOpenMode) { LastOpenError = TEXT("WinSQLite3 profile storage is supported on Windows desktop only"); return false; }
bool FCalSqlDatabase::Close() { return false; }
FCalSqlStatement FCalSqlDatabase::PrepareStatement(const TCHAR*) { return FCalSqlStatement(); }
FString FCalSqlDatabase::GetLastError() const { return LastOpenError; }
FString FCalSqlDatabase::GetErrorForCode(int32) { return FString(); }

#endif
