// Copyright (c) Microsoft Corporation
// Licensed under the MIT license.

#include "pch.h"
#include "SearchBoxControl.h"
#include "SearchBoxControl.g.cpp"
#include "RegexBuilderEngine.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Data.Json.h>

using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Core;

namespace winrt::Microsoft::Terminal::Control::implementation
{
    // Constructor
    SearchBoxControl::SearchBoxControl()
    {
        InitializeComponent();

        _initialLoadedRevoker = Loaded(winrt::auto_revoke, [weakThis{ get_weak() }](auto&&, auto&&) {
            if (auto searchbox{ weakThis.get() })
            {
                searchbox->_Initialize();
                searchbox->_initialLoadedRevoker.revoke();
            }
        });
        this->CharacterReceived({ this, &SearchBoxControl::_CharacterHandler });
        this->KeyDown({ this, &SearchBoxControl::_KeyDownHandler });

        _focusableElements.insert(TextBox());
        _focusableElements.insert(CloseButton());
        _focusableElements.insert(CaseSensitivityButton());
        _focusableElements.insert(RegexButton());
        _focusableElements.insert(RegexBuilderButton());
        _focusableElements.insert(GoForwardButton());
        _focusableElements.insert(GoBackwardButton());

        RegexBuilderMatches().ItemsSource(_regexBuilderResults);

        StatusBox().Width(_GetStatusMaxWidth());
    }

    winrt::Windows::Foundation::Rect SearchBoxControl::ContentClipRect() const noexcept
    {
        return _contentClipRect;
    }

    void SearchBoxControl::_ContentClipRect(const winrt::Windows::Foundation::Rect& rect)
    {
        if (rect != _contentClipRect)
        {
            _contentClipRect = rect;
            PropertyChanged.raise(*this, Windows::UI::Xaml::Data::PropertyChangedEventArgs{ L"ContentClipRect" });
        }
    }

    double SearchBoxControl::OpenAnimationStartPoint() const noexcept
    {
        return _openAnimationStartPoint;
    }

    void SearchBoxControl::_OpenAnimationStartPoint(double y)
    {
        if (y != _openAnimationStartPoint)
        {
            _openAnimationStartPoint = y;
            PropertyChanged.raise(*this, Windows::UI::Xaml::Data::PropertyChangedEventArgs{ L"OpenAnimationStartPoint" });
        }
    }

    void SearchBoxControl::_UpdateSizeDependents()
    {
        const winrt::Windows::Foundation::Size infiniteSize{ std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() };
        Measure(infiniteSize);
        const auto desiredSize = DesiredSize();
        _OpenAnimationStartPoint(-desiredSize.Height);
        _ContentClipRect({ 0, 0, desiredSize.Width, desiredSize.Height });
    }

    void SearchBoxControl::_PlayOpenAnimation()
    {
        if (CloseAnimation().GetCurrentState() == Media::Animation::ClockState::Active)
        {
            CloseAnimation().Stop();
        }

        if (OpenAnimation().GetCurrentState() != Media::Animation::ClockState::Active)
        {
            OpenAnimation().Begin();
        }
    }

    void SearchBoxControl::_PlayCloseAnimation()
    {
        if (OpenAnimation().GetCurrentState() == Media::Animation::ClockState::Active)
        {
            OpenAnimation().Stop();
        }

        if (CloseAnimation().GetCurrentState() != Media::Animation::ClockState::Active)
        {
            CloseAnimation().Begin();
        }
    }

    // Method Description:
    // - Sets the search box control to its initial state and calls the initialized callback if it's set.
    void SearchBoxControl::_Initialize()
    {
        _UpdateSizeDependents();

        // Search box is in Visible visibility state by default. This is to make
        // sure DesiredSize() returns the correct size for the search box.
        // (DesiredSize() seems to report a size of 0,0 until the control is
        // visible for the first time, i.e not in Collapsed state).
        // Here, we set the search box to "Closed" state (and hence Collapsed
        // visibility) after we've updated the size-dependent properties.
        VisualStateManager::GoToState(*this, L"Closed", false);

        CloseAnimation().Completed([weakThis{ get_weak() }](auto&&, auto&&) {
            if (auto searchbox{ weakThis.get() })
            {
                searchbox->CloseAnimation().Stop();
                VisualStateManager::GoToState(*searchbox, L"Closed", false);
            }
        });

        _initialized = true;
        if (_initializedCallback)
        {
            _initializedCallback();
            _initializedCallback = nullptr;
        }
    }

