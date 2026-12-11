// Standalone Store/Xbox hardware test. Fixed receipts stay in this package's LocalState.
#include <winrt/windows.applicationmodel.activation.h>
#include <winrt/windows.applicationmodel.core.h>
#include <winrt/windows.foundation.h>
#include <winrt/windows.foundation.collections.h>
#include <winrt/windows.gaming.input.h>
#include <winrt/windows.storage.h>
#include <winrt/windows.system.profile.h>
#include <winrt/windows.ui.core.h>
#include <winrt/windows.ui.popups.h>
#include <windows.h>
#ifdef DrawText
#undef DrawText
#endif
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "../../../src/loader/gh_universal_input.h"
#include "presentation/dxil_marker.h"
#include "dxil_marker_bytes.h"
#include "hardware/xbox_result.h"

const char* softwareFrame();
const char* storeWglFrame(NexiaGlPresent, void*);
namespace app = winrt::Windows::ApplicationModel::Core;
namespace ui = winrt::Windows::UI::Core;
namespace wgi = winrt::Windows::Gaming::Input;
namespace {
void receipt(const std::wstring& path, const char* value, bool append = false) {
    std::FILE* stream = nullptr;
    if (!_wfopen_s(&stream, path.c_str(), append ? L"ab" : L"wb")) {
        std::fputs(value, stream);
        if (append) std::fputc('\n', stream);
        std::fclose(stream);
    }
}
bool hasFile(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    return GetFileAttributesExFromAppW(path.c_str(), GetFileExInfoStandard, &data) != FALSE;
}

struct GpuCheck {
    explicit GpuCheck(std::wstring file) : checkpoint(std::move(file)) {}
    std::wstring checkpoint;
    std::mutex gate;
    bool active = true;
    std::atomic<const char*> outcome{nullptr};
    static void Stage(void* opaque, const char* name) {
        auto& self = *static_cast<GpuCheck*>(opaque);
        std::lock_guard lock(self.gate);
        if (self.active) receipt(self.checkpoint, name);
    }
    void StopWriting() {
        std::lock_guard lock(gate);
        active = false;
    }
};

void submitGpu(std::shared_ptr<GpuCheck> check, ID3D12Device* device) {
    // A dedicated queue keeps the compute test off the display queue. The
    // worker owns its references if a driver call outlives the UI deadline.
    Microsoft::WRL::ComPtr<ID3D12Device> owned(device);
    try {
        std::thread([check, owned] {
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                GpuCheck::Stage(check.get(), "create-queue");
                Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
                D3D12_COMMAND_QUEUE_DESC desc{};
                desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
                const char* value = "create-queue";
                if (SUCCEEDED(owned->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))))
                    value = nexiagl::CheckDxilMarker(owned.Get(), queue.Get(), nexiaDxilMarker,
                                        sizeof nexiaDxilMarker, &GpuCheck::Stage, check.get());
                check->outcome.store(value);
                queue.Reset();
                winrt::uninit_apartment();
            } catch (...) { check->outcome.store("worker-error"); }
        }).detach();
    } catch (...) { check->outcome.store("start-worker"); }
}

ghinput::PadSample samplePad(const ui::CoreWindow& window, bool xbox) {
    ghinput::PadSample result{};
    try {
        const auto pads = wgi::Gamepad::Gamepads();
        if (pads.Size()) {
            const auto pad = pads.GetAt(0).GetCurrentReading();
            result.connected = true;
            auto has = [&](wgi::GamepadButtons b){ return (pad.Buttons & b) != wgi::GamepadButtons::None; };
            if (has(wgi::GamepadButtons::A)) result.buttons |= ghinput::A;
            if (has(wgi::GamepadButtons::B)) result.buttons |= ghinput::B;
            if (has(wgi::GamepadButtons::DPadUp)) result.buttons |= ghinput::DpadUp;
            if (has(wgi::GamepadButtons::DPadDown)) result.buttons |= ghinput::DpadDown;
            if (has(wgi::GamepadButtons::DPadLeft)) result.buttons |= ghinput::DpadLeft;
            if (has(wgi::GamepadButtons::DPadRight)) result.buttons |= ghinput::DpadRight;
            result.leftX = static_cast<int16_t>(pad.LeftThumbstickX * 32767.0);
            result.leftY = static_cast<int16_t>(pad.LeftThumbstickY * 32767.0);
        }
    } catch (const winrt::hresult_error&) { /* The controller may have disconnected. */ }
    using Key = winrt::Windows::System::VirtualKey;
    constexpr std::pair<Key,uint16_t> keys[] = {{Key::Enter,ghinput::A},{Key::Escape,ghinput::B},
        {Key::Left,ghinput::DpadLeft},{Key::Right,ghinput::DpadRight},{Key::Up,ghinput::DpadUp},{Key::Down,ghinput::DpadDown}};
    for (auto [key,bit] : keys)
        if ((window.GetKeyState(key) & ui::CoreVirtualKeyStates::Down) != ui::CoreVirtualKeyStates::None)
            result.buttons |= bit;
    // Keyboard-only desktops remain connected while keys come and go.
    if (!result.connected && !xbox)
        result.connected = true;
    return result;
}

