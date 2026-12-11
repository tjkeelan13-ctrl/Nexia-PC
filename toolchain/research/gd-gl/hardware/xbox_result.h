// Controller-operated dialogs for the standalone console test.
#pragma once
#include <winrt/windows.foundation.h>
#include <winrt/windows.foundation.collections.h>
#include <winrt/windows.system.profile.h>
#include <winrt/windows.ui.core.h>
#include <winrt/windows.ui.popups.h>
#include <cstring>
#include <string>

namespace nexiagl {
inline bool IsXbox() {
    return winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() == L"Windows.Xbox";
}

inline bool ShowDialog(const std::wstring& text, bool offerShader) {
    using namespace winrt::Windows;
    UI::Popups::MessageDialog dialog(text, L"Nexia PC OpenGL test");
    dialog.Commands().Append(UI::Popups::UICommand(L"Close"));
    if (offerShader) dialog.Commands().Append(UI::Popups::UICommand(L"Run GPU test"));
    dialog.DefaultCommandIndex(0);
    dialog.CancelCommandIndex(0);
    auto dispatcher = UI::Core::CoreWindow::GetForCurrentThread().Dispatcher();
    auto result = dialog.ShowAsync();
    result.Completed([dispatcher](auto&&, auto&&) { dispatcher.StopProcessEvents(); });
    dispatcher.ProcessEvents(UI::Core::CoreProcessEventsOption::ProcessUntilQuit);
    if (result.Status() != Foundation::AsyncStatus::Completed) return false;
    auto command = result.GetResults();
    return command && command.Label() == L"Run GPU test";
}

inline bool ShowXboxResult(const char* status, const char* adapter, const char* shaderModel) {
    const bool passed = std::strcmp(status, "passed") == 0;
    // The disposable Windows runner exercises the optional command automatically.
    if (!IsXbox()) return passed;
    std::wstring text;
    if (passed) {
        text = L"Desktop OpenGL passed. Look for a small green corner on the blue frame. You can also test whether this D3D adapter executes a shader model 6.0 program.";
    } else {
        text = L"The OpenGL test stopped at ";
        text.append(winrt::to_hstring(status));
        text += L". Please include this code when reporting the result.";
    }
    text += L"\nD3D presenter: ";
    text.append(winrt::to_hstring(adapter));
    text += L"\nReported shader model: ";
    text.append(winrt::to_hstring(shaderModel));
    return ShowDialog(text, passed);
}

inline void ShowGpuResult(const char* status, const char* adapter) {
    if (!IsXbox()) return;
    std::wstring text = L"Shader model 6.0 execution: ";
    text.append(winrt::to_hstring(status));
    text += L"\nD3D adapter: ";
    text.append(winrt::to_hstring(adapter));
    ShowDialog(text, false);
}
} // namespace nexiagl
