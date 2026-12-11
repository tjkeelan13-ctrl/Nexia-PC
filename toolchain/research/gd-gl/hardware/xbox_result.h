// On the console, keep the result available until the player dismisses it.
#pragma once
#include <winrt/windows.foundation.h>
#include <winrt/windows.foundation.collections.h>
#include <winrt/windows.system.profile.h>
#include <winrt/windows.ui.core.h>
#include <winrt/windows.ui.popups.h>
#include <cstring>
#include <string>

namespace nexiagl {
inline void ShowXboxResult(const char* status, const char* adapter, const char* shaderModel) {
    using namespace winrt::Windows;
    if (System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() != L"Windows.Xbox") return;

    std::wstring text;
    if (std::strcmp(status, "passed") == 0) {
        text = L"The desktop OpenGL shader and the WGL frame checks passed. The green corner on the blue frame is the test pattern.";
    } else {
        text = L"The OpenGL test stopped at ";
        text.append(winrt::to_hstring(status));
        text += L". Please include this code when reporting the result.";
    }
    text += L"\nD3D presenter: ";
    text.append(winrt::to_hstring(adapter));
    text += L"\nReported shader model: ";
    text.append(winrt::to_hstring(shaderModel));
    UI::Popups::MessageDialog dialog(text, L"Nexia PC OpenGL test");
    dialog.Commands().Append(UI::Popups::UICommand(L"Close"));
    auto dispatcher = UI::Core::CoreWindow::GetForCurrentThread().Dispatcher();
    auto result = dialog.ShowAsync();
    // Pump dispatch instead of blocking the UI thread on the async operation.
    result.Completed([dispatcher](auto&&, auto&&) { dispatcher.StopProcessEvents(); });
    dispatcher.ProcessEvents(UI::Core::CoreProcessEventsOption::ProcessUntilQuit);
}
} // namespace nexiagl
