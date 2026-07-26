// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"

#include "LocalVersionHistoryService.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cwchar>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>

namespace fs = std::filesystem;

namespace
{
    using namespace Microsoft::Terminal::Settings::Editor::History;

    constexpr std::string_view OwnerMarkerContents{ "WindowsTerminal.LocalVersionHistory.v1\n" };
    constexpr std::wstring_view OwnerMarkerName{ L".terminal-history-owner" };
    constexpr std::wstring_view LockFileName{ L"history.lock" };
    constexpr std::wstring_view SnapshotPath{ L"settings.json" };
    constexpr std::wstring_view SnapshotRefPrefix{ L"refs/terminal-history/snapshots/" };
    constexpr std::wstring_view NotesRef{ L"terminal-settings-labels" };

    std::atomic<unsigned long> UniqueNameCounter{};

    class UniqueHandle
    {
    public:
        UniqueHandle() noexcept = default;
        explicit UniqueHandle(HANDLE value) noexcept : _value{ value } {}
        UniqueHandle(const UniqueHandle&) = delete;
        UniqueHandle& operator=(const UniqueHandle&) = delete;
        UniqueHandle(UniqueHandle&& other) noexcept : _value{ std::exchange(other._value, INVALID_HANDLE_VALUE) } {}
        UniqueHandle& operator=(UniqueHandle&& other) noexcept
        {
            if (this != &other)
            {
                reset(other.release());
            }
            return *this;
        }
        ~UniqueHandle() noexcept
        {
            reset();
        }

        [[nodiscard]] HANDLE get() const noexcept { return _value; }
        [[nodiscard]] explicit operator bool() const noexcept { return _value != nullptr && _value != INVALID_HANDLE_VALUE; }
        [[nodiscard]] HANDLE release() noexcept { return std::exchange(_value, INVALID_HANDLE_VALUE); }
        void reset(HANDLE value = INVALID_HANDLE_VALUE) noexcept
        {
            if (*this)
            {
                CloseHandle(_value);
            }
            _value = value;
        }

    private:
        HANDLE _value{ INVALID_HANDLE_VALUE };
    };

    class AttributeList
    {
    public:
        explicit AttributeList(size_t size) : _storage(size)
        {
            _list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(_storage.data());
        }
        AttributeList(const AttributeList&) = delete;
        AttributeList& operator=(const AttributeList&) = delete;
        ~AttributeList()
        {
            if (_initialized)
            {
                DeleteProcThreadAttributeList(_list);
            }
        }
        [[nodiscard]] LPPROC_THREAD_ATTRIBUTE_LIST get() const noexcept { return _list; }
        void initialized() noexcept { _initialized = true; }

    private:
        std::vector<std::byte> _storage;
        LPPROC_THREAD_ATTRIBUTE_LIST _list{};
        bool _initialized{};
    };

    class RepositoryFileLock
    {
    public:
        RepositoryFileLock(const fs::path& path, const std::chrono::milliseconds timeout)
        {
            _handle.reset(CreateFileW(path.c_str(),
                                      GENERIC_READ | GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE,
                                      nullptr,
                                      OPEN_ALWAYS,
                                      FILE_ATTRIBUTE_HIDDEN,
                                      nullptr));
            if (!_handle)
            {
                _systemError = GetLastError();
                return;
            }

            const auto deadline = std::chrono::steady_clock::now() + timeout;
            for (;;)
            {
                if (LockFileEx(_handle.get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &_overlapped))
                {
                    _locked = true;
                    return;
                }

                _systemError = GetLastError();
                if (_systemError != ERROR_LOCK_VIOLATION || std::chrono::steady_clock::now() >= deadline)
                {
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{ 20 });
            }
        }

        RepositoryFileLock(const RepositoryFileLock&) = delete;
        RepositoryFileLock& operator=(const RepositoryFileLock&) = delete;
        ~RepositoryFileLock()
        {
            if (_locked)
            {
                UnlockFileEx(_handle.get(), 0, 1, 0, &_overlapped);
            }
        }

        [[nodiscard]] explicit operator bool() const noexcept { return _locked; }
        [[nodiscard]] unsigned long SystemError() const noexcept { return _systemError; }

    private:
        UniqueHandle _handle;
        OVERLAPPED _overlapped{};
        unsigned long _systemError{};
        bool _locked{};
    };

    [[nodiscard]] fs::path normalizePath(const fs::path& value)
    {
        std::error_code error;
        auto absolute = fs::absolute(value, error);
        if (error)
        {
            return value.lexically_normal();
        }

        auto canonical = fs::weakly_canonical(absolute, error);
        return error ? absolute.lexically_normal() : canonical.lexically_normal();
    }

    [[nodiscard]] std::optional<fs::path> environmentPath(const wchar_t* name)
    {
        const auto required = GetEnvironmentVariableW(name, nullptr, 0);
        if (required == 0)
        {
            return std::nullopt;
        }
        std::wstring value(required, L'\0');
        const auto written = GetEnvironmentVariableW(name, value.data(), required);
        if (written == 0 || written >= required)
        {
            return std::nullopt;
        }
        value.resize(written);
        return fs::path{ std::move(value) };
    }

