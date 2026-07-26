// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "../TerminalApp/ExternalToolService.h"

using namespace WEX::TestExecution;

namespace TerminalAppLocalTests
{
    using namespace ::TerminalApp::ExternalTools;
    using Path = std::filesystem::path;

    class ExternalToolServiceTests
    {
        BEGIN_TEST_CLASS(ExternalToolServiceTests)
            TEST_CLASS_PROPERTY(L"RunAs", L"UAP")
            TEST_CLASS_PROPERTY(L"UAP:AppXManifest", L"TestHostAppXManifest.xml")
        END_TEST_CLASS()

        TEST_METHOD(FindsFirstInstalledStableLauncher);
        TEST_METHOD(OpensNearestRepositoryRootWithCommandLineLauncher);
        TEST_METHOD(OpensRepositoryWithDesktopExecutable);
        TEST_METHOD(UsesConfiguredLauncherOverride);
        TEST_METHOD(RejectsUnsafePathDiscoveryCandidates);
        TEST_METHOD(PrefersConfiguredExternalEditor);
        TEST_METHOD(FindsFirstInstalledExternalEditor);
        TEST_METHOD(ReportsNoExternalEditorFound);
        TEST_METHOD(OpensSettingsFileInConfiguredExternalEditor);
        TEST_METHOD(FallsBackToSettingsDirectoryForExternalEditor);
        TEST_METHOD(RejectsWrongKindExternalEditorTargets);
        TEST_METHOD(ReportsExternalEditorValidationFailures);
        TEST_METHOD(HandlesUncRootsAndFolderFallback);
        TEST_METHOD(ReportsDiscoveryAndLaunchFailures);
        TEST_METHOD(QuotesWindowsArguments);
    };

    ExternalToolOperations _operationsFor(const Path& executable,
                                          const Path& workingDirectory,
                                          const GitHubDesktopInvocation invocation = GitHubDesktopInvocation::CommandLine)
    {
        ExternalToolOperations operations;
        operations.GitHubDesktopCandidates = [executable, invocation]() {
            return std::vector<GitHubDesktopLauncher>{ { executable, invocation } };
        };
        operations.ExternalEditorCandidates = [executable]() {
            return std::vector<Path>{ executable };
        };
        operations.IsRegularFile = [executable](const Path& path) {
            return path == executable;
        };
        operations.IsDirectory = [workingDirectory](const Path& path) {
            return path == workingDirectory;
        };
        operations.Exists = [](const Path&) {
            return false;
        };
        operations.Launch = [](const Path&, const ExternalToolOperations::Arguments&) {
            return std::error_code{};
        };
        return operations;
    }

    void ExternalToolServiceTests::FindsFirstInstalledStableLauncher()
    {
        const Path missing{ LR"(C:\Missing\github.exe)" };
        const Path installed{ LR"(C:\Users\tester\AppData\Local\GitHubDesktop\GitHubDesktop.exe)" };

        auto operations = _operationsFor(installed, Path{ LR"(C:\work)" }, GitHubDesktopInvocation::DesktopExecutable);
        operations.GitHubDesktopCandidates = [missing, installed]() {
            return std::vector<GitHubDesktopLauncher>{
                { missing, GitHubDesktopInvocation::CommandLine },
                { installed, GitHubDesktopInvocation::DesktopExecutable },
            };
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.FindGitHubDesktop();

        VERIFY_IS_TRUE(result.has_value());
        VERIFY_ARE_EQUAL(installed.native(), result->Executable.native());
        VERIFY_ARE_EQUAL(static_cast<int>(GitHubDesktopInvocation::DesktopExecutable), static_cast<int>(result->Invocation));
    }

    void ExternalToolServiceTests::OpensNearestRepositoryRootWithCommandLineLauncher()
    {
        const Path executable{ LR"(C:\GitHubDesktop\bin\github.exe)" };
        const Path workingDirectory{ LR"(C:\work\repo\src\nested)" };
        const Path repository{ LR"(C:\work\repo)" };

        auto operations = _operationsFor(executable, workingDirectory);
        operations.Exists = [repository](const Path& path) {
            // The service deliberately treats both a .git directory and a
            // worktree/submodule .git file as repository markers.
            return path == repository / L".git";
        };

        Path launchedExecutable;
        ExternalToolOperations::Arguments launchedArguments;
        operations.Launch = [&](const Path& tool, const ExternalToolOperations::Arguments& arguments) {
            launchedExecutable = tool;
            launchedArguments = arguments;
            return std::error_code{};
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.OpenInGitHubDesktop(workingDirectory);

        VERIFY_IS_TRUE(static_cast<bool>(result));
        VERIFY_ARE_EQUAL(executable.native(), launchedExecutable.native());
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), launchedArguments.size());
        VERIFY_ARE_EQUAL(std::wstring{ L"open" }, launchedArguments.at(0));
        VERIFY_ARE_EQUAL(repository.native(), launchedArguments.at(1));
        VERIFY_ARE_EQUAL(static_cast<int>(GitHubDesktopInvocation::CommandLine), static_cast<int>(result.Invocation));
    }