ghinput::PadSample readTestPad(const std::wstring& file) {
    ghinput::PadSample pad{0,0,0,true};
    std::FILE* stream = nullptr;
    if (_wfopen_s(&stream, file.c_str(), L"rb")) return pad;
    char word[16]{};
    if (std::fgets(word, sizeof word, stream)) {
        word[strcspn(word,"\r\n")] = 0;
        if (!strcmp(word,"down")) pad.buttons = ghinput::DpadDown;
        else if (!strcmp(word,"up")) pad.buttons = ghinput::DpadUp;
        else if (!strcmp(word,"left")) pad.buttons = ghinput::DpadLeft;
        else if (!strcmp(word,"right")) pad.buttons = ghinput::DpadRight;
        else if (!strcmp(word,"a")) pad.buttons = ghinput::A;
        else if (!strcmp(word,"b")) pad.buttons = ghinput::B;
    }
    std::fclose(stream);
    _wremove(file.c_str());
    return pad;
}

void displayFallback(const ui::CoreWindow& window, const std::wstring& message, bool& closed) {
    // The system shell can still display a receipt if the app's D3D target
    // failed. The normal UI owns one pump and never stops the CoreDispatcher.
    using namespace winrt::Windows;
    try {
        UI::Popups::MessageDialog dialog(message, L"Nexia PC graphics test");
        dialog.Commands().Append(UI::Popups::UICommand(L"Close"));
        auto op = dialog.ShowAsync();
        while (!closed && op.Status() == Foundation::AsyncStatus::Started) {
            window.Dispatcher().ProcessEvents(ui::CoreProcessEventsOption::ProcessAllIfPresent);
            Sleep(16);
        }
    } catch (const winrt::hresult_error&) { /* LocalState already has the result. */ }
}
} // namespace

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
        bool closed = false;
        auto closedHandler = window.Closed(winrt::auto_revoke, [&](auto&&, auto&&){ closed = true; });
        window.Dispatcher().ProcessEvents(ui::CoreProcessEventsOption::ProcessAllIfPresent);
        const std::wstring folder(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path());
        const auto file = [&](const wchar_t* name){ return folder + L"\\" + name; };
        const auto transcript = file(L"ui-result.txt"), gpuFile = file(L"dxil-result.txt");
        const auto ui = [&](const std::string& stage){ receipt(transcript,stage.c_str(),true); };
        const bool xbox = winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() == L"Windows.Xbox";
        const bool scripted = !xbox && hasFile(file(L"ui-test-enabled.txt"));
        const bool stall = scripted && hasFile(file(L"ui-test-stall.txt"));
        const auto testInput = file(L"ui-test-input.txt");
        auto gpu = std::make_shared<GpuCheck>(file(L"gpu-stage.txt"));
        receipt(transcript,""); ui("starting");
        receipt(file(L"softpipe-result.txt"),"starting");
        receipt(gpuFile,"not-run"); receipt(gpu->checkpoint,"not-run");
        receipt(file(L"graphics-capabilities.txt"),"unavailable");
        const char* status = softwareFrame();
        nexiagl::CoreWindowPresenter presenter;
        nexiagl::VerifiedFrame frame{presenter};
        if (!strcmp(status,"passed")) status = storeWglFrame(nullptr,nullptr);
        HRESULT hr = presenter.Initialize(winrt::get_unknown(window),nexiagl::ResultHud::Width,nexiagl::ResultHud::Height);
        char detail[48]{};
        if (SUCCEEDED(hr) && !strcmp(status,"passed")) {
            status = storeWglFrame(&nexiagl::VerifiedFrame::Submit,&frame);
            hr = presenter.LastStatus();
        }
        if (hr != S_OK && (!strcmp(status,"passed") || !strcmp(status,"wgl-swap"))) {
            std::snprintf(detail,sizeof detail,"corewindow-%08lx",static_cast<unsigned long>(hr));
            status = detail;
        }
        const std::string caps = std::string("adapter=") + presenter.AdapterType() + "\nshader-model=" + presenter.ShaderModel() + "\n";
        receipt(file(L"graphics-capabilities.txt"),caps.c_str());
        receipt(file(L"softpipe-result.txt"),status);
        const bool passed = !strcmp(status,"passed");
        nexiagl::ResultHud hud;
        if (hr != S_OK || FAILED(hud.Initialize(frame))) {
            ui("hud-initialization-failed");
            displayFallback(window,L"The graphics test could not open its display. OpenGL result: " + std::wstring(winrt::to_hstring(status)),closed);
            return;
        }

        using nexiagl::Screen;
        Screen screen = Screen::Ready;
        ghinput::MenuController nav;
        auto resetInput = [&] {
            nav.Reset();
            // The test injector releases every command. Arm its synthetic
            // neutral sample before acknowledging a stage an automated client
            // can answer immediately. Physical pads still gate held buttons.
            if (scripted) nav.Poll({0,0,0,true},{},GetTickCount());
        };
        resetInput();
        bool chooseRun = false, dirty = true, launchWorker = false;
        const char* outcome = "not-run";
        ULONGLONG started = 0;
        while (!closed) {
            window.Dispatcher().ProcessEvents(ui::CoreProcessEventsOption::ProcessAllIfPresent);
            if (closed) break;
            if (screen == Screen::Running && !launchWorker) {
                const char* completed = stall ? nullptr : gpu->outcome.load();
                if (!completed && GetTickCount64()-started >= 8000) completed = "worker-timeout";
                if (completed) {
                    gpu->StopWriting();
                    outcome = completed;
                    receipt(gpuFile,outcome);
                    screen = Screen::Result; chooseRun = false; dirty = true;
                    resetInput();
                }
            }
            if (dirty) {
                hr = hud.Draw(presenter,screen,chooseRun,status,outcome,presenter.AdapterType(),presenter.ShaderModel(),scripted);
                if (hr != S_OK) {
                    ui("hud-present-failed");
                    if (screen == Screen::Running) { outcome = "hud-present-failed"; receipt(gpuFile,outcome); }
                    gpu->StopWriting();
                    const auto text = L"OpenGL: " + std::wstring(winrt::to_hstring(status)) + L"\nGPU test: " +
                                      std::wstring(winrt::to_hstring(outcome)) + L"\nThe app’s display became unavailable.";
                    displayFallback(window,text,closed);
                    break;
                }
                if (screen == Screen::Ready) ui(chooseRun ? "ready-visible:run" : "ready-visible:close");
                else if (screen == Screen::Running) ui("running-visible");
                else ui(std::string("result-visible:")+outcome);
                dirty = false;
            }
            if (launchWorker) {
                started = GetTickCount64();
                receipt(gpuFile,"started");
                submitGpu(gpu,presenter.Device());
                launchWorker = false;
            }
            auto pad = scripted ? readTestPad(testInput) : samplePad(window,xbox);
            const auto input = nav.Poll(pad, {}, GetTickCount());
            if (input & ghinput::Back) break;
            if (screen == Screen::Ready && passed) {
                const bool prior = chooseRun;
                if (input & (ghinput::Down | ghinput::Right)) chooseRun = true;
                else if (input & (ghinput::Up | ghinput::Left)) chooseRun = false;
                dirty = chooseRun != prior;
            }
            if (input & ghinput::Open) {
                if (screen == Screen::Ready && chooseRun) {
                    screen = Screen::Running; launchWorker = true; dirty = true;
                } else if (screen != Screen::Running) break;
            }
            Sleep(16);
        }
        gpu->StopWriting();
        if (screen == Screen::Running && !strcmp(outcome,"not-run")) receipt(gpuFile,"closed-while-running");
        ui("closed");
    }
    void Uninitialize() {}
};
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    winrt::init_apartment();
    app::CoreApplication::Run(winrt::make<View>());
    return 0;
}