    [[nodiscard]] fs::path resolveGitExecutable(const fs::path& requested)
    {
        std::error_code error;
        if (requested.is_absolute() && fs::is_regular_file(requested, error) && !error)
        {
            return normalizePath(requested);
        }
        error.clear();
        if (requested.is_absolute())
        {
            // Preserve an absolute missing path so CreateProcess can report the
            // normal GitNotAvailable error without searching anywhere else.
            return requested;
        }
        if (requested.has_parent_path())
        {
            // Relative paths with a directory component depend on the app's
            // current working directory and are therefore not safe launchers.
            return {};
        }

        // Enumerate PATH entries ourselves instead of using SearchPathW. The
        // latter searches the current directory and could execute a planted
        // git.exe beside user content before reaching an installed Git.
        if (const auto pathEnvironment = environmentPath(L"PATH"))
        {
            const auto pathValue = pathEnvironment->native();
            size_t offset{};
            for (;;)
            {
                const auto separator = pathValue.find(L';', offset);
                auto entry = std::wstring_view{ pathValue }.substr(offset, separator == std::wstring::npos ? separator : separator - offset);
                while (!entry.empty() && (entry.front() == L' ' || entry.front() == L'\t'))
                {
                    entry.remove_prefix(1);
                }
                while (!entry.empty() && (entry.back() == L' ' || entry.back() == L'\t'))
                {
                    entry.remove_suffix(1);
                }
                if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
                {
                    entry = entry.substr(1, entry.size() - 2);
                }

                if (!entry.empty() && entry.find(L'"') == std::wstring_view::npos)
                {
                    const fs::path directory{ std::wstring{ entry } };
                    if (directory.is_absolute())
                    {
                        const auto candidate = (directory / requested).lexically_normal();
                        if (candidate.is_absolute() && fs::is_regular_file(candidate, error) && !error)
                        {
                            return normalizePath(candidate);
                        }
                        error.clear();
                    }
                }

                if (separator == std::wstring::npos)
                {
                    break;
                }
                offset = separator + 1;
            }
        }

        if (_wcsicmp(requested.filename().c_str(), L"git.exe") != 0)
        {
            return requested;
        }

        std::vector<fs::path> candidates;
        for (const auto variable : { L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)" })
        {
            if (const auto root = environmentPath(variable))
            {
                candidates.emplace_back(*root / L"Git" / L"cmd" / L"git.exe");
            }
        }
        if (const auto local = environmentPath(L"LOCALAPPDATA"))
        {
            candidates.emplace_back(*local / L"Programs" / L"Git" / L"cmd" / L"git.exe");

            // GitHub Desktop ships a private Git. Its app-* directory is
            // versioned, so discover it dynamically and use it only after a
            // regular Git for Windows installation was not found.
            const auto desktopRoot = *local / L"GitHubDesktop";
            for (fs::directory_iterator iterator{ desktopRoot, error }, end; !error && iterator != end; iterator.increment(error))
            {
                if (iterator->is_directory(error) && !error && iterator->path().filename().wstring().starts_with(L"app-"))
                {
                    candidates.emplace_back(iterator->path() / L"resources" / L"app" / L"git" / L"cmd" / L"git.exe");
                }
                error.clear();
            }
            error.clear();
        }
        for (const auto& candidate : candidates)
        {
            if (fs::is_regular_file(candidate, error) && !error)
            {
                return normalizePath(candidate);
            }
            error.clear();
        }
        return {};
    }

    [[nodiscard]] bool isMissing(const std::error_code& error) noexcept
    {
        return error == std::errc::no_such_file_or_directory;
    }

    [[nodiscard]] bool componentEqual(const fs::path& left, const fs::path& right) noexcept
    {
#ifdef _WIN32
        return _wcsicmp(left.c_str(), right.c_str()) == 0;
#else
        return left == right;
#endif
    }

    [[nodiscard]] bool pathEqual(const fs::path& left, const fs::path& right) noexcept
    {
        const auto normalizedLeft = normalizePath(left);
        const auto normalizedRight = normalizePath(right);
        return componentEqual(normalizedLeft, normalizedRight);
    }

    [[nodiscard]] bool isWithin(const fs::path& candidate, const fs::path& parent) noexcept
    {
        const auto normalizedCandidate = normalizePath(candidate);
        const auto normalizedParent = normalizePath(parent);
        auto child = normalizedCandidate.begin();
        for (auto root = normalizedParent.begin(); root != normalizedParent.end(); ++root, ++child)
        {
            if (child == normalizedCandidate.end() || !componentEqual(*child, *root))
            {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] std::string narrow(const std::wstring_view value)
    {
        if (value.empty())
        {
            return {};
        }
        const auto required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (required <= 0)
        {
            return {};
        }
        std::string result(static_cast<size_t>(required), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), required, nullptr, nullptr);
        return result;
    }

    [[nodiscard]] std::wstring widen(const std::string_view value)
    {
        if (value.empty())
        {
            return {};
        }
        const auto required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (required <= 0)
        {
            return {};
        }
        std::wstring result(static_cast<size_t>(required), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), required);
        return result;
    }

    [[nodiscard]] std::wstring widenAscii(const std::string_view value)
    {
        return { value.begin(), value.end() };
    }

    [[nodiscard]] HistoryError makeError(const HistoryErrorCode code,
                                         std::string operation,
                                         std::string message,
                                         const std::error_code systemError = {})
    {
        HistoryError result;
        result.Code = code;
        result.Operation = std::move(operation);
        result.Message = std::move(message);
        result.SystemError = systemError;
        return result;
    }

    [[nodiscard]] std::string trimAscii(std::string value)
    {
        while (!value.empty() && (value.back() == '\r' || value.back() == '\n' || value.back() == ' ' || value.back() == '\t'))
        {
            value.pop_back();
        }
        size_t first{};
        while (first < value.size() && (value[first] == '\r' || value[first] == '\n' || value[first] == ' ' || value[first] == '\t'))
        {
            ++first;
        }
        value.erase(0, first);
        return value;
    }

    [[nodiscard]] std::wstring makeUniqueSuffix()
    {
        FILETIME fileTime{};
        GetSystemTimeAsFileTime(&fileTime);
        ULARGE_INTEGER ticks{};
        ticks.HighPart = fileTime.dwHighDateTime;
        ticks.LowPart = fileTime.dwLowDateTime;

        std::wostringstream stream;
        stream << std::hex << std::setw(16) << std::setfill(L'0') << ticks.QuadPart
               << L'-' << std::setw(8) << GetCurrentProcessId()
               << L'-' << std::setw(8) << ++UniqueNameCounter;
        return stream.str();
    }

    [[nodiscard]] bool buildSanitizedGitEnvironment(std::vector<wchar_t>& block, unsigned long& systemError)
    {
        const auto rawEnvironment = GetEnvironmentStringsW();
        if (!rawEnvironment)
        {
            systemError = GetLastError();
            return false;
        }

        std::vector<std::wstring> variables;
        for (auto current = rawEnvironment; *current != L'\0'; current += std::wcslen(current) + 1)
        {
            std::wstring variable{ current };
            const auto separator = variable.find(L'=', variable.starts_with(L'=') ? 1 : 0);
            const auto name = separator == std::wstring::npos ? variable : variable.substr(0, separator);
            const auto gitVariable = name.size() >= 4 && _wcsnicmp(name.c_str(), L"GIT_", 4) == 0;
            const auto credentialVariable = name.size() >= 4 && _wcsnicmp(name.c_str(), L"GCM_", 4) == 0;
            const auto localeVariable = _wcsicmp(name.c_str(), L"LANG") == 0 || _wcsicmp(name.c_str(), L"LC_ALL") == 0;
            if (!gitVariable && !credentialVariable && !localeVariable)
            {
                variables.emplace_back(std::move(variable));
            }
        }
        FreeEnvironmentStringsW(rawEnvironment);

        variables.emplace_back(L"GIT_CONFIG_GLOBAL=NUL");
        variables.emplace_back(L"GIT_CONFIG_NOSYSTEM=1");
        variables.emplace_back(L"GIT_FLUSH=1");
        variables.emplace_back(L"GIT_PAGER=cat");
        variables.emplace_back(L"GIT_TERMINAL_PROMPT=0");
        variables.emplace_back(L"GCM_INTERACTIVE=Never");
        variables.emplace_back(L"LANG=C");
        variables.emplace_back(L"LC_ALL=C");
        std::sort(variables.begin(), variables.end(), [](const std::wstring& left, const std::wstring& right) {
            return _wcsicmp(left.c_str(), right.c_str()) < 0;
        });

        size_t required = 1;
        for (const auto& variable : variables)
        {
            if (variable.size() > 32766 || required > 32767 - variable.size() - 1)
            {
                systemError = ERROR_BAD_ENVIRONMENT;
                return false;
            }
            required += variable.size() + 1;
        }
        block.clear();
        block.reserve(required);
        for (const auto& variable : variables)
        {
            block.insert(block.end(), variable.begin(), variable.end());
            block.push_back(L'\0');
        }
        block.push_back(L'\0');
        return true;
    }

    [[nodiscard]] bool readFileBounded(const fs::path& path, const size_t maximumBytes, std::string& contents, HistoryError& error)
    {
        std::error_code filesystemError;
        const auto size = fs::file_size(path, filesystemError);
        if (filesystemError)
        {
            error = makeError(HistoryErrorCode::IoFailure, "read", "Unable to determine the settings file size.", filesystemError);
            return false;
        }
        if (size > maximumBytes || size > static_cast<uintmax_t>((std::numeric_limits<std::streamsize>::max)()))
        {
            error = makeError(HistoryErrorCode::SettingsFileTooLarge, "read", "The settings file exceeds the configured history size limit.");
            return false;
        }

        std::ifstream stream{ path, std::ios::binary };
        if (!stream)
        {
            error = makeError(HistoryErrorCode::IoFailure, "read", "Unable to open the settings file.", std::error_code{ errno, std::generic_category() });
            return false;
        }
        contents.assign(std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{});
        if ((!stream.eof() && stream.fail()) || contents.size() > maximumBytes)
        {
            error = makeError(HistoryErrorCode::IoFailure, "read", "Unable to read the complete settings file.", std::error_code{ errno, std::generic_category() });
            return false;
        }
        return true;
    }

    [[nodiscard]] bool writeNewFile(const fs::path& path, const std::string_view contents, unsigned long& systemError)
    {
        UniqueHandle file{ CreateFileW(path.c_str(),
                                       GENERIC_WRITE,
                                       0,
                                       nullptr,
                                       CREATE_NEW,
                                       FILE_ATTRIBUTE_NORMAL,
                                       nullptr) };
        if (!file)
        {
            systemError = GetLastError();
            return false;
        }

        size_t offset{};
        while (offset < contents.size())
        {
            const auto remaining = (std::min)(contents.size() - offset, static_cast<size_t>((std::numeric_limits<DWORD>::max)()));
            DWORD written{};
            if (!WriteFile(file.get(), contents.data() + offset, static_cast<DWORD>(remaining), &written, nullptr) || written == 0)
            {
                systemError = GetLastError();
                return false;
            }
            offset += written;
        }
        if (!FlushFileBuffers(file.get()))
        {
            systemError = GetLastError();
            return false;
        }
        return true;
    }

    [[nodiscard]] bool atomicWrite(const fs::path& destination,
                                   const std::string_view contents,
                                   const bool retainBackup,
                                   std::optional<fs::path>& backup,
                                   HistoryError& error)
    {
        const auto parent = destination.parent_path();
        std::error_code filesystemError;
        if (parent.empty() || !fs::is_directory(parent, filesystemError) || filesystemError)
        {
            error = makeError(HistoryErrorCode::DestinationInvalid, "write", "The destination directory does not exist.", filesystemError);
            return false;
        }
        if (fs::is_directory(destination, filesystemError) && !filesystemError)
        {
            error = makeError(HistoryErrorCode::DestinationInvalid, "write", "The destination is a directory.");
            return false;
        }

        fs::path temporary;
        unsigned long systemError{};
        for (size_t attempt = 0; attempt < 16; ++attempt)
        {
            temporary = parent / (destination.filename().wstring() + L".terminal-history-tmp-" + makeUniqueSuffix());
            if (writeNewFile(temporary, contents, systemError))
            {
                break;
            }
            if (systemError != ERROR_FILE_EXISTS && systemError != ERROR_ALREADY_EXISTS)
            {
                error = makeError(HistoryErrorCode::IoFailure, "write", "Unable to create the atomic temporary file.", std::error_code{ static_cast<int>(systemError), std::system_category() });
                return false;
            }
            temporary.clear();
        }
        if (temporary.empty())
        {
            error = makeError(HistoryErrorCode::IoFailure, "write", "Unable to allocate a unique temporary file.");
            return false;
        }

        const auto removeTemporary = [&]() noexcept {
            std::error_code ignored;
            fs::remove(temporary, ignored);
        };

        const auto destinationExists = fs::exists(destination, filesystemError);
        if (filesystemError)
        {
            removeTemporary();
            error = makeError(HistoryErrorCode::IoFailure, "write", "Unable to inspect the destination.", filesystemError);
            return false;
        }

        if (destinationExists && retainBackup)
        {
            const auto backupPath = parent / (destination.filename().wstring() + L".terminal-history-backup-" + makeUniqueSuffix());
            if (!ReplaceFileW(destination.c_str(), temporary.c_str(), backupPath.c_str(), REPLACEFILE_WRITE_THROUGH, nullptr, nullptr))
            {
                systemError = GetLastError();
                removeTemporary();
                error = makeError(HistoryErrorCode::IoFailure, "write", "Atomic replacement failed; the original file was left in place.", std::error_code{ static_cast<int>(systemError), std::system_category() });
                return false;
            }
            backup = backupPath;
            return true;
        }

        const auto flags = MOVEFILE_WRITE_THROUGH | (destinationExists ? MOVEFILE_REPLACE_EXISTING : 0);
        if (!MoveFileExW(temporary.c_str(), destination.c_str(), flags))
        {
            systemError = GetLastError();
            removeTemporary();
            error = makeError(HistoryErrorCode::IoFailure, "write", "Atomic file publication failed.", std::error_code{ static_cast<int>(systemError), std::system_category() });
            return false;
        }
        return true;
    }

    [[nodiscard]] HistoryError lockError(const RepositoryFileLock& lock)
    {
        const auto value = lock.SystemError();
        const auto timedOut = value == ERROR_LOCK_VIOLATION;
        return makeError(timedOut ? HistoryErrorCode::LockTimedOut : HistoryErrorCode::IoFailure,
                         "lock",
                         timedOut ? "Timed out waiting for another version-history operation." : "Unable to lock the version-history repository.",
                         std::error_code{ static_cast<int>(value), std::system_category() });
    }
}

namespace Microsoft::Terminal::Settings::Editor::History
{
    std::wstring LocalVersionHistoryService::QuoteWindowsArgument(const std::wstring_view argument)
    {
        if (argument.empty())
        {
            return L"\"\"";
        }

        const auto needsQuotes = argument.find_first_of(L" \t\n\v\"") != std::wstring_view::npos;
        if (!needsQuotes)
        {
            return std::wstring{ argument };
        }

        std::wstring result{ L'\"' };
        size_t backslashes{};
        for (const auto character : argument)
        {
            if (character == L'\\')
            {
                ++backslashes;
                continue;
            }
            if (character == L'\"')
            {
                result.append(backslashes * 2 + 1, L'\\');
                result.push_back(L'\"');
                backslashes = 0;
                continue;
            }
            result.append(backslashes, L'\\');
            backslashes = 0;
            result.push_back(character);
        }
        result.append(backslashes * 2, L'\\');
        result.push_back(L'\"');
        return result;
    }

