// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "ExternalToolService.h"

#include <array>

namespace
{
    using Path = std::filesystem::path;
    using Launcher = TerminalApp::ExternalTools::GitHubDesktopLauncher;
    using Invocation = TerminalApp::ExternalTools::GitHubDesktopInvocation;

    void _appendEnvironmentCandidate(std::vector<Launcher>& candidates,
                                     const wchar_t* environmentVariable,
                                     const std::filesystem::path& relativePath,
                                     const Invocation invocation)
    {
        if (const auto root = wil::TryGetEnvironmentVariableW<std::wstring>(environmentVariable); !root.empty())
        {
            candidates.emplace_back(Launcher{ Path{ root } / relativePath, invocation });
        }
    }

    void _appendEnvironmentCandidate(std::vector<Path>& candidates,
                                     const wchar_t* environmentVariable,
                                     const std::filesystem::path& relativePath)
    {
        if (const auto root = wil::TryGetEnvironmentVariableW<std::wstring>(environmentVariable); !root.empty())
        {
            candidates.emplace_back(Path{ root } / relativePath);
        }
    }

    void _appendPathCandidates(std::vector<Launcher>& candidates,
                               const std::wstring_view pathValue,
                               const std::wstring_view executable)
    {
        for (auto&& candidate : TerminalApp::ExternalTools::ExternalToolService::GetPathExecutableCandidates(pathValue, executable))
        {
            candidates.emplace_back(Launcher{ std::move(candidate), Invocation::CommandLine });
        }
    }

    void _appendPathCandidates(std::vector<Path>& candidates,
                               const std::wstring_view pathValue,
                               const std::wstring_view executable)
    {
        for (auto&& candidate : TerminalApp::ExternalTools::ExternalToolService::GetPathExecutableCandidates(pathValue, executable))
        {
            candidates.emplace_back(std::move(candidate));
        }
    }

    std::vector<Launcher> _githubDesktopCandidates()
    {
        std::vector<Launcher> candidates;

        // Prefer supported command-line wrappers on PATH. Enumerating only
        // absolute PATH entries avoids SearchPathW's ambient current-directory
        // search while keeping ordering deterministic.
        const auto searchPath = wil::TryGetEnvironmentVariableW<std::wstring>(L"PATH");
        _appendPathCandidates(candidates, searchPath, L"github.exe");

        static constexpr std::array roots{ L"GitHubDesktop", L"GitHub Desktop" };
        static constexpr std::array environmentVariables{ L"LOCALAPPDATA", L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)" };

        for (const auto* environmentVariable : environmentVariables)
        {
            for (const auto* root : roots)
            {
                const Path installRoot{ root };
                _appendEnvironmentCandidate(candidates, environmentVariable, installRoot / L"bin" / L"github.exe", Invocation::CommandLine);
                _appendEnvironmentCandidate(candidates, environmentVariable, installRoot / L"GitHubDesktop.exe", Invocation::DesktopExecutable);
            }
        }

        return candidates;
    }