    bool SearchBoxControl::_AnimationEnabled()
    {
        const auto uiSettings = winrt::Windows::UI::ViewManagement::UISettings{};
        const auto isOsAnimationEnabled = uiSettings.AnimationsEnabled();
        const auto isAppAnimationEnabled = Media::Animation::Timeline::AllowDependentAnimations();
        return isOsAnimationEnabled && isAppAnimationEnabled;
    }

    // Method Description:
    // - Opens the search box taking a callback to be executed when it's opened.
    void SearchBoxControl::Open(std::function<void()> callback)
    {
        // defer opening the search box until we have initialized our size-dependent
        // properties so we don't animate to wrong values.
        if (!_initialized)
        {
            _initializedCallback = [this, callback]() { Open(callback); };
        }
        else
        {
            // don't run animation if we're already open.
            // Note: We can't apply this check at the beginning of the function because the
            // search box remains in Visible state (though not really *visible*) during the
            // first load. So, we only need to apply this check here (after checking that
            // we're done initializing).
            if (IsOpen())
            {
                callback();
                return;
            }

            // Stop ongoing close animation if any
            if (CloseAnimation().GetCurrentState() == Media::Animation::ClockState::Active)
            {
                CloseAnimation().Stop();
            }

            VisualStateManager::GoToState(*this, L"Opened", false);

            // Call the callback only after we're in Opened state. Setting focus
            // (through the callback) to a collapsed search box will not work.
            callback();

            // Don't animate if animation is disabled
            if (_AnimationEnabled())
            {
                _PlayOpenAnimation();
            }
        }
    }

    // Method Description:
    // - Closes the search box.
    void SearchBoxControl::Close()
    {
        // Nothing to do if we're already closed
        if (Visibility() == Visibility::Collapsed)
        {
            return;
        }

        if (_AnimationEnabled())
        {
            // close animation will set the state to "Closed" in its Completed handler.
            _PlayCloseAnimation();
        }
        else
        {
            VisualStateManager::GoToState(*this, L"Closed", false);
        }
    }

    bool SearchBoxControl::IsOpen()
    {
        return Visibility() == Visibility::Visible && CloseAnimation().GetCurrentState() != Media::Animation::ClockState::Active;
    }

    winrt::hstring SearchBoxControl::Text()
    {
        return TextBox().Text();
    }

    // Method Description:
    // - Check if the current search direction is forward
    // Arguments:
    // - <none>
    // Return Value:
    // - bool: the current search direction, determined by the
    //         states of the two direction buttons
    bool SearchBoxControl::GoForward()
    {
        return GoForwardButton().IsChecked().GetBoolean();
    }

    // Method Description:
    // - Check if the current search is case-sensitive
    // Arguments:
    // - <none>
    // Return Value:
    // - bool: whether the current search is case-sensitive (case button is checked )
    //   or not
    bool SearchBoxControl::CaseSensitive()
    {
        return CaseSensitivityButton().IsChecked().GetBoolean();
    }

    bool SearchBoxControl::RegularExpression()
    {
        return RegexButton().IsChecked().GetBoolean();
    }

    // Method Description:
    // - Handler for pressing Enter on TextBox, trigger
    //   text search
    // Arguments:
    // - sender: not used
    // - e: event data
    // Return Value:
    // - <none>
    void SearchBoxControl::TextBoxKeyDown(const winrt::Windows::Foundation::IInspectable& /*sender*/, const Input::KeyRoutedEventArgs& e)
    {
        if (e.OriginalKey() == winrt::Windows::System::VirtualKey::Enter)
        {
            // If the buttons are disabled, then don't allow enter to search either.
            if (!GoForwardButton().IsEnabled() || !GoBackwardButton().IsEnabled())
            {
                return;
            }

            const auto state = CoreWindow::GetForCurrentThread().GetKeyState(winrt::Windows::System::VirtualKey::Shift);
            if (WI_IsFlagSet(state, CoreVirtualKeyStates::Down))
            {
                Search.raise(Text(), !GoForward(), CaseSensitive(), RegularExpression());
            }
            else
            {
                Search.raise(Text(), GoForward(), CaseSensitive(), RegularExpression());
            }
            e.Handled(true);
        }
    }

