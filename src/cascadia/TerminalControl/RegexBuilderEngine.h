// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Microsoft::Terminal::Control
{
    enum class RegexEvaluationStatus
    {
        Success,
        PatternTooLong,
        SampleTooLong,
        SyntaxError,
        RuntimeError,
    };

    struct RegexBuilderFlags
    {
        bool CaseInsensitive{ false };
        bool Multiline{ false };
        bool DotAll{ false };
        bool Comments{ false };
    };

    // All offsets and lengths are measured in UTF-16 code units. Ranges are half-open.
    struct RegexRange
    {
        size_t Start{ 0 };
        size_t Length{ 0 };

        constexpr size_t End() const noexcept
        {
            return Start + Length;
        }
    };

    struct RegexCapture
    {
        uint32_t Group{ 0 };
        bool Matched{ false };
        RegexRange Range;
    };

    struct RegexMatch
    {
        RegexRange Range;
        std::vector<RegexCapture> Captures;
    };

    struct RegexEvaluationResult
    {
        RegexEvaluationStatus Status{ RegexEvaluationStatus::Success };
        int32_t IcuErrorCode{ 0 };
        std::string IcuErrorName;
        size_t CaptureGroupCount{ 0 };
        bool MatchesTruncated{ false };
        bool CapturesTruncated{ false };
        std::vector<RegexMatch> Matches;

        constexpr bool Succeeded() const noexcept
        {
            return Status == RegexEvaluationStatus::Success;
        }
    };

    // Evaluates patterns with the same ICU regex dialect used by terminal search.
    // The fixed limits are intentionally not caller-adjustable so that future UI callers
    // cannot accidentally turn this preview helper into an unbounded regex evaluator.
    class RegexBuilderEngine final
    {
    public:
        static constexpr size_t MaxPatternCodeUnits{ 4096 };
        static constexpr size_t MaxSampleCodeUnits{ 65536 };
        static constexpr size_t MaxReportedMatches{ 256 };
        static constexpr size_t MaxReportedCapturesPerMatch{ 32 };

        // til::ICU::CreateRegex defaults to 4096 time units and a 4 MiB stack.
        // Builder previews are interactive and use deliberately stricter limits.
        static constexpr int32_t IcuTimeLimit{ 32 };
        static constexpr int32_t IcuStackLimit{ 256 * 1024 };

        [[nodiscard]] static RegexEvaluationResult Evaluate(std::wstring_view pattern,
                                                            std::wstring_view sample,
                                                            const RegexBuilderFlags& flags = {});
    };
}
