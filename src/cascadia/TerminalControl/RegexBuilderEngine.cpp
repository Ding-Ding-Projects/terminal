// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "RegexBuilderEngine.h"

#include <til/regex.h>

namespace Microsoft::Terminal::Control
{
    namespace
    {
        void _setIcuError(RegexEvaluationResult& result, const RegexEvaluationStatus phase, const UErrorCode error)
        {
            result.Status = phase;
            result.IcuErrorCode = static_cast<int32_t>(error);
            result.IcuErrorName = u_errorName(error);
        }

        uint32_t _toIcuFlags(const RegexBuilderFlags& flags) noexcept
        {
            uint32_t result{ 0 };
            WI_SetFlagIf(result, UREGEX_CASE_INSENSITIVE, flags.CaseInsensitive);
            WI_SetFlagIf(result, UREGEX_MULTILINE, flags.Multiline);
            WI_SetFlagIf(result, UREGEX_DOTALL, flags.DotAll);
            WI_SetFlagIf(result, UREGEX_COMMENTS, flags.Comments);
            return result;
        }
    }

    RegexEvaluationResult RegexBuilderEngine::Evaluate(const std::wstring_view pattern,
                                                       const std::wstring_view sample,
                                                       const RegexBuilderFlags& flags)
    {
        RegexEvaluationResult result;

        if (pattern.size() > MaxPatternCodeUnits)
        {
            result.Status = RegexEvaluationStatus::PatternTooLong;
            return result;
        }
        if (sample.size() > MaxSampleCodeUnits)
        {
            result.Status = RegexEvaluationStatus::SampleTooLong;
            return result;
        }

        UErrorCode status{ U_ZERO_ERROR };
        const auto regex = til::ICU::CreateRegex(pattern, _toIcuFlags(flags), &status);
        if (U_FAILURE(status) || !regex)
        {
            if (U_SUCCESS(status))
            {
                status = U_INTERNAL_PROGRAM_ERROR;
            }
            _setIcuError(result, RegexEvaluationStatus::SyntaxError, status);
            return result;
        }

        uregex_setTimeLimit(regex.get(), IcuTimeLimit, &status);
        uregex_setStackLimit(regex.get(), IcuStackLimit, &status);
        if (U_FAILURE(status))
        {
            _setIcuError(result, RegexEvaluationStatus::RuntimeError, status);
            return result;
        }

        static_assert(sizeof(wchar_t) == sizeof(UChar));
        static constexpr wchar_t emptyText[]{ L"" };
        const auto* const sampleData = sample.empty() ? emptyText : sample.data();
#pragma warning(suppress : 26490) // The Windows wchar_t representation is UTF-16, as is UChar.
        uregex_setText(regex.get(), reinterpret_cast<const UChar*>(sampleData), static_cast<int32_t>(sample.size()), &status);
        if (U_FAILURE(status))
        {
            _setIcuError(result, RegexEvaluationStatus::RuntimeError, status);
            return result;
        }

        const auto captureGroupCount = uregex_groupCount(regex.get(), &status);
        if (U_FAILURE(status))
        {
            _setIcuError(result, RegexEvaluationStatus::RuntimeError, status);
            return result;
        }

        result.CaptureGroupCount = static_cast<size_t>(captureGroupCount);
        result.CapturesTruncated = result.CaptureGroupCount > MaxReportedCapturesPerMatch;
        result.Matches.reserve(MaxReportedMatches);

        auto found = uregex_find(regex.get(), -1, &status) != 0;
        while (U_SUCCESS(status) && found && result.Matches.size() < MaxReportedMatches)
        {
            RegexMatch match;
            const auto matchStart = uregex_start(regex.get(), 0, &status);
            const auto matchEnd = uregex_end(regex.get(), 0, &status);
            if (U_FAILURE(status))
            {
                break;
            }

            match.Range = {
                static_cast<size_t>(matchStart),
                static_cast<size_t>(matchEnd - matchStart),
            };

            const auto capturesToReport = std::min(result.CaptureGroupCount, MaxReportedCapturesPerMatch);
            match.Captures.reserve(capturesToReport);
            for (size_t group = 1; group <= capturesToReport; ++group)
            {
                const auto captureStart = uregex_start(regex.get(), static_cast<int32_t>(group), &status);
                const auto captureEnd = uregex_end(regex.get(), static_cast<int32_t>(group), &status);
                if (U_FAILURE(status))
                {
                    break;
                }

                RegexCapture capture;
                capture.Group = static_cast<uint32_t>(group);
                capture.Matched = captureStart >= 0;
                if (capture.Matched)
                {
                    capture.Range = {
                        static_cast<size_t>(captureStart),
                        static_cast<size_t>(captureEnd - captureStart),
                    };
                }
                match.Captures.emplace_back(capture);
            }

            if (U_FAILURE(status))
            {
                break;
            }

            result.Matches.emplace_back(std::move(match));

            // ICU advances by one code point after an empty match. The hard match cap
            // below remains a second termination guard for zero-width expressions.
            found = uregex_findNext(regex.get(), &status) != 0;
        }

        if (U_FAILURE(status))
        {
            _setIcuError(result, RegexEvaluationStatus::RuntimeError, status);
            return result;
        }

        result.MatchesTruncated = found;
        return result;
    }
}