    // Method Description:
    // - Handler for pressing "Esc" when focusing
    //   on the search dialog, this triggers close
    //   event of the Search dialog
    // Arguments:
    // - sender: not used
    // - e: event data
    // Return Value:
    // - <none>
    void SearchBoxControl::_KeyDownHandler(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                           const Input::KeyRoutedEventArgs& e)
    {
        if (e.OriginalKey() == winrt::Windows::System::VirtualKey::Escape)
        {
            Closed.raise(*this, e);
            e.Handled(true);
        }
    }

    // Method Description:
    // - Handler for pressing Enter on TextBox, trigger
    //   text search
    // Arguments:
    // - <none>
    // Return Value:
    // - <none>
    void SearchBoxControl::SetFocusOnTextbox()
    {
        if (TextBox())
        {
            Input::FocusManager::TryFocusAsync(TextBox(), FocusState::Keyboard);
            TextBox().SelectAll();
        }
    }

    // Method Description:
    // - Allows to set the value of the text to search
    // Arguments:
    // - text: string value to populate in the TextBox
    // Return Value:
    // - <none>
    void SearchBoxControl::PopulateTextbox(const winrt::hstring& text)
    {
        if (TextBox())
        {
            TextBox().Text(text);
        }
    }

    // Method Description:
    // - Check if the current focus is on any element within the
    //   search box
    // Arguments:
    // - <none>
    // Return Value:
    // - bool: whether the current focus is on the search box
    bool SearchBoxControl::ContainsFocus()
    {
        // BODGY: It is possible for this to get called with no XAML root. We are unsure why.
        if (auto root = XamlRoot())
        {
            auto focusedElement = Input::FocusManager::GetFocusedElement(root);
            if (_focusableElements.count(focusedElement) > 0)
            {
                return true;
            }

            // Flyout contents live in a separate visual tree, so they are not in
            // the small set of controls hosted directly by this user control.
            // Treat every descendant of the builder root as search UI so that
            // text input and IME events are never forwarded to the terminal.
            auto current = focusedElement.try_as<DependencyObject>();
            const auto builderRoot = RegexBuilderContent();
            while (current)
            {
                if (current == builderRoot)
                {
                    return true;
                }
                current = Media::VisualTreeHelper::GetParent(current);
            }
        }

        return false;
    }

    // Method Description:
    // - Handler for clicking the GoBackward button. This change the value of _goForward,
    //   mark GoBackward button as checked and ensure GoForward button
    //   is not checked
    // Arguments:
    // - sender: not used
    // - e: not used
    // Return Value:
    // - <none>
    void SearchBoxControl::GoBackwardClicked(const winrt::Windows::Foundation::IInspectable& /*sender*/, const RoutedEventArgs& /*e*/)
    {
        GoBackwardButton().IsChecked(true);
        if (GoForwardButton().IsChecked())
        {
            GoForwardButton().IsChecked(false);
        }

        // kick off search
        Search.raise(Text(), GoForward(), CaseSensitive(), RegularExpression());
    }

    // Method Description:
    // - Handler for clicking the GoForward button. This change the value of _goForward,
    //   mark GoForward button as checked and ensure GoBackward button
    //   is not checked
    // Arguments:
    // - sender: not used
    // - e: not used
    // Return Value:
    // - <none>
    void SearchBoxControl::GoForwardClicked(const winrt::Windows::Foundation::IInspectable& /*sender*/, const RoutedEventArgs& /*e*/)
    {
        GoForwardButton().IsChecked(true);
        if (GoBackwardButton().IsChecked())
        {
            GoBackwardButton().IsChecked(false);
        }

        // kick off search
        Search.raise(Text(), GoForward(), CaseSensitive(), RegularExpression());
    }

    // Method Description:
    // - Handler for clicking the close button. This destructs the
    //   search box object in TermControl
    // Arguments:
    // - sender: not used
    // - e: event data
    // Return Value:
    // - <none>
    void SearchBoxControl::CloseClick(const winrt::Windows::Foundation::IInspectable& /*sender*/, const RoutedEventArgs& e)
    {
        Closed.raise(*this, e);
    }