    std::vector<Path> _externalEditorCandidates()
    {
        std::vector<Path> candidates;

        // A PATH entry is an explicit host-level preference, so check common
        // supported launchers there before conventional installation roots.
        static constexpr std::array pathLaunchers{
            L"code.exe",
            L"cursor.exe",
            L"notepad++.exe",
            L"subl.exe",
            L"sublime_text.exe",
        };
        const auto searchPath = wil::TryGetEnvironmentVariableW<std::wstring>(L"PATH");
        for (const auto* launcher : pathLaunchers)
        {
            _appendPathCandidates(candidates, searchPath, launcher);
        }

        _appendEnvironmentCandidate(candidates, L"LOCALAPPDATA", Path{ L"Programs\\Microsoft VS Code\\Code.exe" });
        _appendEnvironmentCandidate(candidates, L"LOCALAPPDATA", Path{ L"Programs\\Cursor\\Cursor.exe" });
        _appendEnvironmentCandidate(candidates, L"LOCALAPPDATA", Path{ L"Programs\\Notepad++\\notepad++.exe" });

        static constexpr std::array programFilesVariables{ L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)" };
        for (const auto* environmentVariable : programFilesVariables)
        {
            _appendEnvironmentCandidate(candidates, environmentVariable, Path{ L"Microsoft VS Code\\Code.exe" });
            _appendEnvironmentCandidate(candidates, environmentVariable, Path{ L"Cursor\\Cursor.exe" });
            _appendEnvironmentCandidate(candidates, environmentVariable, Path{ L"Notepad++\\notepad++.exe" });
            _appendEnvironmentCandidate(candidates, environmentVariable, Path{ L"Sublime Text\\sublime_text.exe" });
        }

        // Notepad is the universal final fallback. Check it only after the
        // richer editors so a normal System32 PATH entry cannot mask them.
        _appendPathCandidates(candidates, searchPath, L"notepad.exe");
        _appendEnvironmentCandidate(candidates, L"SystemRoot", Path{ L"System32\\notepad.exe" });
        return candidates;
    }

    Invocation _invocationForConfiguredPath(const Path& path)
    {
        const auto filename = path.filename().native();
        if (til::equals_insensitive_ascii(filename, L"github.exe"))
        {
            return Invocation::CommandLine;
        }
        return Invocation::DesktopExecutable;
    }

    bool _isNativeExecutable(const Path& path)
    {
        return til::equals_insensitive_ascii(path.extension().native(), L".exe");
    }

    bool _isRegularFile(const Path& path) noexcept
    {
        std::error_code error;
        return std::filesystem::is_regular_file(path, error);
    }

    bool _isDirectory(const Path& path) noexcept
    {
        std::error_code error;
        return std::filesystem::is_directory(path, error);
    }

    bool _exists(const Path& path) noexcept
    {
        std::error_code error;
        return std::filesystem::exists(path, error);
    }

    std::error_code _launch(const Path& executable, const std::vector<std::wstring>& arguments)
    {
        const auto parameters = TerminalApp::ExternalTools::ExternalToolService::BuildParameterString(arguments);

        SHELLEXECUTEINFOW info{ sizeof(info) };
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
        info.lpFile = executable.c_str();
        info.lpParameters = parameters.c_str();
        info.nShow = SW_SHOWNORMAL;

        if (!ShellExecuteExW(&info))
        {
            return { gsl::narrow_cast<int>(GetLastError()), std::system_category() };
        }

        if (info.hProcess)
        {
            CloseHandle(info.hProcess);
        }
        return {};
    }
}

namespace TerminalApp::ExternalTools
{
    ExternalToolService::ExternalToolService() :
        ExternalToolService{ ExternalToolOperations{
            _githubDesktopCandidates,
            _externalEditorCandidates,
            _isRegularFile,
            _isDirectory,
            _exists,
            _launch,
        } }
    {
    }

    ExternalToolService::ExternalToolService(ExternalToolOperations operations) :
        _operations{ std::move(operations) }
    {
    }

    std::optional<GitHubDesktopLauncher> ExternalToolService::FindGitHubDesktop(const std::optional<std::filesystem::path>& configuredPath) const
    {
        if (!_operations.IsRegularFile)
        {
            return std::nullopt;
        }

        if (configuredPath && !configuredPath->empty())
        {
            if (configuredPath->is_absolute() && _isNativeExecutable(*configuredPath) && _operations.IsRegularFile(*configuredPath))
            {
                return GitHubDesktopLauncher{ *configuredPath, _invocationForConfiguredPath(*configuredPath) };
            }
            return std::nullopt;
        }

        if (!_operations.GitHubDesktopCandidates)
        {
            return std::nullopt;
        }

        for (const auto& candidate : _operations.GitHubDesktopCandidates())
        {
            if (!candidate.Executable.empty() && candidate.Executable.is_absolute() && _isNativeExecutable(candidate.Executable) && _operations.IsRegularFile(candidate.Executable))
            {
                return candidate;
            }
        }
        return std::nullopt;
    }

