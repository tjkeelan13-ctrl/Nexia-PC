// Isolated Store/Xbox hardware test. All output stays in this package's LocalState.
#include <winrt/windows.applicationmodel.activation.h>
#include <winrt/windows.applicationmodel.core.h>
#include <winrt/windows.foundation.h>
#include <winrt/windows.storage.h>
#include <winrt/windows.ui.core.h>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include "presentation/corewindow_present.h"
#include "hardware/xbox_result.h"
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
        const auto window = ui::CoreWindow::GetForCurrentThread();
        window.Activate();
        window.Dispatcher().ProcessEvents(ui::CoreProcessEventsOption::ProcessAllIfPresent);
        const std::wstring folder(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path());
        nexiagl::CoreWindowPresenter presenter;
        char detail[64]{};
        const char* status = softwareFrame();
        if (std::strcmp(status, "passed") == 0)
            status = storeWglFrame(nullptr, nullptr);
        if (std::strcmp(status, "passed") == 0) {
            // Prove the packaged provider independently before attaching the swapchain.
            HRESULT hr = presenter.Initialize(winrt::get_unknown(window), 320, 180);
            if (SUCCEEDED(hr)) {
                status = storeWglFrame(&nexiagl::CoreWindowPresenter::Submit, &presenter);
                hr = presenter.LastStatus();
            }
            if (hr != S_OK) {
                std::snprintf(detail, sizeof detail, "corewindow-%08lx", static_cast<unsigned long>(hr));
                status = detail;
            }
        }
        std::FILE* stream = nullptr;
        if (!_wfopen_s(&stream, (folder + L"\\graphics-capabilities.txt").c_str(), L"wb")) {
            std::fprintf(stream, "adapter=%s\nshader-model=%s\n", presenter.AdapterType(), presenter.ShaderModel());
            std::fclose(stream);
        }
        if (!_wfopen_s(&stream, (folder + L"\\softpipe-result.txt").c_str(), L"wb")) {
            std::fputs(status, stream);
            std::fclose(stream);
        }
        nexiagl::ShowXboxResult(status, presenter.AdapterType(), presenter.ShaderModel());
    }
    void Uninitialize() {}
};
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment();
    app::CoreApplication::Run(winrt::make<View>());
    return 0;
}