    // Method Description:
    // - To avoid Characters input bubbling up to terminal, we implement this handler here,
    //   simply mark the key input as handled
    // Arguments:
    // - sender: not used
    // - e: event data
    // Return Value:
    // - <none>
    void SearchBoxControl::_CharacterHandler(const winrt::Windows::Foundation::IInspectable& /*sender*/, const Input::CharacterReceivedRoutedEventArgs& e)
    {
        e.Handled(true);
    }

    // Method Description:
    // - Handler for changing the text. Triggers SearchChanged event
    // Arguments:
    // - sender: not used
    // - e: event data
    // Return Value:
    // - <none>
    void SearchBoxControl::TextBoxTextChanged(winrt::Windows::Foundation::IInspectable const& /*sender*/, winrt::Windows::UI::Xaml::RoutedEventArgs const& /*e*/)
    {
        if (!_applyingRegexBuilder)
        {
            SearchChanged.raise(Text(), GoForward(), CaseSensitive(), RegularExpression());
        }
    }

    // Method Description:
    // - Handler for clicking the case sensitivity toggle. Triggers SearchChanged event
    // Arguments:
    // - sender: not used
    // - e: not used
    // Return Value:
    // - <none>
    void SearchBoxControl::CaseSensitivityButtonClicked(winrt::Windows::Foundation::IInspectable const& /*sender*/, winrt::Windows::UI::Xaml::RoutedEventArgs const& /*e*/)
    {
        SearchChanged.raise(Text(), GoForward(), CaseSensitive(), RegularExpression());
    }

    void SearchBoxControl::RegexButtonClicked(winrt::Windows::Foundation::IInspectable const& /*sender*/, winrt::Windows::UI::Xaml::RoutedEventArgs const& /*e*/)
    {
        SearchChanged.raise(Text(), GoForward(), CaseSensitive(), RegularExpression());
    }

    void SearchBoxControl::RegexBuilderButtonClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        _updatingRegexBuilder = true;

        auto pattern = std::wstring{ Text() };
        bool multiline = false;
        bool dotAll = false;
        bool comments = false;

        // Patterns applied by this builder carry flags unsupported by the search
        // event as an ICU inline prefix. Reopening the builder separates them again.
        if (pattern.size() >= 4 && pattern.starts_with(L"(?"))
        {
            const auto close = pattern.find(L')', 2);
            if (close != std::wstring::npos)
            {
                const auto inlineFlags = std::wstring_view{ pattern }.substr(2, close - 2);
                const auto knownFlags = std::all_of(inlineFlags.begin(), inlineFlags.end(), [](const auto flag) {
                    return flag == L'm' || flag == L's' || flag == L'x';
                });
                if (knownFlags)
                {
                    multiline = inlineFlags.find(L'm') != std::wstring_view::npos;
                    dotAll = inlineFlags.find(L's') != std::wstring_view::npos;
                    comments = inlineFlags.find(L'x') != std::wstring_view::npos;
                    pattern.erase(0, close + 1);
                }
            }
        }