    std::optional<std::filesystem::path> ExternalToolService::FindExternalEditor(const std::optional<std::filesystem::path>& configuredPath) const
    {
        if (!_operations.IsRegularFile)
        {
            return std::nullopt;
        }

        if (configuredPath && !configuredPath->empty())
        {
            if (configuredPath->is_absolute() && _isNativeExecutable(*configuredPath) && _operations.IsRegularFile(*configuredPath))
            {
                return *configuredPath;
            }
            return std::nullopt;
        }

        if (!_operations.ExternalEditorCandidates)
        {
            return std::nullopt;
        }

        for (const auto& candidate : _operations.ExternalEditorCandidates())
        {
            if (!candidate.empty() && candidate.is_absolute() && _isNativeExecutable(candidate) && _operations.IsRegularFile(candidate))
            {
                return candidate;
            }
        }
        return std::nullopt;
    }

    std::optional<std::filesystem::path> ExternalToolService::ResolveGitHubDesktopTarget(const std::filesystem::path& workingDirectory) const
    {
        if (!_operations.IsDirectory || !_operations.Exists || workingDirectory.empty() || !workingDirectory.is_absolute())
        {
            return std::nullopt;
        }

        const auto original = workingDirectory.lexically_normal();
        if (!_operations.IsDirectory(original))
        {
            return std::nullopt;
        }

        // A .git entry can be either a directory (normal repository) or a file
        // (worktree/submodule). Existence is therefore the intentional check.
        auto current = original;
        for (;;)
        {
            if (_operations.Exists(current / L".git"))
            {
                return current;
            }

            const auto parent = current.parent_path();
            if (parent.empty() || parent == current)
            {
                break;
            }
            current = parent;
        }

        // GitHub Desktop can also add/open an ordinary folder, so absence of a
        // repository marker is not an error.
        return original;
    }

    LaunchResult ExternalToolService::OpenInGitHubDesktop(const std::filesystem::path& workingDirectory,
                                                          const std::optional<std::filesystem::path>& configuredPath) const
    {
        LaunchResult result;

        const auto target = ResolveGitHubDesktopTarget(workingDirectory);
        if (!target)
        {
            result.Error = LaunchError::InvalidWorkingDirectory;
            return result;
        }
        result.Target = *target;

        const auto launcher = FindGitHubDesktop(configuredPath);
        if (!launcher)
        {
            result.Error = LaunchError::GitHubDesktopNotFound;
            return result;
        }
        result.Executable = launcher->Executable;
        result.Invocation = launcher->Invocation;
        switch (launcher->Invocation)
        {
        case GitHubDesktopInvocation::CommandLine:
            result.Arguments = { L"open", result.Target.native() };
            break;
        case GitHubDesktopInvocation::DesktopExecutable:
        default:
            result.Arguments = { L"--cli-open=" + result.Target.native() };
            break;
        }

        if (!_operations.Launch)
        {
            result.Error = LaunchError::LaunchFailed;
            result.SystemError = std::make_error_code(std::errc::function_not_supported);
            return result;
        }

        result.SystemError = _operations.Launch(result.Executable, result.Arguments);
        if (result.SystemError)
        {
            result.Error = LaunchError::LaunchFailed;
        }
        return result;
    }

