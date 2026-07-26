// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace TerminalApp::ExternalTools
{
    enum class GitHubDesktopInvocation
    {
        CommandLine,
        DesktopExecutable,
    };

    struct GitHubDesktopLauncher
    {
        std::filesystem::path Executable{};
        GitHubDesktopInvocation Invocation{ GitHubDesktopInvocation::DesktopExecutable };
    };

    enum class LaunchError
    {
        None,
        InvalidWorkingDirectory,
        GitHubDesktopNotFound,
        ExternalEditorNotFound,
        ExternalEditorTargetUnavailable,
        LaunchFailed,
    };

    struct LaunchResult
    {
        LaunchError Error{ LaunchError::None };
        std::error_code SystemError{};
        std::filesystem::path Executable{};
        std::filesystem::path Target{};
        GitHubDesktopInvocation Invocation{ GitHubDesktopInvocation::DesktopExecutable };
        std::vector<std::wstring> Arguments{};

        explicit operator bool() const noexcept
        {
            return Error == LaunchError::None;
        }
    };

    // Keeping filesystem and process access behind this boundary lets callers
    // test discovery, repository traversal, and launching without starting a
    // process or depending on the machine's GitHub Desktop installation.
    struct ExternalToolOperations
    {
        using Path = std::filesystem::path;
        using Arguments = std::vector<std::wstring>;

        std::function<std::vector<GitHubDesktopLauncher>()> GitHubDesktopCandidates;
        std::function<std::vector<Path>()> ExternalEditorCandidates;
        std::function<bool(const Path&)> IsRegularFile;
        std::function<bool(const Path&)> IsDirectory;
        std::function<bool(const Path&)> Exists;
        std::function<std::error_code(const Path& executable, const Arguments& arguments)> Launch;
    };

    class ExternalToolService
    {
    public:
        ExternalToolService();
        explicit ExternalToolService(ExternalToolOperations operations);

        [[nodiscard]] std::optional<GitHubDesktopLauncher> FindGitHubDesktop(const std::optional<std::filesystem::path>& configuredPath = std::nullopt) const;
        [[nodiscard]] std::optional<std::filesystem::path> FindExternalEditor(const std::optional<std::filesystem::path>& configuredPath = std::nullopt) const;
        [[nodiscard]] std::optional<std::filesystem::path> ResolveGitHubDesktopTarget(const std::filesystem::path& workingDirectory) const;
        [[nodiscard]] LaunchResult OpenInGitHubDesktop(const std::filesystem::path& workingDirectory,
                                                       const std::optional<std::filesystem::path>& configuredPath = std::nullopt) const;
        [[nodiscard]] LaunchResult OpenInExternalEditor(const std::optional<std::filesystem::path>& configuredPath,
                                                        const std::filesystem::path& settingsFile,
                                                        const std::filesystem::path& settingsDirectory) const;

        // ShellExecute receives the executable and parameters separately, but
        // its parameters still follow Windows command-line quoting rules.
        [[nodiscard]] static std::vector<std::filesystem::path> GetPathExecutableCandidates(std::wstring_view pathValue, std::wstring_view executable);
        [[nodiscard]] static std::wstring QuoteArgument(std::wstring_view argument);
        [[nodiscard]] static std::wstring BuildParameterString(const std::vector<std::wstring>& arguments);

    private:
        ExternalToolOperations _operations;
    };
}