    ProcessResult LocalVersionHistoryService::RunProcess(const ProcessRequest& request)
    {
        ProcessResult result;
        if (request.Executable.empty() || request.WorkingDirectory.empty() || request.Timeout.count() <= 0 || request.MaximumOutputBytes == 0)
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = ERROR_INVALID_PARAMETER;
            return result;
        }

        SECURITY_ATTRIBUTES securityAttributes{ sizeof(securityAttributes), nullptr, TRUE };
        HANDLE rawRead{};
        HANDLE rawWrite{};
        if (!CreatePipe(&rawRead, &rawWrite, &securityAttributes, 0))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }
        UniqueHandle readPipe{ rawRead };
        UniqueHandle writePipe{ rawWrite };
        HANDLE rawErrorRead{};
        HANDLE rawErrorWrite{};
        if (!CreatePipe(&rawErrorRead, &rawErrorWrite, &securityAttributes, 0))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }
        UniqueHandle errorReadPipe{ rawErrorRead };
        UniqueHandle errorWritePipe{ rawErrorWrite };
        if (!SetHandleInformation(readPipe.get(), HANDLE_FLAG_INHERIT, 0) ||
            !SetHandleInformation(errorReadPipe.get(), HANDLE_FLAG_INHERIT, 0))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }

        UniqueHandle nullInput{ CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &securityAttributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };
        if (!nullInput)
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }

        SIZE_T attributeBytes{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
        if (attributeBytes == 0)
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }
        AttributeList attributes{ attributeBytes };
        if (!InitializeProcThreadAttributeList(attributes.get(), 1, 0, &attributeBytes))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }
        attributes.initialized();
        std::array inheritedHandles{ writePipe.get(), errorWritePipe.get(), nullInput.get() };
        if (!UpdateProcThreadAttribute(attributes.get(),
                                       0,
                                       PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                       inheritedHandles.data(),
                                       inheritedHandles.size() * sizeof(HANDLE),
                                       nullptr,
                                       nullptr))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }

        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = nullInput.get();
        startup.StartupInfo.hStdOutput = writePipe.get();
        startup.StartupInfo.hStdError = errorWritePipe.get();
        startup.lpAttributeList = attributes.get();

        std::wstring commandLine = QuoteWindowsArgument(request.Executable.native());
        for (const auto& argument : request.Arguments)
        {
            commandLine.push_back(L' ');
            commandLine.append(QuoteWindowsArgument(argument));
        }

        PROCESS_INFORMATION processInfo{};
        std::vector<wchar_t> environment;
        if (request.SanitizeGitEnvironment && !buildSanitizedGitEnvironment(environment, result.SystemError))
        {
            result.Failure = ProcessFailure::Launch;
            return result;
        }
        const auto flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED |
                           (request.SanitizeGitEnvironment ? CREATE_UNICODE_ENVIRONMENT : 0);
        if (!CreateProcessW(request.Executable.c_str(),
                            commandLine.data(),
                            nullptr,
                            nullptr,
                            TRUE,
                            flags,
                            request.SanitizeGitEnvironment ? environment.data() : nullptr,
                            request.WorkingDirectory.c_str(),
                            &startup.StartupInfo,
                            &processInfo))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            return result;
        }
        UniqueHandle process{ processInfo.hProcess };
        UniqueHandle thread{ processInfo.hThread };

        UniqueHandle job{ CreateJobObjectW(nullptr, nullptr) };
        if (!job)
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            TerminateProcess(process.get(), ERROR_OPERATION_ABORTED);
            return result;
        }
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limit, sizeof(limit)) ||
            !AssignProcessToJobObject(job.get(), process.get()))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            TerminateProcess(process.get(), ERROR_OPERATION_ABORTED);
            return result;
        }
        if (ResumeThread(thread.get()) == static_cast<DWORD>(-1))
        {
            result.Failure = ProcessFailure::Launch;
            result.SystemError = GetLastError();
            TerminateJobObject(job.get(), ERROR_OPERATION_ABORTED);
            return result;
        }

        writePipe.reset();
        errorWritePipe.reset();
        nullInput.reset();
        const auto deadline = std::chrono::steady_clock::now() + request.Timeout;
        bool exited{};

        enum class DrainStatus
        {
            Ok,
            Error,
            OutputLimit,
        };
        unsigned long drainError{};
        const auto drain = [&](const UniqueHandle& pipe, std::string& destination) -> DrainStatus {
            DWORD available{};
            if (!PeekNamedPipe(pipe.get(), nullptr, 0, nullptr, &available, nullptr))
            {
                const auto value = GetLastError();
                if (value == ERROR_BROKEN_PIPE)
                {
                    return DrainStatus::Ok;
                }
                drainError = value;
                return DrainStatus::Error;
            }

            while (available > 0)
            {
                std::array<char, 8192> buffer{};
                const auto requested = (std::min)(available, static_cast<DWORD>(buffer.size()));
                DWORD read{};
                if (!ReadFile(pipe.get(), buffer.data(), requested, &read, nullptr))
                {
                    const auto value = GetLastError();
                    if (value == ERROR_BROKEN_PIPE)
                    {
                        return DrainStatus::Ok;
                    }
                    drainError = value;
                    return DrainStatus::Error;
                }
                const auto total = result.Output.size() + result.ErrorOutput.size();
                if (total + read > request.MaximumOutputBytes)
                {
                    const auto remaining = request.MaximumOutputBytes - total;
                    destination.append(buffer.data(), remaining);
                    drainError = ERROR_BUFFER_OVERFLOW;
                    return DrainStatus::OutputLimit;
                }
                destination.append(buffer.data(), read);
                available -= read;
            }
            return DrainStatus::Ok;
        };

        for (;;)
        {
            const auto outputStatus = drain(readPipe, result.Output);
            const auto errorStatus = outputStatus == DrainStatus::Ok ? drain(errorReadPipe, result.ErrorOutput) : outputStatus;
            if (outputStatus == DrainStatus::OutputLimit || errorStatus == DrainStatus::OutputLimit)
            {
                result.Failure = ProcessFailure::OutputLimit;
                result.SystemError = ERROR_BUFFER_OVERFLOW;
                TerminateJobObject(job.get(), ERROR_BUFFER_OVERFLOW);
                WaitForSingleObject(process.get(), 5000);
                return result;
            }
            if (outputStatus == DrainStatus::Error || errorStatus == DrainStatus::Error)
            {
                result.Failure = ProcessFailure::Wait;
                result.SystemError = drainError;
                TerminateJobObject(job.get(), ERROR_OPERATION_ABORTED);
                WaitForSingleObject(process.get(), 5000);
                return result;
            }

            const auto wait = WaitForSingleObject(process.get(), exited ? 0 : 10);
            if (wait == WAIT_OBJECT_0)
            {
                if (exited)
                {
                    break;
                }
                exited = true;
                continue; // one final pipe drain after process termination
            }
            if (wait == WAIT_FAILED)
            {
                result.Failure = ProcessFailure::Wait;
                result.SystemError = GetLastError();
                TerminateJobObject(job.get(), ERROR_OPERATION_ABORTED);
                WaitForSingleObject(process.get(), 5000);
                return result;
            }
            if (std::chrono::steady_clock::now() >= deadline)
            {
                result.Failure = ProcessFailure::Timeout;
                result.SystemError = WAIT_TIMEOUT;
                TerminateJobObject(job.get(), WAIT_TIMEOUT);
                WaitForSingleObject(process.get(), 5000);
                return result;
            }
        }

        DWORD exitCode{};
        if (!GetExitCodeProcess(process.get(), &exitCode))
        {
            result.Failure = ProcessFailure::Wait;
            result.SystemError = GetLastError();
            return result;
        }
        result.ExitCode = static_cast<int>(exitCode);
        return result;
    }

    LocalVersionHistoryService::LocalVersionHistoryService(HistoryConfiguration configuration) :
        _configuration{ std::move(configuration) }
    {
        _configuration.GitExecutable = resolveGitExecutable(_configuration.GitExecutable);
        _appDataDirectory = normalizePath(_configuration.AppDataDirectory);
        _repositoryRoot = normalizePath(_configuration.RepositoryRootOverride.value_or(DefaultRepositoryRoot(_appDataDirectory)));
        if (!_configuration.ProcessRunner)
        {
            _configuration.ProcessRunner = &LocalVersionHistoryService::RunProcess;
        }
    }

    const fs::path& LocalVersionHistoryService::RepositoryRoot() const noexcept
    {
        return _repositoryRoot;
    }

    fs::path LocalVersionHistoryService::DefaultRepositoryRoot(const fs::path& appDataDirectory)
    {
        const auto normalized = normalizePath(appDataDirectory);
        if (normalized.empty() || normalized.filename().empty() || normalized.parent_path().empty())
        {
            return {};
        }
        return normalized.parent_path() / (normalized.filename().wstring() + L".terminal-history");
    }

    HistoryError LocalVersionHistoryService::_ValidateConfiguration() const
    {
        if (_appDataDirectory.empty() || _repositoryRoot.empty())
        {
            return makeError(HistoryErrorCode::InvalidConfiguration, "configuration", "App data and repository paths must not be empty.");
        }
        if (_configuration.GitExecutable.empty())
        {
            return makeError(HistoryErrorCode::GitNotAvailable, "configuration", "Git could not be resolved from an absolute configured path or an absolute PATH entry.");
        }
        if (_configuration.Retention == 0 ||
            _configuration.Retention > _configuration.MaximumSnapshotsToList ||
            _configuration.MaximumSnapshotsToList == 0 ||
            _configuration.MaximumSnapshotsToList > 500 ||
            _configuration.MaximumSettingsBytes == 0 ||
            _configuration.MaximumProcessOutputBytes == 0 ||
            _configuration.MaximumProcessOutputBytes < _configuration.MaximumSettingsBytes ||
            _configuration.ProcessTimeout.count() <= 0 ||
            _configuration.MaintenanceTimeout.count() <= 0 ||
            _configuration.LockTimeout.count() <= 0)
        {
            return makeError(HistoryErrorCode::InvalidConfiguration, "configuration", "History bounds and timeouts must be positive and internally consistent.");
        }

        std::error_code error;
        if (!fs::is_directory(_appDataDirectory, error) || error)
        {
            return makeError(HistoryErrorCode::InvalidConfiguration, "configuration", "The app data directory does not exist.", error);
        }

        // Enforce the documented storage boundary even when an override is
        // supplied. A sibling remains app-owned while ensuring that .git can
        // never appear in the directory that owns settings.json.
        if (pathEqual(_appDataDirectory, _repositoryRoot) ||
            isWithin(_repositoryRoot, _appDataDirectory) ||
            isWithin(_appDataDirectory, _repositoryRoot) ||
            !pathEqual(_appDataDirectory.parent_path(), _repositoryRoot.parent_path()))
        {
            return makeError(HistoryErrorCode::UnsafeRepositoryLocation, "configuration", "The version-history repository must be a distinct sibling of the app data directory.");
        }

        const auto repositoryExists = fs::exists(_repositoryRoot, error);
        if (error)
        {
            return makeError(HistoryErrorCode::IoFailure, "configuration", "Unable to inspect the version-history location.", error);
        }
        if (repositoryExists)
        {
            if (!fs::is_directory(_repositoryRoot, error) || error)
            {
                return makeError(HistoryErrorCode::RepositoryNotOwned, "configuration", "The version-history location is not an owned directory.", error);
            }

            const auto ownerMarker = _repositoryRoot / OwnerMarkerName;
            std::string marker;
            HistoryError markerError;
            const auto markerIsOurs = fs::is_regular_file(ownerMarker, error) && !error &&
                                      readFileBounded(ownerMarker, OwnerMarkerContents.size() + 16, marker, markerError) &&
                                      marker == OwnerMarkerContents;
            error.clear();
            const auto hasGitDirectory = fs::is_directory(_repositoryRoot / L".git", error) && !error;
            if (isMissing(error))
            {
                error.clear();
            }
            if (error)
            {
                return makeError(HistoryErrorCode::IoFailure, "configuration", "Unable to inspect the version-history repository.", error);
            }

            if (hasGitDirectory && !markerIsOurs)
            {
                return makeError(HistoryErrorCode::RepositoryNotOwned, "configuration", "The existing Git repository is not owned by Windows Terminal.");
            }
            if (!hasGitDirectory)
            {
                for (fs::directory_iterator iterator{ _repositoryRoot, error }, end; !error && iterator != end; iterator.increment(error))
                {
                    const auto name = iterator->path().filename();
                    if (!markerIsOurs || (name != OwnerMarkerName && name != LockFileName))
                    {
                        return makeError(HistoryErrorCode::RepositoryNotOwned, "configuration", "The target history directory contains data that Windows Terminal does not own.");
                    }
                }
                if (error)
                {
                    return makeError(HistoryErrorCode::IoFailure, "configuration", "Unable to enumerate the version-history location.", error);
                }
            }
        }
        return {};
    }

    HistoryError LocalVersionHistoryService::_ValidateSource(const fs::path& settingsFile) const
    {
        if (settingsFile.empty())
        {
            return makeError(HistoryErrorCode::SourceNotFound, "snapshot", "The settings file path is empty.");
        }
        const auto normalized = normalizePath(settingsFile);
        if (!isWithin(normalized, _appDataDirectory) || isWithin(normalized, _repositoryRoot))
        {
            return makeError(HistoryErrorCode::UnsafeRepositoryLocation, "snapshot", "Only a settings file owned by the configured app data directory may be snapshotted.");
        }

        std::error_code error;
        if (!fs::is_regular_file(normalized, error) || error)
        {
            return makeError(HistoryErrorCode::SourceNotFound, "snapshot", "The settings file does not exist or is not a regular file.", error);
        }
        const auto size = fs::file_size(normalized, error);
        if (error)
        {
            return makeError(HistoryErrorCode::IoFailure, "snapshot", "Unable to determine the settings file size.", error);
        }
        if (size > _configuration.MaximumSettingsBytes)
        {
            return makeError(HistoryErrorCode::SettingsFileTooLarge, "snapshot", "The settings file exceeds the configured history size limit.");
        }
        return {};
    }

    HistoryError LocalVersionHistoryService::_ValidateRevision(const std::string_view revision)
    {
        if (revision.size() != 40 && revision.size() != 64)
        {
            return makeError(HistoryErrorCode::InvalidRevision, "revision", "A full Git object ID returned by List is required.");
        }
        if (!std::all_of(revision.begin(), revision.end(), [](const unsigned char value) { return std::isxdigit(value) != 0; }))
        {
            return makeError(HistoryErrorCode::InvalidRevision, "revision", "The revision contains non-hexadecimal characters.");
        }
        return {};
    }

    HistoryError LocalVersionHistoryService::_ValidateLabel(const std::wstring_view label)
    {
        if (label.size() > 120)
        {
            return makeError(HistoryErrorCode::InvalidLabel, "label", "Labels are limited to 120 UTF-16 code units.");
        }
        if (std::any_of(label.begin(), label.end(), [](const wchar_t value) {
                return value < 0x20 || value == 0x7f || value == 0x1e || value == 0x1f;
            }))
        {
            return makeError(HistoryErrorCode::InvalidLabel, "label", "Labels may not contain control characters.");
        }
        return {};
    }

    ProcessResult LocalVersionHistoryService::_RunGit(const std::vector<std::wstring>& arguments, const std::chrono::milliseconds timeout) const
    {
        ProcessRequest request;
        request.Executable = _configuration.GitExecutable;
        request.WorkingDirectory = _repositoryRoot;
        request.Timeout = timeout.count() > 0 ? timeout : _configuration.ProcessTimeout;
        request.MaximumOutputBytes = _configuration.MaximumProcessOutputBytes;
        request.SanitizeGitEnvironment = true;
        request.Arguments = {
            L"-c",
            L"color.ui=false",
            L"-c",
            L"core.quotepath=false",
            L"-c",
            L"core.attributesFile=NUL",
            L"-c",
            L"core.autocrlf=false",
            L"-c",
            L"core.safecrlf=false",
            L"-c",
            L"core.fsmonitor=false",
            L"-c",
            L"core.hooksPath=.disabled-hooks",
            L"-c",
            L"commit.gpgSign=false",
            L"-c",
            L"gc.auto=0",
            L"-c",
            L"maintenance.auto=false",
            L"-c",
            L"user.name=Windows Terminal Version History",
            L"-c",
            L"user.email=version-history@localhost",
            L"--no-pager",
        };
        request.Arguments.insert(request.Arguments.end(), arguments.begin(), arguments.end());
        return _configuration.ProcessRunner(request);
    }

    HistoryError LocalVersionHistoryService::_ProcessError(const std::string_view operation, const ProcessResult& result) const
    {
        HistoryErrorCode code{ HistoryErrorCode::GitCommandFailed };
        std::string message{ "Git could not complete the version-history operation." };
        switch (result.Failure)
        {
        case ProcessFailure::Launch:
            code = result.SystemError == ERROR_FILE_NOT_FOUND || result.SystemError == ERROR_PATH_NOT_FOUND ? HistoryErrorCode::GitNotAvailable : HistoryErrorCode::ProcessLaunchFailed;
            message = code == HistoryErrorCode::GitNotAvailable ? "Git is not installed or is not available on PATH." : "The Git process could not be started.";
            break;
        case ProcessFailure::Wait:
            code = HistoryErrorCode::ProcessWaitFailed;
            message = "The Git process could not be monitored safely.";
            break;
        case ProcessFailure::Timeout:
            code = HistoryErrorCode::ProcessTimedOut;
            message = "Git exceeded the bounded operation timeout and was terminated.";
            break;
        case ProcessFailure::OutputLimit:
            code = HistoryErrorCode::ProcessOutputLimitExceeded;
            message = "Git exceeded the bounded output limit and was terminated.";
            break;
        case ProcessFailure::None:
            break;
        }

        HistoryError error = makeError(code,
                                       std::string{ operation },
                                       std::move(message),
                                       result.SystemError == 0 ? std::error_code{} : std::error_code{ static_cast<int>(result.SystemError), std::system_category() });
        error.ProcessExitCode = result.ExitCode;
        // stdout can contain an entire settings snapshot or diff. Never move
        // that potentially sensitive data into a user-facing error payload.
        error.ProcessOutput = result.ErrorOutput;
        return error;
    }

    HistoryOperationResult LocalVersionHistoryService::Initialize()
    {
        std::scoped_lock processLock{ _mutex };
        if (auto error = _ValidateConfiguration())
        {
            return { std::move(error) };
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            return { makeError(HistoryErrorCode::IoFailure, "initialize", "Unable to create the isolated history directory.", filesystemError) };
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            return { lockError(repositoryLock) };
        }
        return _InitializeUnlocked();
    }

    HistoryOperationResult LocalVersionHistoryService::_InitializeUnlocked()
    {
        if (_initialized)
        {
            return {};
        }

        const auto ownerMarker = _repositoryRoot / OwnerMarkerName;
        const auto gitDirectory = _repositoryRoot / L".git";
        std::error_code filesystemError;
        const auto gitExists = fs::is_directory(gitDirectory, filesystemError);
        if (isMissing(filesystemError))
        {
            filesystemError.clear();
        }
        if (filesystemError)
        {
            return { makeError(HistoryErrorCode::IoFailure, "initialize", "Unable to inspect the isolated history directory.", filesystemError) };
        }

        if (!gitExists)
        {
            for (fs::directory_iterator iterator{ _repositoryRoot, filesystemError }, end; !filesystemError && iterator != end; iterator.increment(filesystemError))
            {
                const auto name = iterator->path().filename();
                if (name != LockFileName && name != OwnerMarkerName)
                {
                    return { makeError(HistoryErrorCode::RepositoryNotOwned, "initialize", "The target history directory contains data that Windows Terminal does not own.") };
                }
            }
            if (filesystemError)
            {
                return { makeError(HistoryErrorCode::IoFailure, "initialize", "Unable to enumerate the history directory.", filesystemError) };
            }

            std::optional<fs::path> ignoredBackup;
            HistoryError writeError;
            if (!atomicWrite(ownerMarker, OwnerMarkerContents, false, ignoredBackup, writeError))
            {
                writeError.Operation = "initialize";
                return { std::move(writeError) };
            }

            const auto emptyTemplate = _repositoryRoot / L".empty-git-template";
            fs::create_directory(emptyTemplate, filesystemError);
            if (filesystemError)
            {
                return { makeError(HistoryErrorCode::IoFailure, "initialize", "Unable to create the empty Git template directory.", filesystemError) };
            }
            auto initialized = _RunGit({ L"init", L"--initial-branch=main", L"--template=" + emptyTemplate.wstring(), L"." });
            if (initialized.Failure == ProcessFailure::None && initialized.ExitCode != 0)
            {
                // Git before 2.28 did not support --initial-branch. The
                // fallback remains local and the symbolic HEAD is normalized
                // immediately below.
                initialized = _RunGit({ L"init", L"--template=" + emptyTemplate.wstring(), L"." });
            }
            fs::remove_all(emptyTemplate, filesystemError);
            if (!initialized)
            {
                return { _ProcessError("initialize", initialized) };
            }
        }
        else
        {
            std::string marker;
            HistoryError readError;
            if (!fs::is_regular_file(ownerMarker, filesystemError) || filesystemError ||
                !readFileBounded(ownerMarker, OwnerMarkerContents.size() + 16, marker, readError) || marker != OwnerMarkerContents)
            {
                return { makeError(HistoryErrorCode::RepositoryNotOwned, "initialize", "The existing Git repository is missing the Windows Terminal ownership marker.") };
            }

            const auto owned = _RunGit({ L"config", L"--local", L"--get", L"terminal.versionHistory" });
            if (owned.Failure != ProcessFailure::None)
            {
                return { _ProcessError("initialize", owned) };
            }
            // Exit code 1 means initialization stopped between `git init` and
            // the first local config write. The ownership marker makes this a
            // safe, recoverable state. An explicit non-true value, however,
            // means the directory is no longer ours to mutate.
            if (owned.ExitCode != 0 && owned.ExitCode != 1)
            {
                return { _ProcessError("initialize", owned) };
            }
            if (owned.ExitCode == 0 && trimAscii(owned.Output) != "true")
            {
                return { makeError(HistoryErrorCode::RepositoryNotOwned, "initialize", "The existing Git repository is not a Windows Terminal version-history repository.") };
            }
        }

        const auto hooksDirectory = _repositoryRoot / L".disabled-hooks";
        fs::create_directory(hooksDirectory, filesystemError);
        if (filesystemError || !fs::is_directory(hooksDirectory, filesystemError) || filesystemError)
        {
            return { makeError(HistoryErrorCode::IoFailure, "initialize", "Unable to establish the disabled hooks directory.", filesystemError) };
        }

        // Reassert the safety-sensitive local settings on each open. This both
        // recovers a partially initialized repo and prevents global Git
        // configuration (hooks, signing, line-ending filters, or auto-gc) from
        // changing snapshot content or creating interactive work.
        const std::array<std::pair<std::wstring_view, std::wstring_view>, 7> settings{
            std::pair{ L"terminal.versionHistory", L"true" },
            std::pair{ L"user.name", L"Windows Terminal Version History" },
            std::pair{ L"user.email", L"version-history@localhost" },
            std::pair{ L"commit.gpgSign", L"false" },
            std::pair{ L"core.autocrlf", L"false" },
            std::pair{ L"core.hooksPath", L".disabled-hooks" },
            std::pair{ L"gc.auto", L"0" },
        };
        for (const auto& [key, value] : settings)
        {
            const auto configured = _RunGit({ L"config", L"--local", std::wstring{ key }, std::wstring{ value } });
            if (!configured)
            {
                return { _ProcessError("initialize", configured) };
            }
        }
        const auto normalizedHead = _RunGit({ L"symbolic-ref", L"HEAD", L"refs/heads/main" });
        if (!normalizedHead)
        {
            return { _ProcessError("initialize", normalizedHead) };
        }
        _initialized = true;
        return {};
    }

    std::vector<LocalVersionHistoryService::SnapshotReference> LocalVersionHistoryService::_SnapshotReferencesUnlocked(HistoryError& error)
    {
        const auto references = _RunGit({
            L"for-each-ref",
            L"--sort=-refname",
            L"--format=%(objectname)%00%(refname)",
            std::wstring{ SnapshotRefPrefix },
        });
        if (!references)
        {
            error = _ProcessError("list", references);
            return {};
        }

        std::vector<SnapshotReference> result;
        size_t position{};
        while (position < references.Output.size())
        {
            const auto end = references.Output.find('\n', position);
            auto line = references.Output.substr(position, end == std::string::npos ? std::string::npos : end - position);
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }
            if (!line.empty())
            {
                const auto separator = line.find('\0');
                if (separator == std::string::npos)
                {
                    error = makeError(HistoryErrorCode::GitCommandFailed, "list", "Git returned malformed snapshot reference data.");
                    return {};
                }
                SnapshotReference reference{ line.substr(0, separator), line.substr(separator + 1) };
                if (auto validation = _ValidateRevision(reference.Revision))
                {
                    error = makeError(HistoryErrorCode::GitCommandFailed, "list", "Git returned an invalid snapshot object ID.");
                    return {};
                }
                if (!reference.RefName.starts_with(narrow(SnapshotRefPrefix)))
                {
                    error = makeError(HistoryErrorCode::GitCommandFailed, "list", "Git returned an unexpected history reference.");
                    return {};
                }
                result.emplace_back(std::move(reference));
            }
            if (end == std::string::npos)
            {
                break;
            }
            position = end + 1;
        }
        return result;
    }

    bool LocalVersionHistoryService::_IsKnownRevisionUnlocked(const std::string_view revision, HistoryError& error)
    {
        if (auto validation = _ValidateRevision(revision))
        {
            error = std::move(validation);
            return false;
        }
        auto references = _SnapshotReferencesUnlocked(error);
        if (error)
        {
            return false;
        }
        const auto found = std::any_of(references.begin(), references.end(), [&](const SnapshotReference& candidate) {
            return candidate.Revision == revision;
        });
        if (!found)
        {
            error = makeError(HistoryErrorCode::RevisionNotFound, "revision", "The requested revision is no longer present in local history.");
        }
        return found;
    }

    SnapshotListResult LocalVersionHistoryService::List(const size_t maximumCount)
    {
        std::scoped_lock processLock{ _mutex };
        SnapshotListResult result;
        if (auto error = _ValidateConfiguration())
        {
            result.Error = std::move(error);
            return result;
        }
        if (maximumCount == 0 || maximumCount > _configuration.MaximumSnapshotsToList)
        {
            result.Error = makeError(HistoryErrorCode::InvalidConfiguration, "list", "The requested history count is outside the configured bound.");
            return result;
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            result.Error = makeError(HistoryErrorCode::IoFailure, "list", "Unable to create the isolated history directory.", filesystemError);
            return result;
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            result.Error = lockError(repositoryLock);
            return result;
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            result.Error = std::move(initialized.Error);
            return result;
        }
        return _ListUnlocked(maximumCount);
    }

    SnapshotListResult LocalVersionHistoryService::_ListUnlocked(const size_t maximumCount)
    {
        SnapshotListResult result;
        HistoryError referenceError;
        auto references = _SnapshotReferencesUnlocked(referenceError);
        if (referenceError)
        {
            result.Error = std::move(referenceError);
            return result;
        }
        if (references.empty())
        {
            return result;
        }
        if (references.size() > maximumCount)
        {
            references.resize(maximumCount);
        }

        const auto notesPresent = _RunGit({ L"show-ref", L"--verify", L"--quiet", L"refs/notes/terminal-settings-labels" });
        if (notesPresent.Failure != ProcessFailure::None || (notesPresent.ExitCode != 0 && notesPresent.ExitCode != 1))
        {
            result.Error = _ProcessError("list", notesPresent);
            return result;
        }

        std::vector<std::wstring> arguments{
            L"show",
            L"--no-patch",
            L"--date=iso-strict",
            L"--format=%H%x1f%aI%x1f%N%x1e",
            notesPresent.ExitCode == 0 ? L"--notes=terminal-settings-labels" : L"--no-notes",
        };
        arguments.reserve(arguments.size() + references.size());
        for (const auto& reference : references)
        {
            arguments.emplace_back(widenAscii(reference.Revision));
        }

        const auto metadata = _RunGit(arguments);
        if (!metadata)
        {
            result.Error = _ProcessError("list", metadata);
            return result;
        }

        std::map<std::string, std::pair<std::string, std::wstring>, std::less<>> details;
        size_t position{};
        while (position < metadata.Output.size())
        {
            const auto end = metadata.Output.find(static_cast<char>(0x1e), position);
            auto record = metadata.Output.substr(position, end == std::string::npos ? std::string::npos : end - position);
            while (!record.empty() && (record.front() == '\r' || record.front() == '\n'))
            {
                record.erase(record.begin());
            }
            if (!record.empty())
            {
                const auto first = record.find(static_cast<char>(0x1f));
                const auto second = first == std::string::npos ? std::string::npos : record.find(static_cast<char>(0x1f), first + 1);
                if (first == std::string::npos || second == std::string::npos)
                {
                    result.Error = makeError(HistoryErrorCode::GitCommandFailed, "list", "Git returned malformed snapshot metadata.");
                    return result;
                }
                auto revision = record.substr(0, first);
                auto timestamp = record.substr(first + 1, second - first - 1);
                auto label = trimAscii(record.substr(second + 1));
                details.insert_or_assign(std::move(revision), std::pair{ std::move(timestamp), widen(label) });
            }
            if (end == std::string::npos)
            {
                break;
            }
            position = end + 1;
        }

        result.Snapshots.reserve(references.size());
        for (const auto& reference : references)
        {
            const auto found = details.find(reference.Revision);
            if (found == details.end())
            {
                result.Error = makeError(HistoryErrorCode::GitCommandFailed, "list", "A snapshot reference points to missing commit metadata.");
                result.Snapshots.clear();
                return result;
            }
            result.Snapshots.push_back(SnapshotRecord{ reference.Revision, found->second.first, found->second.second });
        }
        return result;
    }

    SnapshotResult LocalVersionHistoryService::Snapshot(const fs::path& settingsFile, const std::wstring_view label)
    {
        std::scoped_lock processLock{ _mutex };
        SnapshotResult result;
        if (auto error = _ValidateConfiguration())
        {
            result.Error = std::move(error);
            return result;
        }
        if (auto error = _ValidateSource(settingsFile))
        {
            result.Error = std::move(error);
            return result;
        }
        if (auto error = _ValidateLabel(label))
        {
            result.Error = std::move(error);
            return result;
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            result.Error = makeError(HistoryErrorCode::IoFailure, "snapshot", "Unable to create the isolated history directory.", filesystemError);
            return result;
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            result.Error = lockError(repositoryLock);
            return result;
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            result.Error = std::move(initialized.Error);
            return result;
        }

        std::string contents;
        if (!readFileBounded(normalizePath(settingsFile), _configuration.MaximumSettingsBytes, contents, result.Error))
        {
            result.Error.Operation = "snapshot";
            return result;
        }
        std::optional<fs::path> ignoredBackup;
        if (!atomicWrite(_repositoryRoot / SnapshotPath, contents, false, ignoredBackup, result.Error))
        {
            result.Error.Operation = "snapshot";
            return result;
        }

        // Rebuild the private index from a known empty state so an externally
        // staged path can never hitch a ride in a settings snapshot.
        const auto emptiedIndex = _RunGit({ L"read-tree", L"--empty" });
        if (!emptiedIndex)
        {
            result.Error = _ProcessError("snapshot", emptiedIndex);
            return result;
        }
        const auto added = _RunGit({ L"add", L"--", std::wstring{ SnapshotPath } });
        if (!added)
        {
            result.Error = _ProcessError("snapshot", added);
            return result;
        }

        HistoryError referenceError;
        const auto references = _SnapshotReferencesUnlocked(referenceError);
        if (referenceError)
        {
            result.Error = std::move(referenceError);
            return result;
        }
        const auto currentRevision = references.empty() ? std::string{} : references.front().Revision;
        if (!currentRevision.empty())
        {
            const auto changed = _RunGit({ L"diff", L"--cached", L"--quiet", widenAscii(currentRevision), L"--", std::wstring{ SnapshotPath } });
            if (changed.Failure != ProcessFailure::None || (changed.ExitCode != 0 && changed.ExitCode != 1))
            {
                result.Error = _ProcessError("snapshot", changed);
                return result;
            }
            if (changed.ExitCode == 0)
            {
                result.Revision = currentRevision;
                result.Created = false;
                if (!label.empty())
                {
                    if (auto labeled = _SetLabelUnlocked(currentRevision, label); !labeled)
                    {
                        result.Error = std::move(labeled.Error);
                    }
                }
                return result;
            }
        }

        const auto tree = _RunGit({ L"write-tree" });
        if (!tree)
        {
            result.Error = _ProcessError("snapshot", tree);
            return result;
        }
        const auto treeId = trimAscii(tree.Output);
        if (auto validation = _ValidateRevision(treeId))
        {
            result.Error = makeError(HistoryErrorCode::GitCommandFailed, "snapshot", "Git returned an invalid tree object ID.");
            return result;
        }

        const auto committed = _RunGit({ L"commit-tree", widenAscii(treeId), L"-m", L"Settings snapshot" });
        if (!committed)
        {
            result.Error = _ProcessError("snapshot", committed);
            return result;
        }
        const auto revision = trimAscii(committed.Output);
        if (auto validation = _ValidateRevision(revision))
        {
            result.Error = makeError(HistoryErrorCode::GitCommandFailed, "snapshot", "Git returned an invalid snapshot object ID.");
            return result;
        }

        if (!label.empty())
        {
            const auto noted = _RunGit({ L"notes", L"--ref=terminal-settings-labels", L"add", L"-f", L"-m", std::wstring{ label }, widenAscii(revision) });
            if (!noted)
            {
                result.Error = _ProcessError("label", noted);
                return result;
            }
        }

        const auto refName = std::wstring{ SnapshotRefPrefix } + makeUniqueSuffix();
        const auto updatedSnapshotRef = _RunGit({ L"update-ref", refName, widenAscii(revision) });
        if (!updatedSnapshotRef)
        {
            if (!label.empty())
            {
                static_cast<void>(_RunGit({ L"notes", L"--ref=terminal-settings-labels", L"remove", L"--ignore-missing", widenAscii(revision) }));
            }
            result.Error = _ProcessError("snapshot", updatedSnapshotRef);
            return result;
        }

        std::vector<std::wstring> updateMain{ L"update-ref", L"refs/heads/main", widenAscii(revision) };
        if (!currentRevision.empty())
        {
            updateMain.emplace_back(widenAscii(currentRevision));
        }
        const auto updatedMain = _RunGit(updateMain);
        if (!updatedMain)
        {
            static_cast<void>(_RunGit({ L"update-ref", L"-d", refName, widenAscii(revision) }));
            if (!label.empty())
            {
                static_cast<void>(_RunGit({ L"notes", L"--ref=terminal-settings-labels", L"remove", L"--ignore-missing", widenAscii(revision) }));
            }
            result.Error = _ProcessError("snapshot", updatedMain);
            return result;
        }

        result.Revision = revision;
        result.Created = true;
        auto pruned = _PruneUnlocked(_configuration.Retention);
        if (!pruned)
        {
            result.MaintenanceWarning = std::move(pruned.Error);
        }
        return result;
    }

    HistoryOperationResult LocalVersionHistoryService::SetLabel(const std::string_view revision, const std::wstring_view label)
    {
        std::scoped_lock processLock{ _mutex };
        if (auto error = _ValidateConfiguration())
        {
            return { std::move(error) };
        }
        if (auto error = _ValidateRevision(revision))
        {
            return { std::move(error) };
        }
        if (auto error = _ValidateLabel(label))
        {
            return { std::move(error) };
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            return { makeError(HistoryErrorCode::IoFailure, "label", "Unable to create the isolated history directory.", filesystemError) };
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            return { lockError(repositoryLock) };
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            return initialized;
        }
        return _SetLabelUnlocked(revision, label);
    }

    HistoryOperationResult LocalVersionHistoryService::_SetLabelUnlocked(const std::string_view revision, const std::wstring_view label)
    {
        HistoryError revisionError;
        if (!_IsKnownRevisionUnlocked(revision, revisionError))
        {
            return { std::move(revisionError) };
        }

        ProcessResult labeled;
        if (label.empty())
        {
            const auto notesPresent = _RunGit({ L"show-ref", L"--verify", L"--quiet", L"refs/notes/terminal-settings-labels" });
            if (notesPresent.Failure != ProcessFailure::None || (notesPresent.ExitCode != 0 && notesPresent.ExitCode != 1))
            {
                return { _ProcessError("label", notesPresent) };
            }
            if (notesPresent.ExitCode == 1)
            {
                return {};
            }
            labeled = _RunGit({ L"notes", L"--ref=terminal-settings-labels", L"remove", L"--ignore-missing", widenAscii(revision) });
        }
        else
        {
            labeled = _RunGit({ L"notes", L"--ref=terminal-settings-labels", L"add", L"-f", L"-m", std::wstring{ label }, widenAscii(revision) });
        }
        if (!labeled)
        {
            return { _ProcessError("label", labeled) };
        }
        return {};
    }

    DiffResult LocalVersionHistoryService::Diff(const std::string_view olderRevision, const std::string_view newerRevision)
    {
        std::scoped_lock processLock{ _mutex };
        DiffResult result;
        if (auto error = _ValidateConfiguration())
        {
            result.Error = std::move(error);
            return result;
        }
        if (auto error = _ValidateRevision(olderRevision))
        {
            result.Error = std::move(error);
            return result;
        }
        if (auto error = _ValidateRevision(newerRevision))
        {
            result.Error = std::move(error);
            return result;
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            result.Error = makeError(HistoryErrorCode::IoFailure, "diff", "Unable to create the isolated history directory.", filesystemError);
            return result;
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            result.Error = lockError(repositoryLock);
            return result;
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            result.Error = std::move(initialized.Error);
            return result;
        }
        HistoryError revisionError;
        if (!_IsKnownRevisionUnlocked(olderRevision, revisionError) || !_IsKnownRevisionUnlocked(newerRevision, revisionError))
        {
            result.Error = std::move(revisionError);
            return result;
        }

        const auto diff = _RunGit({
            L"diff",
            L"--no-ext-diff",
            L"--no-textconv",
            L"--no-color",
            L"--unified=3",
            widenAscii(olderRevision),
            widenAscii(newerRevision),
            L"--",
            std::wstring{ SnapshotPath },
        });
        if (!diff)
        {
            result.Error = _ProcessError("diff", diff);
            return result;
        }
        result.UnifiedDiff = diff.Output;
        return result;
    }

    FileResult LocalVersionHistoryService::Restore(const std::string_view revision, const fs::path& settingsFile)
    {
        std::scoped_lock processLock{ _mutex };
        FileResult result;
        if (auto error = _ValidateConfiguration())
        {
            result.Error = std::move(error);
            return result;
        }
        if (auto error = _ValidateRevision(revision))
        {
            result.Error = std::move(error);
            return result;
        }
        const auto normalizedDestination = normalizePath(settingsFile);
        if (normalizedDestination.empty() || !isWithin(normalizedDestination, _appDataDirectory) || isWithin(normalizedDestination, _repositoryRoot))
        {
            result.Error = makeError(HistoryErrorCode::DestinationInvalid, "restore", "A restore destination must be owned by the configured app data directory.");
            return result;
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            result.Error = makeError(HistoryErrorCode::IoFailure, "restore", "Unable to create the isolated history directory.", filesystemError);
            return result;
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            result.Error = lockError(repositoryLock);
            return result;
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            result.Error = std::move(initialized.Error);
            return result;
        }
        HistoryError revisionError;
        if (!_IsKnownRevisionUnlocked(revision, revisionError))
        {
            result.Error = std::move(revisionError);
            return result;
        }

        const auto shown = _RunGit({ L"show", widenAscii(std::string{ revision } + ":settings.json") });
        if (!shown)
        {
            result.Error = _ProcessError("restore", shown);
            return result;
        }
        if (shown.Output.size() > _configuration.MaximumSettingsBytes)
        {
            result.Error = makeError(HistoryErrorCode::SettingsFileTooLarge, "restore", "The stored settings snapshot exceeds the configured size limit.");
            return result;
        }
        if (!atomicWrite(normalizedDestination, shown.Output, true, result.BackupPath, result.Error))
        {
            result.Error.Operation = "restore";
            return result;
        }
        result.Destination = normalizedDestination;
        return result;
    }

    FileResult LocalVersionHistoryService::Export(const std::string_view revision, const fs::path& destination)
    {
        std::scoped_lock processLock{ _mutex };
        FileResult result;
        if (auto error = _ValidateConfiguration())
        {
            result.Error = std::move(error);
            return result;
        }
        if (auto error = _ValidateRevision(revision))
        {
            result.Error = std::move(error);
            return result;
        }
        const auto normalizedDestination = normalizePath(destination);
        if (normalizedDestination.empty() || isWithin(normalizedDestination, _repositoryRoot))
        {
            result.Error = makeError(HistoryErrorCode::DestinationInvalid, "export", "A snapshot cannot be exported into its private repository.");
            return result;
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            result.Error = makeError(HistoryErrorCode::IoFailure, "export", "Unable to create the isolated history directory.", filesystemError);
            return result;
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            result.Error = lockError(repositoryLock);
            return result;
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            result.Error = std::move(initialized.Error);
            return result;
        }
        HistoryError revisionError;
        if (!_IsKnownRevisionUnlocked(revision, revisionError))
        {
            result.Error = std::move(revisionError);
            return result;
        }

        const auto shown = _RunGit({ L"show", widenAscii(std::string{ revision } + ":settings.json") });
        if (!shown)
        {
            result.Error = _ProcessError("export", shown);
            return result;
        }
        if (shown.Output.size() > _configuration.MaximumSettingsBytes)
        {
            result.Error = makeError(HistoryErrorCode::SettingsFileTooLarge, "export", "The stored settings snapshot exceeds the configured size limit.");
            return result;
        }
        if (!atomicWrite(normalizedDestination, shown.Output, true, result.BackupPath, result.Error))
        {
            result.Error.Operation = "export";
            return result;
        }
        result.Destination = normalizedDestination;
        return result;
    }

    PruneResult LocalVersionHistoryService::Prune(const size_t retention)
    {
        std::scoped_lock processLock{ _mutex };
        PruneResult result;
        if (auto error = _ValidateConfiguration())
        {
            result.Error = std::move(error);
            return result;
        }
        if (retention == 0 || retention > _configuration.MaximumSnapshotsToList)
        {
            result.Error = makeError(HistoryErrorCode::InvalidConfiguration, "prune", "Retention must keep at least one snapshot and stay within the configured bound.");
            return result;
        }

        std::error_code filesystemError;
        fs::create_directories(_repositoryRoot, filesystemError);
        if (filesystemError)
        {
            result.Error = makeError(HistoryErrorCode::IoFailure, "prune", "Unable to create the isolated history directory.", filesystemError);
            return result;
        }
        RepositoryFileLock repositoryLock{ _repositoryRoot / LockFileName, _configuration.LockTimeout };
        if (!repositoryLock)
        {
            result.Error = lockError(repositoryLock);
            return result;
        }
        if (auto initialized = _InitializeUnlocked(); !initialized)
        {
            result.Error = std::move(initialized.Error);
            return result;
        }
        return _PruneUnlocked(retention);
    }

    PruneResult LocalVersionHistoryService::_PruneUnlocked(const size_t retention)
    {
        PruneResult result;
        HistoryError referenceError;
        const auto references = _SnapshotReferencesUnlocked(referenceError);
        if (referenceError)
        {
            result.Error = std::move(referenceError);
            return result;
        }
        if (references.size() <= retention)
        {
            return result;
        }

        const auto notesPresent = _RunGit({ L"show-ref", L"--verify", L"--quiet", L"refs/notes/terminal-settings-labels" });
        if (notesPresent.Failure != ProcessFailure::None || (notesPresent.ExitCode != 0 && notesPresent.ExitCode != 1))
        {
            result.Error = _ProcessError("prune", notesPresent);
            return result;
        }

        for (size_t index = retention; index < references.size(); ++index)
        {
            const auto& reference = references[index];
            if (notesPresent.ExitCode == 0)
            {
                const auto removedNote = _RunGit({ L"notes", L"--ref=terminal-settings-labels", L"remove", L"--ignore-missing", widenAscii(reference.Revision) });
                if (!removedNote)
                {
                    result.Error = _ProcessError("prune", removedNote);
                    return result;
                }
            }
            const auto removedRef = _RunGit({ L"update-ref", L"-d", widenAscii(reference.RefName), widenAscii(reference.Revision) });
            if (!removedRef)
            {
                result.Error = _ProcessError("prune", removedRef);
                return result;
            }
            ++result.Removed;
        }

        const auto expired = _RunGit({ L"reflog", L"expire", L"--expire=now", L"--all" }, _configuration.MaintenanceTimeout);
        if (!expired)
        {
            result.Error = _ProcessError("prune", expired);
            return result;
        }
        const auto collected = _RunGit({ L"gc", L"--prune=now", L"--quiet" }, _configuration.MaintenanceTimeout);
        if (!collected)
        {
            result.Error = _ProcessError("prune", collected);
            return result;
        }
        return result;
    }
}
