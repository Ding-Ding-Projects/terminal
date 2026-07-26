// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#pragma once

#include "HighlightedTextControl.h"
#include "FilteredCommand.g.h"
#include "fzf/fzf.h"

#include <functional>

// fwdecl unittest classes
namespace TerminalAppLocalTests
{
    class FilteredCommandTests;
};

namespace winrt::TerminalApp::implementation
{
    struct FilteredCommand : FilteredCommandT<FilteredCommand>
    {
        enum class RegexFilterResult
        {
            Match,
            NoMatch,
            Invalid,
            SafetyLimit,
            BudgetExceeded,
        };

        FilteredCommand() = default;
        FilteredCommand(const winrt::TerminalApp::IPaletteItem& item);

        void UpdateFilter(std::shared_ptr<fzf::matcher::Pattern> pattern);
        void UpdateRegexFilter(std::vector<winrt::TerminalApp::HighlightedRun> nameHighlights,
                               std::vector<winrt::TerminalApp::HighlightedRun> subtitleHighlights,
                               int32_t weight);
        void SetItemChangedCallback(std::function<void()> callback);
        static RegexFilterResult EvaluateRegexFilter(const winrt::Microsoft::Terminal::Control::RegexSearchBuilder& builder,
                                                     const winrt::TerminalApp::FilteredCommand& command,
                                                     std::chrono::steady_clock::time_point deadline);

        static int Compare(const winrt::TerminalApp::FilteredCommand& first, const winrt::TerminalApp::FilteredCommand& second);

        bool HasSubtitle();

        til::property_changed_event PropertyChanged;
        WINRT_OBSERVABLE_PROPERTY(winrt::TerminalApp::IPaletteItem, Item, PropertyChanged.raise, nullptr);
        WINRT_OBSERVABLE_PROPERTY(winrt::Windows::Foundation::Collections::IVector<winrt::TerminalApp::HighlightedRun>, NameHighlights, PropertyChanged.raise);
        WINRT_OBSERVABLE_PROPERTY(winrt::Windows::Foundation::Collections::IVector<winrt::TerminalApp::HighlightedRun>, SubtitleHighlights, PropertyChanged.raise);
        WINRT_OBSERVABLE_PROPERTY(int, Weight, PropertyChanged.raise);

    private:
        std::shared_ptr<fzf::matcher::Pattern> _pattern;
        std::function<void()> _itemChangedCallback;
        void _update();
        Windows::UI::Xaml::Data::INotifyPropertyChanged::PropertyChanged_revoker _itemChangedRevoker;

        friend class TerminalAppLocalTests::FilteredCommandTests;
    };
}

namespace winrt::TerminalApp::factory_implementation
{
    BASIC_FACTORY(FilteredCommand);
}
