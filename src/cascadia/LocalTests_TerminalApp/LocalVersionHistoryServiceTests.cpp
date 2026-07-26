// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "../TerminalSettingsEditor/LocalVersionHistoryService.h"

#include <fstream>

using namespace WEX::TestExecution;

namespace TerminalAppLocalTests
{
    using namespace Microsoft::Terminal::Settings::Editor::History;
    namespace fs = std::filesystem;

    namespace
    {
        [[nodiscard]] fs::path InstalledGit()
        {
            std::array<wchar_t, MAX_PATH + 1> buffer{};
            const auto found = SearchPathW(nullptr, L"git.exe", nullptr, static_cast<DWORD>(buffer.size()), buffer.data(), nullptr);
            if (found > 0 && found < buffer.size())
            {
                return fs::path{ buffer.data() };
            }

            const auto required = GetEnvironmentVariableW(L"ProgramFiles", nullptr, 0);
            if (required > 0)
            {
                std::wstring programFiles(required, L'\0');
                const auto written = GetEnvironmentVariableW(L"ProgramFiles", programFiles.data(), required);
                if (written > 0 && written < required)
                {
                    programFiles.resize(written);
                    const auto candidate = fs::path{ programFiles } / L"Git" / L"cmd" / L"git.exe";
                    if (fs::is_regular_file(candidate))
                    {
                        return candidate;
                    }
                }
            }
            return L"git.exe";
        }

        [[nodiscard]] fs::path SystemExecutable(const std::wstring_view name)
        {
            std::array<wchar_t, MAX_PATH + 1> buffer{};
            const auto length = GetSystemDirectoryW(buffer.data(), static_cast<UINT>(buffer.size()));
            VERIFY_IS_TRUE(length > 0 && length < buffer.size());
            return fs::path{ buffer.data() } / name;
        }

        class HistorySandbox final
        {
        public:
            HistorySandbox()
            {
                std::array<wchar_t, MAX_PATH + 1> buffer{};
                const auto length = GetTempPathW(static_cast<DWORD>(buffer.size()), buffer.data());
                VERIFY_IS_TRUE(length > 0 && length < buffer.size());

                FILETIME fileTime{};
                GetSystemTimeAsFileTime(&fileTime);
                ULARGE_INTEGER ticks{};
                ticks.HighPart = fileTime.dwHighDateTime;
                ticks.LowPart = fileTime.dwLowDateTime;
                Root = fs::path{ buffer.data() } / (L"WindowsTerminal-LocalHistoryTests-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(ticks.QuadPart));
                AppData = Root / L"App Data 香港";
                fs::create_directories(AppData);
            }

            HistorySandbox(const HistorySandbox&) = delete;
            HistorySandbox& operator=(const HistorySandbox&) = delete;
            ~HistorySandbox()
            {
                std::error_code ignored;
                const auto name = Root.filename().wstring();
                if (name.starts_with(L"WindowsTerminal-LocalHistoryTests-") && Root.parent_path() == fs::temp_directory_path(ignored))
                {
                    fs::remove_all(Root, ignored);
                }
            }

            void WriteSettings(const std::string_view contents) const
            {
                std::ofstream stream{ Settings(), std::ios::binary | std::ios::trunc };
                stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
                VERIFY_IS_TRUE(stream.good());
            }

            [[nodiscard]] std::string Read(const fs::path& path) const
            {
                std::ifstream stream{ path, std::ios::binary };
                return { std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
            }

            [[nodiscard]] fs::path Settings() const { return AppData / L"settings file.json"; }

            fs::path Root;
            fs::path AppData;
        };
    }

    class LocalVersionHistoryServiceTests
    {
        BEGIN_TEST_CLASS(LocalVersionHistoryServiceTests)
        END_TEST_CLASS()

        TEST_METHOD(QuotesWindowsArguments);
        TEST_METHOD(RejectsUnsafeLocationsAndInvalidInput);
        TEST_METHOD(SnapshotListLabelDiffRestoreExportAndRetention);
        TEST_METHOD(BoundsProcessRuntimeAndOutput);
    };

