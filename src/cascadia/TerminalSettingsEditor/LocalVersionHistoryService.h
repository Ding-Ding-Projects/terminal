// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Microsoft::Terminal::Settings::Editor::History
{
#if defined(TERMINAL_SETTINGS_EDITOR_HISTORY_EXPORTS)
#define TERMINAL_SETTINGS_HISTORY_API __declspec(dllexport)
#else
#define TERMINAL_SETTINGS_HISTORY_API __declspec(dllimport)
#endif

    enum class ProcessFailure
    {
        None,
        Launch,
        Wait,
        Timeout,
        OutputLimit,
    };

    struct ProcessRequest
    {
        std::filesystem::path Executable;
        std::vector<std::wstring> Arguments;
        std::filesystem::path WorkingDirectory;
        std::chrono::milliseconds Timeout{ std::chrono::seconds{ 15 } };
        size_t MaximumOutputBytes{ 4 * 1024 * 1024 };
        bool SanitizeGitEnvironment{};
    };

    struct ProcessResult
    {
        ProcessFailure Failure{ ProcessFailure::None };
        unsigned long SystemError{};
        int ExitCode{ -1 };
        std::string Output;
        std::string ErrorOutput;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return Failure == ProcessFailure::None && ExitCode == 0;
        }
    };

    enum class HistoryErrorCode
    {
        None,
        InvalidConfiguration,
        UnsafeRepositoryLocation,
        RepositoryNotOwned,
        SourceNotFound,
        DestinationInvalid,
        SettingsFileTooLarge,
        InvalidLabel,
        InvalidRevision,
        RevisionNotFound,
        GitNotAvailable,
        ProcessLaunchFailed,
        ProcessWaitFailed,
        ProcessTimedOut,
        ProcessOutputLimitExceeded,
        GitCommandFailed,
        IoFailure,
        LockTimedOut,
    };

    struct HistoryError
    {
        HistoryErrorCode Code{ HistoryErrorCode::None };
        std::string Operation;
        std::string Message;
        std::error_code SystemError;
        int ProcessExitCode{ -1 };
        std::string ProcessOutput;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return Code != HistoryErrorCode::None;
        }
    };

    struct HistoryOperationResult
    {
        HistoryError Error;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return !static_cast<bool>(Error);
        }
    };

    struct SnapshotRecord
    {
        std::string Revision;
        std::string Timestamp;
        std::wstring Label;
    };

    struct SnapshotResult : HistoryOperationResult
    {
        std::string Revision;
        bool Created{};
        std::optional<HistoryError> MaintenanceWarning;
    };

    struct SnapshotListResult : HistoryOperationResult
    {
        std::vector<SnapshotRecord> Snapshots;
    };

    struct DiffResult : HistoryOperationResult
    {
        std::string UnifiedDiff;
    };

    struct FileResult : HistoryOperationResult
    {
        std::filesystem::path Destination;
        // Restore and export never discard an existing destination. If one was
        // replaced atomically, this points at the retained backup.
        std::optional<std::filesystem::path> BackupPath;
    };

    struct PruneResult : HistoryOperationResult
    {
        size_t Removed{};
    };

    struct HistoryConfiguration
    {
        // The directory that owns settings.json (LocalState for a packaged
        // install, or the unpackaged settings directory). The history repo is
        // created as a sibling, never inside this directory.
        std::filesystem::path AppDataDirectory;
        std::optional<std::filesystem::path> RepositoryRootOverride;
        std::filesystem::path GitExecutable{ L"git.exe" };
        size_t Retention{ 100 };
        // Kept below the Windows CreateProcess command-line ceiling because a
        // bounded List call asks Git for metadata about each full object ID.
        size_t MaximumSnapshotsToList{ 500 };
        size_t MaximumSettingsBytes{ 16 * 1024 * 1024 };
        size_t MaximumProcessOutputBytes{ 36 * 1024 * 1024 };
        std::chrono::milliseconds ProcessTimeout{ std::chrono::seconds{ 15 } };
        std::chrono::milliseconds MaintenanceTimeout{ std::chrono::seconds{ 30 } };
        std::chrono::milliseconds LockTimeout{ std::chrono::seconds{ 5 } };
        std::function<ProcessResult(const ProcessRequest&)> ProcessRunner;
    };

    // A small native service deliberately kept out of the WinRT surface. Every
    // snapshot is an independent root commit held by a private ref. Retention
    // can therefore remove old commits without rewriting the IDs of snapshots
    // that remain visible.
    class LocalVersionHistoryService final
    {
    public:
        TERMINAL_SETTINGS_HISTORY_API explicit LocalVersionHistoryService(HistoryConfiguration configuration);

        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API const std::filesystem::path& RepositoryRoot() const noexcept;
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API static std::filesystem::path DefaultRepositoryRoot(const std::filesystem::path& appDataDirectory);

        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API HistoryOperationResult Initialize();
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API SnapshotResult Snapshot(const std::filesystem::path& settingsFile, std::wstring_view label = {});
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API SnapshotListResult List(size_t maximumCount = 100);
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API HistoryOperationResult SetLabel(std::string_view revision, std::wstring_view label);
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API DiffResult Diff(std::string_view olderRevision, std::string_view newerRevision);
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API FileResult Restore(std::string_view revision, const std::filesystem::path& settingsFile);
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API FileResult Export(std::string_view revision, const std::filesystem::path& destination);
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API PruneResult Prune(size_t retention);

        // CreateProcessW still consumes a single command-line buffer. This
        // implements the documented Windows argv quoting rules, while callers
        // continue to pass executable and arguments as separate values.
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API static std::wstring QuoteWindowsArgument(std::wstring_view argument);
        [[nodiscard]] TERMINAL_SETTINGS_HISTORY_API static ProcessResult RunProcess(const ProcessRequest& request);

    private:
        struct SnapshotReference
        {
            std::string Revision;
            std::string RefName;
        };

        [[nodiscard]] HistoryOperationResult _InitializeUnlocked();
        [[nodiscard]] SnapshotListResult _ListUnlocked(size_t maximumCount);
        [[nodiscard]] PruneResult _PruneUnlocked(size_t retention);
        [[nodiscard]] HistoryOperationResult _SetLabelUnlocked(std::string_view revision, std::wstring_view label);
        [[nodiscard]] std::vector<SnapshotReference> _SnapshotReferencesUnlocked(HistoryError& error);
        [[nodiscard]] bool _IsKnownRevisionUnlocked(std::string_view revision, HistoryError& error);
        [[nodiscard]] ProcessResult _RunGit(const std::vector<std::wstring>& arguments, std::chrono::milliseconds timeout = {}) const;
        [[nodiscard]] HistoryError _ProcessError(std::string_view operation, const ProcessResult& result) const;
        [[nodiscard]] HistoryError _ValidateConfiguration() const;
        [[nodiscard]] HistoryError _ValidateSource(const std::filesystem::path& settingsFile) const;
        [[nodiscard]] static HistoryError _ValidateRevision(std::string_view revision);
        [[nodiscard]] static HistoryError _ValidateLabel(std::wstring_view label);

        HistoryConfiguration _configuration;
        std::filesystem::path _appDataDirectory;
        std::filesystem::path _repositoryRoot;
        std::mutex _mutex;
        bool _initialized{};
    };

#undef TERMINAL_SETTINGS_HISTORY_API
}