    void ExternalToolServiceTests::OpensRepositoryWithDesktopExecutable()
    {
        const Path executable{ LR"(C:\Users\tester\AppData\Local\GitHubDesktop\GitHubDesktop.exe)" };
        const Path workingDirectory{ LR"(C:\work\repo with spaces)" };

        auto operations = _operationsFor(executable, workingDirectory, GitHubDesktopInvocation::DesktopExecutable);
        ExternalToolOperations::Arguments launchedArguments;
        operations.Launch = [&](const Path&, const ExternalToolOperations::Arguments& arguments) {
            launchedArguments = arguments;
            return std::error_code{};
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.OpenInGitHubDesktop(workingDirectory);

        VERIFY_IS_TRUE(static_cast<bool>(result));
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), launchedArguments.size());
        VERIFY_ARE_EQUAL(std::wstring{ LR"(--cli-open=C:\work\repo with spaces)" }, launchedArguments.at(0));
        VERIFY_ARE_EQUAL(std::wstring{ LR"("--cli-open=C:\work\repo with spaces")" }, ExternalToolService::BuildParameterString(launchedArguments));
        VERIFY_ARE_EQUAL(static_cast<int>(GitHubDesktopInvocation::DesktopExecutable), static_cast<int>(result.Invocation));
    }

    void ExternalToolServiceTests::UsesConfiguredLauncherOverride()
    {
        const Path discovered{ LR"(C:\GitHubDesktop\GitHubDesktop.exe)" };
        const Path configured{ LR"(C:\Tools\github.exe)" };
        const Path scriptLauncher{ LR"(C:\Tools\github.bat)" };
        const Path workingDirectory{ LR"(C:\work\repo)" };

        auto operations = _operationsFor(discovered, workingDirectory, GitHubDesktopInvocation::DesktopExecutable);
        operations.IsRegularFile = [discovered, configured, scriptLauncher](const Path& path) {
            return path == discovered || path == configured || path == scriptLauncher;
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.OpenInGitHubDesktop(workingDirectory, configured);

        VERIFY_IS_TRUE(static_cast<bool>(result));
        VERIFY_ARE_EQUAL(configured.native(), result.Executable.native());
        VERIFY_ARE_EQUAL(static_cast<int>(GitHubDesktopInvocation::CommandLine), static_cast<int>(result.Invocation));
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), result.Arguments.size());

        const auto rejectedScript = service.OpenInGitHubDesktop(workingDirectory, scriptLauncher);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::GitHubDesktopNotFound), static_cast<int>(rejectedScript.Error));

        const auto missingOverride = service.OpenInGitHubDesktop(workingDirectory, Path{ LR"(C:\Missing\GitHubDesktop.exe)" });
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::GitHubDesktopNotFound), static_cast<int>(missingOverride.Error));
    }

    void ExternalToolServiceTests::RejectsUnsafePathDiscoveryCandidates()
    {
        const auto candidates = ExternalToolService::GetPathExecutableCandidates(
            LR"(.;relative\bin;;C:\Trusted\GitHub;"C:\Program Files\GitHub Desktop";C:driveRelative;\\server\tools)",
            L"github.exe");

        VERIFY_ARE_EQUAL(static_cast<size_t>(3), candidates.size());
        VERIFY_ARE_EQUAL(Path{ LR"(C:\Trusted\GitHub\github.exe)" }.native(), candidates.at(0).native());
        VERIFY_ARE_EQUAL(Path{ LR"(C:\Program Files\GitHub Desktop\github.exe)" }.native(), candidates.at(1).native());
        VERIFY_ARE_EQUAL(Path{ LR"(\\server\tools\github.exe)" }.native(), candidates.at(2).native());
        VERIFY_IS_TRUE(ExternalToolService::GetPathExecutableCandidates(L"C:\\Trusted", LR"(..\github.exe)").empty());

        const Path relative{ L"github.exe" };
        const Path trusted{ LR"(C:\Trusted\GitHub\github.exe)" };
        auto operations = _operationsFor(trusted, Path{ LR"(C:\work)" });
        operations.GitHubDesktopCandidates = [relative, trusted]() {
            return std::vector<GitHubDesktopLauncher>{
                { relative, GitHubDesktopInvocation::CommandLine },
                { trusted, GitHubDesktopInvocation::CommandLine },
            };
        };
        operations.IsRegularFile = [relative, trusted](const Path& path) {
            return path == relative || path == trusted;
        };

        const ExternalToolService service{ std::move(operations) };
        const auto launcher = service.FindGitHubDesktop();
        VERIFY_IS_TRUE(launcher.has_value());
        VERIFY_ARE_EQUAL(trusted.native(), launcher->Executable.native());
    }

    void ExternalToolServiceTests::PrefersConfiguredExternalEditor()
    {
        const Path discovered{ LR"(C:\Program Files\Microsoft VS Code\Code.exe)" };
        const Path configured{ LR"(C:\Tools\Editor\editor.exe)" };
        const Path scriptEditor{ LR"(C:\Tools\Editor\editor.cmd)" };

        auto operations = _operationsFor(discovered, Path{ LR"(C:\work)" });
        operations.IsRegularFile = [discovered, configured, scriptEditor](const Path& path) {
            return path == discovered || path == configured || path == scriptEditor;
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.FindExternalEditor(configured);

        VERIFY_IS_TRUE(result.has_value());
        VERIFY_ARE_EQUAL(configured.native(), result->native());
        VERIFY_IS_FALSE(service.FindExternalEditor(scriptEditor).has_value());
    }

    void ExternalToolServiceTests::FindsFirstInstalledExternalEditor()
    {
        const Path missing{ LR"(C:\Missing\Code.exe)" };
        const Path installed{ LR"(C:\Program Files\Notepad++\notepad++.exe)" };

        auto operations = _operationsFor(installed, Path{ LR"(C:\work)" });
        operations.ExternalEditorCandidates = [missing, installed]() {
            return std::vector<Path>{ missing, installed };
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.FindExternalEditor();

        VERIFY_IS_TRUE(result.has_value());
        VERIFY_ARE_EQUAL(installed.native(), result->native());
    }

    void ExternalToolServiceTests::ReportsNoExternalEditorFound()
    {
        const Path missing{ LR"(C:\Missing\Code.exe)" };
        const Path settingsDirectory{ LR"(C:\Users\tester\AppData\Local\Terminal)" };

        auto operations = _operationsFor(missing, settingsDirectory);
        operations.IsRegularFile = [](const Path&) {
            return false;
        };
        operations.Exists = [settingsDirectory](const Path& path) {
            return path == settingsDirectory;
        };

        const ExternalToolService service{ std::move(operations) };
        VERIFY_IS_FALSE(service.FindExternalEditor().has_value());

        const auto result = service.OpenInExternalEditor(std::nullopt, {}, settingsDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::ExternalEditorNotFound), static_cast<int>(result.Error));
    }

    void ExternalToolServiceTests::OpensSettingsFileInConfiguredExternalEditor()
    {
        const Path executable{ LR"(C:\Tools\Editor\editor.exe)" };
        const Path settingsFile{ LR"(C:\Users\tester\AppData\Local\Terminal\settings.json)" };
        const Path settingsDirectory{ settingsFile.parent_path() };

        auto operations = _operationsFor(executable, settingsDirectory);
        operations.IsRegularFile = [executable, settingsFile](const Path& path) {
            return path == executable || path == settingsFile;
        };
        ExternalToolOperations::Arguments launchedArguments;
        operations.Launch = [&](const Path&, const ExternalToolOperations::Arguments& arguments) {
            launchedArguments = arguments;
            return std::error_code{};
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.OpenInExternalEditor(executable, settingsFile, settingsDirectory);

        VERIFY_IS_TRUE(static_cast<bool>(result));
        VERIFY_ARE_EQUAL(settingsFile.native(), result.Target.native());
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), launchedArguments.size());
        VERIFY_ARE_EQUAL(settingsFile.native(), launchedArguments.at(0));
    }

    void ExternalToolServiceTests::FallsBackToSettingsDirectoryForExternalEditor()
    {
        const Path executable{ LR"(C:\Tools\Editor\editor.exe)" };
        const Path settingsFile{ LR"(C:\Users\tester\AppData\Local\Terminal\settings.json)" };
        const Path settingsDirectory{ settingsFile.parent_path() };

        auto operations = _operationsFor(executable, settingsDirectory);
        operations.Exists = [settingsDirectory](const Path& path) {
            return path == settingsDirectory;
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.OpenInExternalEditor(executable, settingsFile, settingsDirectory);

        VERIFY_IS_TRUE(static_cast<bool>(result));
        VERIFY_ARE_EQUAL(settingsDirectory.native(), result.Target.native());
        VERIFY_ARE_EQUAL(settingsDirectory.native(), result.Arguments.at(0));
    }

    void ExternalToolServiceTests::RejectsWrongKindExternalEditorTargets()
    {
        const Path executable{ LR"(C:\Tools\Editor\editor.exe)" };
        const Path settingsFile{ LR"(C:\Users\tester\AppData\Local\Terminal\settings.json)" };
        const Path settingsDirectory{ settingsFile.parent_path() };

        auto operations = _operationsFor(executable, settingsDirectory);
        // Both paths exist, but each has the opposite filesystem type from the
        // contract expected by OpenInExternalEditor.
        operations.Exists = [settingsFile, settingsDirectory](const Path& path) {
            return path == settingsFile || path == settingsDirectory;
        };
        operations.IsRegularFile = [executable, settingsDirectory](const Path& path) {
            return path == executable || path == settingsDirectory;
        };
        operations.IsDirectory = [settingsFile](const Path& path) {
            return path == settingsFile;
        };
        bool launched = false;
        operations.Launch = [&](const Path&, const ExternalToolOperations::Arguments&) {
            launched = true;
            return std::error_code{};
        };

        const ExternalToolService service{ std::move(operations) };
        const auto result = service.OpenInExternalEditor(executable, settingsFile, settingsDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::ExternalEditorTargetUnavailable), static_cast<int>(result.Error));
        VERIFY_IS_FALSE(launched);
    }

    void ExternalToolServiceTests::ReportsExternalEditorValidationFailures()
    {
        const Path executable{ LR"(C:\Tools\Editor\editor.exe)" };
        const Path settingsFile{ LR"(C:\Users\tester\AppData\Local\Terminal\settings.json)" };
        const Path settingsDirectory{ settingsFile.parent_path() };

        auto missingEditorOperations = _operationsFor(executable, settingsDirectory);
        missingEditorOperations.IsRegularFile = [](const Path&) {
            return false;
        };
        const ExternalToolService missingEditorService{ std::move(missingEditorOperations) };
        const auto missingEditor = missingEditorService.OpenInExternalEditor(executable, settingsFile, settingsDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::ExternalEditorNotFound), static_cast<int>(missingEditor.Error));

        auto missingTargetOperations = _operationsFor(executable, settingsDirectory);
        missingTargetOperations.IsDirectory = [](const Path&) {
            return false;
        };
        const ExternalToolService missingTargetService{ std::move(missingTargetOperations) };
        const auto missingTarget = missingTargetService.OpenInExternalEditor(executable, settingsFile, settingsDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::ExternalEditorTargetUnavailable), static_cast<int>(missingTarget.Error));

        auto failingLaunchOperations = _operationsFor(executable, settingsDirectory);
        failingLaunchOperations.IsRegularFile = [executable, settingsFile](const Path& path) {
            return path == executable || path == settingsFile;
        };
        failingLaunchOperations.Launch = [](const Path&, const ExternalToolOperations::Arguments&) {
            return std::make_error_code(std::errc::permission_denied);
        };
        const ExternalToolService failingLaunchService{ std::move(failingLaunchOperations) };
        const auto failedLaunch = failingLaunchService.OpenInExternalEditor(executable, settingsFile, settingsDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::LaunchFailed), static_cast<int>(failedLaunch.Error));
        VERIFY_ARE_EQUAL(static_cast<int>(std::errc::permission_denied), failedLaunch.SystemError.value());
    }

    void ExternalToolServiceTests::HandlesUncRootsAndFolderFallback()
    {
        const Path executable{ LR"(C:\GitHubDesktop\bin\github.exe)" };
        const Path workingDirectory{ LR"(\\server\share\repo\src)" };
        const Path repository{ LR"(\\server\share\repo)" };

        auto operations = _operationsFor(executable, workingDirectory);
        operations.Exists = [repository](const Path& path) {
            return path == repository / L".git";
        };

        ExternalToolService repositoryService{ operations };
        const auto repositoryResult = repositoryService.ResolveGitHubDesktopTarget(workingDirectory);
        VERIFY_IS_TRUE(repositoryResult.has_value());
        VERIFY_ARE_EQUAL(repository.native(), repositoryResult->native());

        operations.Exists = [](const Path&) {
            return false;
        };
        ExternalToolService folderService{ std::move(operations) };
        const auto folderResult = folderService.ResolveGitHubDesktopTarget(workingDirectory);
        VERIFY_IS_TRUE(folderResult.has_value());
        VERIFY_ARE_EQUAL(workingDirectory.native(), folderResult->native());

        // A share root must terminate traversal even when no .git marker is
        // present; parent_path() eventually returns the same path.
        const Path shareRoot{ LR"(\\server\share\)" };
        auto rootOperations = _operationsFor(executable, shareRoot);
        ExternalToolService rootService{ std::move(rootOperations) };
        const auto rootResult = rootService.ResolveGitHubDesktopTarget(shareRoot);
        VERIFY_IS_TRUE(rootResult.has_value());
        VERIFY_ARE_EQUAL(shareRoot.lexically_normal().native(), rootResult->native());

        const Path driveRoot{ LR"(C:\)" };
        auto driveRootOperations = _operationsFor(executable, driveRoot);
        ExternalToolService driveRootService{ std::move(driveRootOperations) };
        const auto driveRootResult = driveRootService.ResolveGitHubDesktopTarget(driveRoot);
        VERIFY_IS_TRUE(driveRootResult.has_value());
        VERIFY_ARE_EQUAL(driveRoot.lexically_normal().native(), driveRootResult->native());
    }

    void ExternalToolServiceTests::ReportsDiscoveryAndLaunchFailures()
    {
        const Path executable{ LR"(C:\GitHubDesktop\bin\github.exe)" };
        const Path workingDirectory{ LR"(C:\work\repo)" };

        auto missingOperations = _operationsFor(executable, workingDirectory);
        missingOperations.IsRegularFile = [](const Path&) {
            return false;
        };
        ExternalToolService missingService{ std::move(missingOperations) };
        const auto missing = missingService.OpenInGitHubDesktop(workingDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::GitHubDesktopNotFound), static_cast<int>(missing.Error));

        auto failingOperations = _operationsFor(executable, workingDirectory);
        failingOperations.Launch = [](const Path&, const ExternalToolOperations::Arguments&) {
            return std::make_error_code(std::errc::permission_denied);
        };
        ExternalToolService failingService{ std::move(failingOperations) };
        const auto failed = failingService.OpenInGitHubDesktop(workingDirectory);
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::LaunchFailed), static_cast<int>(failed.Error));
        VERIFY_ARE_EQUAL(static_cast<int>(std::errc::permission_denied), failed.SystemError.value());

        const auto invalid = failingService.OpenInGitHubDesktop({});
        VERIFY_ARE_EQUAL(static_cast<int>(LaunchError::InvalidWorkingDirectory), static_cast<int>(invalid.Error));
    }

    void ExternalToolServiceTests::QuotesWindowsArguments()
    {
        VERIFY_ARE_EQUAL(std::wstring{ L"C:\\repo" }, ExternalToolService::QuoteArgument(L"C:\\repo"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"C:\\repo with spaces\"" }, ExternalToolService::QuoteArgument(L"C:\\repo with spaces"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"C:\\repo with spaces\\\\\"" }, ExternalToolService::QuoteArgument(L"C:\\repo with spaces\\"));
        VERIFY_ARE_EQUAL(std::wstring{ L"\"\"" }, ExternalToolService::QuoteArgument(L""));
        VERIFY_ARE_EQUAL(std::wstring{ L"open \"C:\\repo with spaces\"" }, ExternalToolService::BuildParameterString({ L"open", L"C:\\repo with spaces" }));
    }
}