        _regexBuilderOpeningPatternTooLong = pattern.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits;
        if (_regexBuilderOpeningPatternTooLong)
        {
            pattern.resize(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits);
        }
        RegexBuilderPatternBox().Text(pattern);
        RegexBuilderCaseInsensitive().IsChecked(!CaseSensitive());
        RegexBuilderMultiline().IsChecked(multiline);
        RegexBuilderDotAll().IsChecked(dotAll);
        RegexBuilderComments().IsChecked(comments);
        _updatingRegexBuilder = false;
        _EvaluateRegexBuilder();
    }

    void SearchBoxControl::RegexBuilderInputChanged(const winrt::Windows::Foundation::IInspectable&, const Controls::TextChangedEventArgs&)
    {
        if (!_updatingRegexBuilder)
        {
            _regexBuilderOpeningPatternTooLong = false;
            _EvaluateRegexBuilder();
        }
    }

    void SearchBoxControl::RegexBuilderFlagChanged(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        if (!_updatingRegexBuilder)
        {
            _EvaluateRegexBuilder();
        }
    }

    void SearchBoxControl::RegexBuilderAddLiteralClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        _AppendRegexBuilderPattern(_EscapeRegexLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments())));
    }

    void SearchBoxControl::RegexBuilderAddClassClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        const auto escaped = _EscapeRegexCharacterClass(RegexBuilderGuidedValue().Text());
        _AppendRegexBuilderPattern(fmt::format(FMT_COMPILE(L"[{}]"), escaped));
    }

    void SearchBoxControl::RegexBuilderAddStartClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        _AppendRegexBuilderPattern(L"^");
    }

    void SearchBoxControl::RegexBuilderAddEndClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        _AppendRegexBuilderPattern(L"$");
    }

    void SearchBoxControl::RegexBuilderAddGroupClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        _AppendRegexBuilderPattern(fmt::format(FMT_COMPILE(L"({})"), RegexBuilderGuidedValue().Text()));
    }

    void SearchBoxControl::RegexBuilderAddAlternationClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeRegexLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendRegexBuilderPattern(value.empty() ? L"|" : fmt::format(FMT_COMPILE(L"|{}"), value));
    }

    void SearchBoxControl::RegexBuilderAddOptionalClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeRegexLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendRegexBuilderPattern(value.empty() ? L"?" : fmt::format(FMT_COMPILE(L"(?:{})?"), value));
    }

    void SearchBoxControl::RegexBuilderAddRepeatClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        const auto value = _EscapeRegexLiteral(RegexBuilderGuidedValue().Text(), _IsChecked(RegexBuilderComments()));
        _AppendRegexBuilderPattern(value.empty() ? L"*" : fmt::format(FMT_COMPILE(L"(?:{})+"), value));
    }

    void SearchBoxControl::RegexBuilderApplyClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        if (!RegexBuilderApplyButton().IsEnabled() ||
            RegexBuilderPatternBox().Text().size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits)
        {
            return;
        }

        _applyingRegexBuilder = true;
        RegexButton().IsChecked(true);
        CaseSensitivityButton().IsChecked(!_IsChecked(RegexBuilderCaseInsensitive()));
        TextBox().Text(_RegexBuilderSearchPattern(false));
        _applyingRegexBuilder = false;
        SearchChanged.raise(Text(), GoForward(), CaseSensitive(), true);
        RegexBuilderFlyout().Hide();
    }

    void SearchBoxControl::RegexBuilderCopyClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        if (!RegexBuilderCopyButton().IsEnabled())
        {
            return;
        }
        _SetClipboardText(_RegexBuilderSearchPattern(true));
        RegexBuilderStatus().Text(RS_(L"RegexBuilder_Copied"));
    }

    void SearchBoxControl::RegexBuilderExportClicked(const winrt::Windows::Foundation::IInspectable&, const RoutedEventArgs&)
    {
        if (!RegexBuilderExportButton().IsEnabled())
        {
            return;
        }
        using namespace winrt::Windows::Data::Json;

        JsonObject flags;
        flags.Insert(L"caseInsensitive", JsonValue::CreateBooleanValue(_IsChecked(RegexBuilderCaseInsensitive())));
        flags.Insert(L"multiline", JsonValue::CreateBooleanValue(_IsChecked(RegexBuilderMultiline())));
        flags.Insert(L"dotAll", JsonValue::CreateBooleanValue(_IsChecked(RegexBuilderDotAll())));
        flags.Insert(L"comments", JsonValue::CreateBooleanValue(_IsChecked(RegexBuilderComments())));

        JsonObject document;
        document.Insert(L"engine", JsonValue::CreateStringValue(L"ICU regular expressions (UTF-16)"));
        document.Insert(L"pattern", JsonValue::CreateStringValue(RegexBuilderPatternBox().Text()));
        document.Insert(L"flags", flags);
        document.Insert(L"maxPatternCodeUnits", JsonValue::CreateNumberValue(static_cast<double>(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits)));
        document.Insert(L"maxSampleCodeUnits", JsonValue::CreateNumberValue(static_cast<double>(::Microsoft::Terminal::Control::RegexBuilderEngine::MaxSampleCodeUnits)));

        // Deliberately exclude sample text: export never persists terminal data.
        _SetClipboardText(document.Stringify());
        RegexBuilderStatus().Text(RS_(L"RegexBuilder_Exported"));
    }

    void SearchBoxControl::_EvaluateRegexBuilder()
    {
        ::Microsoft::Terminal::Control::RegexBuilderFlags flags;
        flags.CaseInsensitive = _IsChecked(RegexBuilderCaseInsensitive());
        flags.Multiline = _IsChecked(RegexBuilderMultiline());
        flags.DotAll = _IsChecked(RegexBuilderDotAll());
        flags.Comments = _IsChecked(RegexBuilderComments());

        const auto patternText = RegexBuilderPatternBox().Text();
        const auto sampleText = RegexBuilderSampleBox().Text();
        const auto pattern = std::wstring_view{ patternText };
        const auto sample = std::wstring_view{ sampleText };
        RegexBuilderApplyButton().IsEnabled(false);
        RegexBuilderCopyButton().IsEnabled(false);
        RegexBuilderExportButton().IsEnabled(false);
        if (_regexBuilderOpeningPatternTooLong)
        {
            RegexBuilderStatus().Text(RS_(L"RegexBuilder_PatternTooLong"));
            return;
        }
        if (pattern.empty())
        {
            RegexBuilderStatus().Text(RS_(L"RegexBuilder_EmptyPattern"));
            return;
        }
        const auto result = ::Microsoft::Terminal::Control::RegexBuilderEngine::Evaluate(pattern, sample, flags);
        _regexBuilderResults.Clear();

        using Status = ::Microsoft::Terminal::Control::RegexEvaluationStatus;
        switch (result.Status)
        {
        case Status::PatternTooLong:
            RegexBuilderStatus().Text(RS_(L"RegexBuilder_PatternTooLong"));
            return;
        case Status::SampleTooLong:
            RegexBuilderStatus().Text(RS_(L"RegexBuilder_SampleTooLong"));
            return;
        case Status::SyntaxError:
            RegexBuilderStatus().Text(til::hstring_format(FMT_COMPILE(L"{} ({})"), RS_(L"RegexBuilder_SyntaxError"), winrt::to_hstring(result.IcuErrorName)));
            return;
        case Status::RuntimeError:
            RegexBuilderStatus().Text(til::hstring_format(FMT_COMPILE(L"{} ({})"), RS_(L"RegexBuilder_RuntimeError"), winrt::to_hstring(result.IcuErrorName)));
            return;
        case Status::Success:
        default:
            break;
        }

        RegexBuilderApplyButton().IsEnabled(true);
        RegexBuilderCopyButton().IsEnabled(true);
        RegexBuilderExportButton().IsEnabled(true);
        RegexBuilderStatus().Text(til::hstring_format(FMT_COMPILE(L"{}: {}"), RS_(L"RegexBuilder_MatchCount"), result.Matches.size()));
        for (size_t matchIndex = 0; matchIndex < result.Matches.size(); ++matchIndex)
        {
            const auto& match = result.Matches[matchIndex];
            auto preview = std::wstring{ sample.substr(match.Range.Start, match.Range.Length) };
            if (preview.size() > 80)
            {
                preview.resize(80);
                preview.append(L"…");
            }
            std::replace(preview.begin(), preview.end(), L'\r', L' ');
            std::replace(preview.begin(), preview.end(), L'\n', L' ');

            _regexBuilderResults.Append(til::hstring_format(
                FMT_COMPILE(L"#{} [{}..{}): \"{}\""),
                matchIndex + 1,
                match.Range.Start,
                match.Range.End(),
                preview));

            for (const auto& capture : match.Captures)
            {
                if (capture.Matched)
                {
                    _regexBuilderResults.Append(til::hstring_format(
                        FMT_COMPILE(L"  └ group {} [{}..{})"),
                        capture.Group,
                        capture.Range.Start,
                        capture.Range.End()));
                }
                else
                {
                    _regexBuilderResults.Append(til::hstring_format(FMT_COMPILE(L"  └ group {}: {}"), capture.Group, RS_(L"RegexBuilder_Unmatched")));
                }
            }
        }

        if (result.MatchesTruncated || result.CapturesTruncated)
        {
            _regexBuilderResults.Append(RS_(L"RegexBuilder_Truncated"));
        }
    }

    void SearchBoxControl::_AppendRegexBuilderPattern(const std::wstring_view fragment)
    {
        auto pattern = std::wstring{ RegexBuilderPatternBox().Text() };
        if (pattern.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits ||
            fragment.size() > ::Microsoft::Terminal::Control::RegexBuilderEngine::MaxPatternCodeUnits - pattern.size())
        {
            RegexBuilderStatus().Text(RS_(L"RegexBuilder_PatternTooLong"));
            RegexBuilderPatternBox().Focus(FocusState::Programmatic);
            return;
        }
        pattern.append(fragment);
        RegexBuilderPatternBox().Text(pattern);
        RegexBuilderPatternBox().SelectionStart(gsl::narrow<int32_t>(pattern.size()));
        RegexBuilderPatternBox().Focus(FocusState::Programmatic);
    }

    winrt::hstring SearchBoxControl::_RegexBuilderSearchPattern(const bool includeCaseFlag)
    {
        std::wstring flags;
        if (includeCaseFlag && _IsChecked(RegexBuilderCaseInsensitive()))
        {
            flags.push_back(L'i');
        }
        if (_IsChecked(RegexBuilderMultiline()))
        {
            flags.push_back(L'm');
        }
        if (_IsChecked(RegexBuilderDotAll()))
        {
            flags.push_back(L's');
        }
        if (_IsChecked(RegexBuilderComments()))
        {
            flags.push_back(L'x');
        }

        if (flags.empty())
        {
            return RegexBuilderPatternBox().Text();
        }
        return til::hstring_format(FMT_COMPILE(L"(?{}){}"), flags, RegexBuilderPatternBox().Text());
    }

    std::wstring SearchBoxControl::_EscapeRegexLiteral(const std::wstring_view value, const bool commentsMode)
    {
        static constexpr std::wstring_view metacharacters{ LR"(\.^$|()[]{}*+?)" };
        std::wstring escaped;
        escaped.reserve(value.size() * 2);
        for (const auto character : value)
        {
            // ICU's comments/free-spacing mode ignores unescaped whitespace and
            // treats # as the start of a comment. Hex escapes preserve the exact
            // literal meaning for all whitespace, including newlines.
            if (commentsMode && (std::iswspace(character) || character == L'#'))
            {
                escaped.append(fmt::format(FMT_COMPILE(L"\\x{{{:x}}}"), static_cast<uint32_t>(character)));
                continue;
            }
            if (metacharacters.find(character) != std::wstring_view::npos)
            {
                escaped.push_back(L'\\');
            }
            escaped.push_back(character);
        }
        return escaped;
    }

    std::wstring SearchBoxControl::_EscapeRegexCharacterClass(const std::wstring_view value)
    {
        static constexpr std::wstring_view metacharacters{ LR"(\-]^)" };
        std::wstring escaped;
        escaped.reserve(value.size() * 2);
        for (const auto character : value)
        {
            if (metacharacters.find(character) != std::wstring_view::npos)
            {
                escaped.push_back(L'\\');
            }
            escaped.push_back(character);
        }
        return escaped;
    }

    bool SearchBoxControl::_IsChecked(const Controls::CheckBox& checkBox) noexcept
    {
        const auto value = checkBox.IsChecked();
        return value && value.Value();
    }

    void SearchBoxControl::_SetClipboardText(const winrt::hstring& text)
    {
        winrt::Windows::ApplicationModel::DataTransfer::DataPackage data;
        data.SetText(text);
        winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(data);
        winrt::Windows::ApplicationModel::DataTransfer::Clipboard::Flush();
    }

    // Method Description:
    // - Handler for searchbox pointer-pressed.
    // - Marks pointer events as handled so they don't bubble up to the terminal.
    void SearchBoxControl::SearchBoxPointerPressedHandler(winrt::Windows::Foundation::IInspectable const& /*sender*/, winrt::Windows::UI::Xaml::Input::PointerRoutedEventArgs const& e)
    {
        e.Handled(true);
    }

    // Method Description:
    // - Handler for searchbox pointer-released.
    // - Marks pointer events as handled so they don't bubble up to the terminal.
    void SearchBoxControl::SearchBoxPointerReleasedHandler(winrt::Windows::Foundation::IInspectable const& /*sender*/, winrt::Windows::UI::Xaml::Input::PointerRoutedEventArgs const& e)
    {
        e.Handled(true);
    }

    // Method Description:
    // - Formats a status message representing the search state:
    // * "Searching" - if totalMatches is negative
    // * "No results" - if totalMatches is 0
    // * "?/n" - if totalMatches=n matches and we didn't start the iteration over matches
    // (usually we will get this after buffer update)
    // * "m/n" - if we are currently at match m out of n.
    // * "m/max+" - if n > max results to show
    // * "?/max+" - if m > max results to show
    // Arguments:
    // - totalMatches - total number of matches (search results)
    // - currentMatch - the index of the current match (0-based)
    // - isAccessible - if true, format the string for screen readers. Defaults to false.
    // Return Value:
    // - status message
    winrt::hstring SearchBoxControl::_FormatStatus(int32_t totalMatches, int32_t currentMatch, bool isAccessible)
    {
        if (totalMatches < 0)
        {
            return RS_(L"TermControl_Searching");
        }

        if (totalMatches == 0)
        {
            return RS_(L"TermControl_NoMatch");
        }

        std::wstring currentString;
        std::wstring totalString;

        if (currentMatch < 0 || currentMatch > (MaximumTotalResultsToShowInStatus - 1))
        {
            currentString = isAccessible ? RS_(L"TermControl_UnknownSearchResultIndex") : CurrentIndexTooHighStatus;
        }
        else
        {
            currentString = fmt::to_wstring(currentMatch + 1);
        }

        if (totalMatches > MaximumTotalResultsToShowInStatus)
        {
            totalString = isAccessible ? RS_(L"TermControl_TooManySearchResults") : TotalResultsTooHighStatus;
        }
        else
        {
            totalString = fmt::to_wstring(totalMatches);
        }

        if (isAccessible)
        {
            return winrt::hstring{ RS_fmt(L"TermControl_NumResultsAccessible", currentString, totalString) };
        }
        return winrt::hstring{ RS_fmt(L"TermControl_NumResults", currentString, totalString) };
    }

    // Method Description:
    // - Helper method to measure the width of the text block given the text and the font size
    // Arguments:
    // - text: the text to measure
    // - fontSize: the size of the font to measure
    // Return Value:
    // - the size in pixels
    double SearchBoxControl::_TextWidth(winrt::hstring text, double fontSize)
    {
        winrt::Windows::UI::Xaml::Controls::TextBlock t;
        t.FontSize(fontSize);
        t.Text(text);
        t.Measure({ FLT_MAX, FLT_MAX });
        return t.ActualWidth();
    }

    // Method Description:
    // - This method tries to predict the maximal size of the status box
    // by measuring different possible statuses
    // Return Value:
    // - the size in pixels
    double SearchBoxControl::_GetStatusMaxWidth()
    {
        const auto fontSize = StatusBox().FontSize();
        const auto maxLength = std::max({ _TextWidth(RS_(L"SearchRegexInvalid"), fontSize),
                                          _TextWidth(_FormatStatus(-1, -1), fontSize),
                                          _TextWidth(_FormatStatus(0, -1), fontSize),
                                          _TextWidth(_FormatStatus(MaximumTotalResultsToShowInStatus, MaximumTotalResultsToShowInStatus - 1), fontSize),
                                          _TextWidth(_FormatStatus(MaximumTotalResultsToShowInStatus + 1, MaximumTotalResultsToShowInStatus - 1), fontSize),
                                          _TextWidth(_FormatStatus(MaximumTotalResultsToShowInStatus + 1, MaximumTotalResultsToShowInStatus), fontSize) });

        return maxLength;
    }

    // Method Description:
    // - Formats and sets the status message in the status box.
    // Increases the size of the box if required.
    // Arguments:
    // - totalMatches - total number of matches (search results)
    // - currentMatch - the index of the current match (0-based)
    // Return Value:
    // - <none>
    void SearchBoxControl::SetStatus(int32_t totalMatches, int32_t currentMatch, bool searchRegexInvalid)
    {
        hstring status;
        if (searchRegexInvalid)
        {
            status = RS_(L"SearchRegexInvalid");
        }
        else
        {
            status = _FormatStatus(totalMatches, currentMatch);
        }
        StatusBox().Text(status);
    }

    // Method Description:
    // - Formats and returns an accessible status message representing the search state.
    // - Similar to SetStatus but returns a more descriptive string for screen readers.
    hstring SearchBoxControl::GetAccessibleStatus(int32_t totalMatches, int32_t currentMatch, bool searchRegexInvalid)
    {
        if (searchRegexInvalid)
        {
            return RS_(L"SearchRegexInvalid");
        }
        return _FormatStatus(totalMatches, currentMatch, true);
    }

    // Method Description:
    // - Removes the status message in the status box.
    void SearchBoxControl::ClearStatus()
    {
        StatusBox().Text({});
    }
}
