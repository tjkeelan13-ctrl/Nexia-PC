// Only the isolated Windows test runner registers this app. It stores one
// fixed diagnostic result in its own local data, then exits.
#include <winrt/windows.applicationmodel.activation.h>
#include <winrt/windows.applicationmodel.core.h>
#include <winrt/windows.foundation.h>
#include <winrt/windows.storage.h>
#include <winrt/windows.ui.core.h>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "provider/nexia_gl_drawable.h"
#include <string>

const char* softwareFrame();
const char* storeWglFrame(NexiaGlPresent, void*);

namespace app = winrt::Windows::ApplicationModel::Core;
namespace ui = winrt::Windows::UI::Core;
struct View : winrt::implements<View, app::IFrameworkViewSource, app::IFrameworkView> {
    app::IFrameworkView CreateView() { return *this; }
    void Initialize(app::CoreApplicationView const& view) {
        view.Activated([](auto const&, auto const&) { ui::CoreWindow::GetForCurrentThread().Activate(); });
    }
    void SetWindow(ui::CoreWindow const&) {}
    void Load(winrt::hstring const&) {}
    void Run() {
        const std::wstring file = std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()) + L"\\softpipe-result.txt";
        const char* status = softwareFrame();
        if (std::strcmp(status, "passed") == 0) status = storeWglFrame(nullptr, nullptr);
        std::FILE* stream = nullptr;
        if (!_wfopen_s(&stream, file.c_str(), L"wb")) {
            std::fputs(status, stream);
            std::fclose(stream);
        }
    }
    void Uninitialize() {}
};
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment();
    app::CoreApplication::Run(winrt::make<View>());
    return 0;
}
