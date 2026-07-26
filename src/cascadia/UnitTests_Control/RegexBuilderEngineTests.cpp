// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"
#include "../TerminalControl/RegexBuilderEngine.h"

using namespace Microsoft::Terminal::Control;
using namespace WEX::TestExecution;

namespace ControlUnitTests
{
    class RegexBuilderEngineTests
    {
        BEGIN_TEST_CLASS(RegexBuilderEngineTests)
            TEST_CLASS_PROPERTY(L"TestTimeout", L"0:0:10")
        END_TEST_CLASS()

        TEST_METHOD(MatchesAndCapturesUseUtf16Ranges);
        TEST_METHOD(SupportsBuilderFlags);
        TEST_METHOD(ReportsSyntaxAndInputLimitErrors);
        TEST_METHOD(CapsReportedMatchesAndCaptures);
        TEST_METHOD(HandlesZeroWidthAndAdversarialPatterns);
    };

    void RegexBuilderEngineTests::MatchesAndCapturesUseUtf16Ranges()
    {
        const auto captures = RegexBuilderEngine::Evaluate(L"(a)(b)?(c)", L"ac abc");
        VERIFY_IS_TRUE(captures.Succeeded());
        VERIFY_ARE_EQUAL(static_cast<size_t>(3), captures.CaptureGroupCount);
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), captures.Matches.size());

        const auto& first = captures.Matches.at(0);
        VERIFY_ARE_EQUAL(static_cast<size_t>(0), first.Range.Start);
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), first.Range.Length);
        VERIFY_ARE_EQUAL(static_cast<size_t>(3), first.Captures.size());
        VERIFY_IS_TRUE(first.Captures.at(0).Matched);
        VERIFY_IS_FALSE(first.Captures.at(1).Matched);
        VERIFY_IS_TRUE(first.Captures.at(2).Matched);
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), first.Captures.at(2).Range.Start);

        const auto unicode = RegexBuilderEngine::Evaluate(L".", L"\xD83D\xDE00"
                                                                L"a");
        VERIFY_IS_TRUE(unicode.Succeeded());
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), unicode.Matches.size());
        VERIFY_ARE_EQUAL(static_cast<size_t>(0), unicode.Matches.at(0).Range.Start);
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), unicode.Matches.at(0).Range.Length);
        VERIFY_ARE_EQUAL(static_cast<size_t>(2), unicode.Matches.at(1).Range.Start);
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), unicode.Matches.at(1).Range.Length);
    }

    void RegexBuilderEngineTests::SupportsBuilderFlags()
    {
        RegexBuilderFlags flags;
        flags.CaseInsensitive = true;
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), RegexBuilderEngine::Evaluate(L"abc", L"ABC", flags).Matches.size());

        flags = {};
        flags.Multiline = true;
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), RegexBuilderEngine::Evaluate(L"^beta$", L"alpha\nbeta\nomega", flags).Matches.size());

        flags = {};
        flags.DotAll = true;
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), RegexBuilderEngine::Evaluate(L"a.b", L"a\nb", flags).Matches.size());

        flags = {};
        flags.Comments = true;
        VERIFY_ARE_EQUAL(static_cast<size_t>(1), RegexBuilderEngine::Evaluate(L"a # ignored\n b", L"ab", flags).Matches.size());
    }

    void RegexBuilderEngineTests::ReportsSyntaxAndInputLimitErrors()
    {
        const auto invalid = RegexBuilderEngine::Evaluate(L"(", L"sample");
        VERIFY_IS_TRUE(invalid.Status == RegexEvaluationStatus::SyntaxError);
        VERIFY_ARE_NOT_EQUAL(0, invalid.IcuErrorCode);
        VERIFY_IS_FALSE(invalid.IcuErrorName.empty());

        const std::wstring oversizedPattern(RegexBuilderEngine::MaxPatternCodeUnits + 1, L'a');
        const auto patternResult = RegexBuilderEngine::Evaluate(oversizedPattern, L"");
        VERIFY_IS_TRUE(patternResult.Status == RegexEvaluationStatus::PatternTooLong);

        const std::wstring oversizedSample(RegexBuilderEngine::MaxSampleCodeUnits + 1, L'a');
        const auto sampleResult = RegexBuilderEngine::Evaluate(L"a", oversizedSample);
        VERIFY_IS_TRUE(sampleResult.Status == RegexEvaluationStatus::SampleTooLong);
    }

    void RegexBuilderEngineTests::CapsReportedMatchesAndCaptures()
    {
        const std::wstring manyMatches(RegexBuilderEngine::MaxReportedMatches + 5, L'a');
        const auto matchResult = RegexBuilderEngine::Evaluate(L"a", manyMatches);
        VERIFY_IS_TRUE(matchResult.Succeeded());
        VERIFY_ARE_EQUAL(RegexBuilderEngine::MaxReportedMatches, matchResult.Matches.size());
        VERIFY_IS_TRUE(matchResult.MatchesTruncated);

        std::wstring capturePattern;
        std::wstring captureSample;
        for (size_t i = 0; i < RegexBuilderEngine::MaxReportedCapturesPerMatch + 5; ++i)
        {
            capturePattern.append(L"(a)");
            captureSample.push_back(L'a');
        }

        const auto captureResult = RegexBuilderEngine::Evaluate(capturePattern, captureSample);
        VERIFY_IS_TRUE(captureResult.Succeeded());
        VERIFY_IS_TRUE(captureResult.CapturesTruncated);
        VERIFY_ARE_EQUAL(RegexBuilderEngine::MaxReportedCapturesPerMatch, captureResult.Matches.at(0).Captures.size());
        VERIFY_ARE_EQUAL(RegexBuilderEngine::MaxReportedCapturesPerMatch + 5, captureResult.CaptureGroupCount);
    }

    void RegexBuilderEngineTests::HandlesZeroWidthAndAdversarialPatterns()
    {
        const auto zeroWidth = RegexBuilderEngine::Evaluate(L"(?=a)", L"aaa");
        VERIFY_IS_TRUE(zeroWidth.Succeeded());
        VERIFY_ARE_EQUAL(static_cast<size_t>(3), zeroWidth.Matches.size());
        for (size_t i = 0; i < zeroWidth.Matches.size(); ++i)
        {
            VERIFY_ARE_EQUAL(i, zeroWidth.Matches.at(i).Range.Start);
            VERIFY_ARE_EQUAL(static_cast<size_t>(0), zeroWidth.Matches.at(i).Range.Length);
        }

        VERIFY_IS_TRUE(RegexBuilderEngine::IcuTimeLimit < 4096);
        VERIFY_IS_TRUE(RegexBuilderEngine::IcuStackLimit < 4 * 1024 * 1024);

        std::wstring adversarial(RegexBuilderEngine::MaxSampleCodeUnits - 1, L'a');
        adversarial.push_back(L'!');
        const auto bounded = RegexBuilderEngine::Evaluate(L"^(a+)+$", adversarial);
        VERIFY_IS_TRUE(bounded.Status == RegexEvaluationStatus::RuntimeError);
        VERIFY_ARE_NOT_EQUAL(0, bounded.IcuErrorCode);
    }
}
