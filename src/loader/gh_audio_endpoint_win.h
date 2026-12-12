#pragma once
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <winrt/base.h>

namespace ghaudioendpoint {
// Some implementations expose a default endpoint and accept XAudio2 buffers
// even when opening the underlying render stream fails. Probe shared mode
// without starting a stream. On platforms without this optional API, keep
// using XAudio2's own endpoint selection.
inline bool Unavailable() {
    winrt::com_ptr<IMMDeviceEnumerator> devices;
    winrt::com_ptr<IMMDevice> endpoint;
    winrt::com_ptr<IAudioClient> client;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IMMDeviceEnumerator), devices.put_void());
    if (FAILED(hr)) return false;
    hr = devices->GetDefaultAudioEndpoint(eRender, eConsole, endpoint.put());
    if (SUCCEEDED(hr))
        hr = endpoint->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, client.put_void());
    WAVEFORMATEX* format = nullptr;
    if (SUCCEEDED(hr)) hr = client->GetMixFormat(&format);
    if (SUCCEEDED(hr) && format)
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 300000, 0, format, nullptr);
    CoTaskMemFree(format);
    return hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == AUDCLNT_E_DEVICE_INVALIDATED ||
           hr == AUDCLNT_E_RESOURCES_INVALIDATED || hr == AUDCLNT_E_ENDPOINT_CREATE_FAILED ||
           hr == AUDCLNT_E_SERVICE_NOT_RUNNING || hr == AUDCLNT_E_DEVICE_IN_USE;
}
} // namespace ghaudioendpoint