    void LocalVersionHistoryServiceTests::QuotesWindowsArguments()
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"C:\\repo" }, LocalVersionHistoryService::QuoteWindowsArgument(L"C:\\repo"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"C:\\repo with spaces\"" }, LocalVersionHistoryService::QuoteWindowsArgument(L"C:\\repo with spaces"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"C:\\repo with spaces\\\\\"" }, LocalVersionHistoryService::QuoteWindowsArgument(L"C:\\repo with spaces\\"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"embedded\\\"quote\"" }, LocalVersionHistoryService::QuoteWindowsArgument(L"embedded\"quote"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"\"" }, LocalVersionHistoryService::QuoteWindowsArgument(L""));
    }

    void LocalVersionHistoryServiceTests::RejectsUnsafeLocationsAndInvalidInput()
    {
        HistorySandbox sandbox;

        HistoryConfiguration unsafeConfiguration;
        unsafeConfiguration.AppDataDirectory = sandbox.AppData;
        unsafeConfiguration.RepositoryRootOverride = sandbox.AppData / L"history";
        LocalVersionHistoryService unsafeService{ std::move(unsafeConfiguration) };
        const auto unsafe = unsafeService.Initialize();
        VERIFY_IS_FALSE(static_cast<bool>(unsafe));
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::UnsafeRepositoryLocation), static_cast<int>(unsafe.Error.Code));
        VERIFY_IS_FALSE(fs::exists(sandbox.AppData / L".git"));

        const auto occupiedRoot = sandbox.Root / L"Occupied History";
        fs::create_directories(occupiedRoot);
        {
            std::ofstream userFile{ occupiedRoot / L"do-not-overwrite.txt", std::ios::binary };
            userFile << "user data";
        }
        HistoryConfiguration occupiedConfiguration;
        occupiedConfiguration.AppDataDirectory = sandbox.AppData;
        occupiedConfiguration.RepositoryRootOverride = occupiedRoot;
        LocalVersionHistoryService occupiedService{ std::move(occupiedConfiguration) };
        const auto occupied = occupiedService.Initialize();
        WEX::Logging::Log::Comment(WEX::Common::NoThrowString().Format(L"occupied error=%d system=%d exit=%d", static_cast<int>(occupied.Error.Code), occupied.Error.SystemError.value(), occupied.Error.ProcessExitCode));
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::RepositoryNotOwned), static_cast<int>(occupied.Error.Code));
        VERIFY_IS_TRUE(fs::exists(occupiedRoot / L"do-not-overwrite.txt"));
        VERIFY_IS_FALSE(fs::exists(occupiedRoot / L"history.lock"));

        HistoryConfiguration configuration;
        configuration.AppDataDirectory = sandbox.AppData;
        LocalVersionHistoryService service{ std::move(configuration) };
        VERIFY_IS_TRUE(static_cast<bool>(service.Initialize()));

        const auto missing = service.Snapshot(sandbox.Settings());
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::SourceNotFound), static_cast<int>(missing.Error.Code));

        sandbox.WriteSettings(R"({"profiles":[]})");
        const auto badLabel = service.Snapshot(sandbox.Settings(), L"line one\nline two");
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::InvalidLabel), static_cast<int>(badLabel.Error.Code));

        const auto badRevision = service.Restore("main", sandbox.Settings());
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::InvalidRevision), static_cast<int>(badRevision.Error.Code));

        HistoryConfiguration missingGitConfiguration;
        missingGitConfiguration.AppDataDirectory = sandbox.Root / L"Other App Data";
        fs::create_directories(missingGitConfiguration.AppDataDirectory);
        missingGitConfiguration.GitExecutable = sandbox.Root / L"not-a-real-git.exe";
        LocalVersionHistoryService missingGit{ std::move(missingGitConfiguration) };
        const auto unavailable = missingGit.Initialize();
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::GitNotAvailable), static_cast<int>(unavailable.Error.Code));

        HistoryConfiguration relativeGitConfiguration;
        relativeGitConfiguration.AppDataDirectory = sandbox.Root / L"Relative Git App Data";
        fs::create_directories(relativeGitConfiguration.AppDataDirectory);
        relativeGitConfiguration.GitExecutable = L".\\git.exe";
        LocalVersionHistoryService relativeGit{ std::move(relativeGitConfiguration) };
        const auto relativeUnavailable = relativeGit.Initialize();
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::GitNotAvailable), static_cast<int>(relativeUnavailable.Error.Code));
    }

    void LocalVersionHistoryServiceTests::SnapshotListLabelDiffRestoreExportAndRetention()
    {
        constexpr std::string_view firstSettings{ R"({"profiles":[{"name":"first"}],"fontSize":11})" };
        constexpr std::string_view secondSettings{ R"({"profiles":[{"name":"second"}],"fontSize":14})" };
        constexpr std::string_view thirdSettings{ R"({"profiles":[{"name":"third"}],"fontSize":18})" };

        HistorySandbox sandbox;
        HistoryConfiguration configuration;
        configuration.AppDataDirectory = sandbox.AppData;
        configuration.Retention = 2;
        LocalVersionHistoryService service{ std::move(configuration) };

        sandbox.WriteSettings(firstSettings);
        const auto first = service.Snapshot(sandbox.Settings(), L"最初版");
        WEX::Logging::Log::Comment(WEX::Common::NoThrowString().Format(L"first snapshot error=%d system=%d exit=%d", static_cast<int>(first.Error.Code), first.Error.SystemError.value(), first.Error.ProcessExitCode));
        VERIFY_IS_TRUE(static_cast<bool>(first));
        VERIFY_IS_TRUE(first.Created);
        VERIFY_IS_TRUE(fs::is_directory(service.RepositoryRoot() / L".git"));
        VERIFY_IS_FALSE(fs::exists(sandbox.AppData / L".git"));
        VERIFY_ARE_EQUAL(sandbox.AppData.parent_path().native(), service.RepositoryRoot().parent_path().native());

        const auto duplicate = service.Snapshot(sandbox.Settings());
        VERIFY_IS_TRUE(static_cast<bool>(duplicate));
        VERIFY_IS_FALSE(duplicate.Created);
        VERIFY_ARE_EQUAL(first.Revision, duplicate.Revision);

        sandbox.WriteSettings(secondSettings);
        const auto second = service.Snapshot(sandbox.Settings(), L"第二版");
        VERIFY_IS_TRUE(static_cast<bool>(second));
        VERIFY_IS_TRUE(second.Created);

        auto listed = service.List(10);
        VERIFY_IS_TRUE(static_cast<bool>(listed));
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), listed.Snapshots.size());
        VERIFY_ARE_EQUAL(second.Revision, listed.Snapshots[0].Revision);
        VERIFY_ARE_EQUAL(std::wstring{ L"第二版" }, listed.Snapshots[0].Label);

        VERIFY_IS_TRUE(static_cast<bool>(service.SetLabel(first.Revision, L"First snapshot / 第一個")));
        listed = service.List(10);
        VERIFY_ARE_EQUAL(std::wstring{ L"First snapshot / 第一個" }, listed.Snapshots[1].Label);
        VERIFY_IS_TRUE(static_cast<bool>(service.SetLabel(first.Revision, L"")));
        listed = service.List(10);
        VERIFY_IS_TRUE(listed.Snapshots[1].Label.empty());
        VERIFY_IS_TRUE(static_cast<bool>(service.SetLabel(first.Revision, L"First snapshot / 第一個")));

        const auto diff = service.Diff(first.Revision, second.Revision);
        VERIFY_IS_TRUE(static_cast<bool>(diff));
        VERIFY_IS_TRUE(diff.UnifiedDiff.find("fontSize") != std::string::npos);
        VERIFY_IS_TRUE(diff.UnifiedDiff.find("14") != std::string::npos);

        const auto restored = service.Restore(first.Revision, sandbox.Settings());
        VERIFY_IS_TRUE(static_cast<bool>(restored));
        VERIFY_IS_TRUE(restored.BackupPath.has_value());
        VERIFY_ARE_EQUAL(std::string{ firstSettings }, sandbox.Read(sandbox.Settings()));
        VERIFY_ARE_EQUAL(std::string{ secondSettings }, sandbox.Read(*restored.BackupPath));

        const auto exportDirectory = sandbox.Root / L"Export Folder With Spaces";
        fs::create_directories(exportDirectory);
        const auto exportPath = exportDirectory / L"exported settings.json";
        {
            std::ofstream existing{ exportPath, std::ios::binary };
            existing << "preserve me";
        }
        const auto exported = service.Export(second.Revision, exportPath);
        VERIFY_IS_TRUE(static_cast<bool>(exported));
        VERIFY_IS_TRUE(exported.BackupPath.has_value());
        VERIFY_ARE_EQUAL(std::string{ secondSettings }, sandbox.Read(exportPath));
        VERIFY_ARE_EQUAL(std::string{ "preserve me" }, sandbox.Read(*exported.BackupPath));

        sandbox.WriteSettings(thirdSettings);
        const auto third = service.Snapshot(sandbox.Settings(), L"Third");
        VERIFY_IS_TRUE(static_cast<bool>(third));
        VERIFY_IS_TRUE(third.Created);
        VERIFY_IS_FALSE(third.MaintenanceWarning.has_value());

        listed = service.List(10);
        VERIFY_IS_TRUE(static_cast<bool>(listed));
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), listed.Snapshots.size());
        VERIFY_ARE_EQUAL(third.Revision, listed.Snapshots[0].Revision);
        VERIFY_ARE_EQUAL(second.Revision, listed.Snapshots[1].Revision);

        const auto prunedRevision = service.Diff(first.Revision, third.Revision);
        VERIFY_ARE_EQUAL(static_cast<int>(HistoryErrorCode::RevisionNotFound), static_cast<int>(prunedRevision.Error.Code));

        const auto pruned = service.Prune(1);
        VERIFY_IS_TRUE(static_cast<bool>(pruned));
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), pruned.Removed);
        listed = service.List(10);
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), listed.Snapshots.size());
    }

    void LocalVersionHistoryServiceTests::BoundsProcessRuntimeAndOutput()
    {
        HistorySandbox sandbox;

        ProcessRequest versionRequest;
        versionRequest.Executable = InstalledGit();
        versionRequest.Arguments = { L"--version" };
        versionRequest.WorkingDirectory = sandbox.Root;
        versionRequest.MaximumOutputBytes = 1024 * 1024;
        versionRequest.Timeout = std::chrono::seconds{ 5 };
        versionRequest.SanitizeGitEnvironment = true;
        const auto version = LocalVersionHistoryService::RunProcess(versionRequest);
        WEX::Logging::Log::Comment(WEX::Common::NoThrowString().Format(L"git version failure=%d system=%d exit=%d stdout=%Iu stderr=%Iu", static_cast<int>(version.Failure), version.SystemError, version.ExitCode, version.Output.size(), version.ErrorOutput.size()));
        VERIFY_IS_TRUE(static_cast<bool>(version));
        VERIFY_IS_FALSE(version.Output.empty());
        VERIFY_IS_TRUE(version.ErrorOutput.empty());

        ProcessRequest outputRequest;
        outputRequest.Executable = InstalledGit();
        outputRequest.Arguments = { L"--version" };
        outputRequest.WorkingDirectory = sandbox.Root;
        outputRequest.MaximumOutputBytes = 1;
        outputRequest.Timeout = std::chrono::seconds{ 5 };
        outputRequest.SanitizeGitEnvironment = true;
        const auto output = LocalVersionHistoryService::RunProcess(outputRequest);
        VERIFY_ARE_EQUAL(static_cast<int>(ProcessFailure::OutputLimit), static_cast<int>(output.Failure));

        ProcessRequest streamsRequest;
        streamsRequest.Executable = InstalledGit();
        streamsRequest.Arguments = { L"--definitely-not-a-git-option" };
        streamsRequest.WorkingDirectory = sandbox.Root;
        streamsRequest.MaximumOutputBytes = 1024 * 1024;
        streamsRequest.Timeout = std::chrono::seconds{ 5 };
        streamsRequest.SanitizeGitEnvironment = true;
        const auto streams = LocalVersionHistoryService::RunProcess(streamsRequest);
        VERIFY_ARE_EQUAL(static_cast<int>(ProcessFailure::None), static_cast<int>(streams.Failure));
        VERIFY_IS_TRUE(streams.ExitCode != 0);
        VERIFY_IS_FALSE(streams.ErrorOutput.empty());

        ProcessRequest timeoutRequest;
        timeoutRequest.Executable = SystemExecutable(L"ping.exe");
        timeoutRequest.Arguments = { L"-n", L"10", L"127.0.0.1" };
        timeoutRequest.WorkingDirectory = sandbox.Root;
        timeoutRequest.MaximumOutputBytes = 1024 * 1024;
        timeoutRequest.Timeout = std::chrono::milliseconds{ 20 };
        const auto timedOut = LocalVersionHistoryService::RunProcess(timeoutRequest);
        VERIFY_ARE_EQUAL(static_cast<int>(ProcessFailure::Timeout), static_cast<int>(timedOut.Failure));
    }
}