    LaunchResult ExternalToolService::OpenInExternalEditor(const std::optional<std::filesystem::path>& configuredPath,
                                                           const std::filesystem::path& settingsFile,
                                                           const std::filesystem::path& settingsDirectory) const
    {
        LaunchResult result;

        const auto executable = FindExternalEditor(configuredPath);
        if (!executable)
        {
            result.Error = LaunchError::ExternalEditorNotFound;
            return result;
        }
        result.Executable = *executable;

        if (!_operations.IsRegularFile || !_operations.IsDirectory)
        {
            result.Error = LaunchError::ExternalEditorTargetUnavailable;
            return result;
        }

        if (!settingsFile.empty() && settingsFile.is_absolute() && _operations.IsRegularFile(settingsFile))
        {
            result.Target = settingsFile.lexically_normal();
        }
        else if (!settingsDirectory.empty() && settingsDirectory.is_absolute() && _operations.IsDirectory(settingsDirectory))
        {
            result.Target = settingsDirectory.lexically_normal();
        }
        else
        {
            result.Error = LaunchError::ExternalEditorTargetUnavailable;
            return result;
        }

        result.Arguments = { result.Target.native() };
        if (!_operations.Launch)
        {
            result.Error = LaunchError::LaunchFailed;
            result.SystemError = std::make_error_code(std::errc::function_not_supported);
            return result;
        }

        result.SystemError = _operations.Launch(result.Executable, result.Arguments);
        if (result.SystemError)
        {
            result.Error = LaunchError::LaunchFailed;
        }
        return result;
    }

    std::vector<std::filesystem::path> ExternalToolService::GetPathExecutableCandidates(const std::wstring_view pathValue,
                                                                                        const std::wstring_view executable)
    {
        std::vector<std::filesystem::path> candidates;
        const Path executablePath{ executable };
        if (pathValue.empty() || executablePath.empty() || executablePath.is_absolute() || executablePath.has_parent_path())
        {
            return candidates;
        }

        const auto trimOuterWhitespace = [](std::wstring_view value) noexcept {
            while (!value.empty() && (value.front() == L' ' || value.front() == L'\t'))
            {
                value.remove_prefix(1);
            }
            while (!value.empty() && (value.back() == L' ' || value.back() == L'\t'))
            {
                value.remove_suffix(1);
            }
            return value;
        };

        size_t offset = 0;
        for (;;)
        {
            const auto separator = pathValue.find(L';', offset);
            auto entry = trimOuterWhitespace(pathValue.substr(offset, separator == std::wstring_view::npos ? separator : separator - offset));
            if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
            {
                entry = entry.substr(1, entry.size() - 2);
            }

            if (!entry.empty() && entry.find(L'"') == std::wstring_view::npos)
            {
                const Path directory{ entry };
                if (directory.is_absolute())
                {
                    auto candidate = (directory / executablePath).lexically_normal();
                    if (candidate.is_absolute())
                    {
                        candidates.emplace_back(std::move(candidate));
                    }
                }
            }

            if (separator == std::wstring_view::npos)
            {
                break;
            }
            offset = separator + 1;
        }
        return candidates;
    }

    std::wstring ExternalToolService::QuoteArgument(const std::wstring_view argument)
    {
        if (argument.empty())
        {
            return L"\"\"";
        }

        if (argument.find_first_of(L" \t\n\v\"") == std::wstring_view::npos)
        {
            return std::wstring{ argument };
        }

        std::wstring quoted;
        quoted.reserve(argument.size() + 2);
        quoted.push_back(L'\"');

        size_t backslashes = 0;
        for (const auto character : argument)
        {
            if (character == L'\\')
            {
                ++backslashes;
                continue;
            }

            if (character == L'\"')
            {
                // Backslashes before a quote must be doubled, and the quote
                // itself escaped, to survive CommandLineToArgvW parsing.
                quoted.append(backslashes * 2 + 1, L'\\');
                quoted.push_back(character);
            }
            else
            {
                quoted.append(backslashes, L'\\');
                quoted.push_back(character);
            }
            backslashes = 0;
        }

        // Double trailing backslashes so they do not escape the closing quote.
        quoted.append(backslashes * 2, L'\\');
        quoted.push_back(L'\"');
        return quoted;
    }

    std::wstring ExternalToolService::BuildParameterString(const std::vector<std::wstring>& arguments)
    {
        std::wstring parameters;
        for (const auto& argument : arguments)
        {
            if (!parameters.empty())
            {
                parameters.push_back(L' ');
            }
            parameters.append(QuoteArgument(argument));
        }
        return parameters;
    }
}
