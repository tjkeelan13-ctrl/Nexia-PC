// Steam CM over WSS. One outstanding operation per connection. The launcher
// can still use the TCP transport on systems without the WinHTTP WS exports.
#pragma once
#include "cm_directory.h"
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ghdl {
class CmWebSocket {
    static constexpr size_t MaxMessage = 16 * 1024 * 1024;
    HINTERNET session = nullptr, server = nullptr, request = nullptr, socket = nullptr;
    HANDLE completed = nullptr, drained = nullptr;
    bool notifyOnClose = false;
    DWORD status = 0;
    WINHTTP_WEB_SOCKET_STATUS packet{};
    decltype(&WinHttpWebSocketCompleteUpgrade) upgrade = nullptr;
    decltype(&WinHttpWebSocketSend) writeFrame = nullptr;
    decltype(&WinHttpWebSocketReceive) readFrame = nullptr;

    static void CALLBACK notify(HINTERNET, DWORD_PTR context, DWORD event, void* info, DWORD size)
    {
        if (!context) return;
        auto& self = *reinterpret_cast<CmWebSocket*>(context);
        if (event == WINHTTP_CALLBACK_STATUS_READ_COMPLETE) {
            if (info && size == sizeof(self.packet)) self.packet = *static_cast<WINHTTP_WEB_SOCKET_STATUS*>(info);
            else event = WINHTTP_CALLBACK_STATUS_REQUEST_ERROR;
        }
        self.status = event;
        SetEvent(self.completed);
    }

    // Synchronous WebSocket receives can wait indefinitely. Use async I/O
    // with one deadline across all fragments and poll B on the calling thread.
    bool waitFor(DWORD expected, ULONGLONG deadline)
    {
        while (!cancel || !cancel()) {
            const auto now = GetTickCount64();
            if (now >= deadline) return false;
            const DWORD ms = DWORD((std::min)(deadline - now, ULONGLONG{100}));
            const auto result = WaitForSingleObject(completed, ms);
            if (result != WAIT_TIMEOUT) return result == WAIT_OBJECT_0 && status == expected;
        }
        return false;
    }

    bool handshake(const std::wstring& host)
    {
        HMODULE dll = GetModuleHandleW(L"winhttp.dll");
        if (!dll) return false;
        upgrade = reinterpret_cast<decltype(upgrade)>(GetProcAddress(dll, "WinHttpWebSocketCompleteUpgrade"));
        writeFrame = reinterpret_cast<decltype(writeFrame)>(GetProcAddress(dll, "WinHttpWebSocketSend"));
        readFrame = reinterpret_cast<decltype(readFrame)>(GetProcAddress(dll, "WinHttpWebSocketReceive"));
        const auto callback = reinterpret_cast<decltype(&WinHttpSetStatusCallback)>(
            GetProcAddress(dll, "WinHttpSetStatusCallback"));
        if (!upgrade || !writeFrame || !readFrame || !callback) return false;

        completed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        drained = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!completed || !drained) return false;
        session = WinHttpOpen(L"Nexia PC", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, WINHTTP_FLAG_ASYNC);
        if (!session || !WinHttpSetOption(session, WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT, &drained, sizeof(drained)))
            return false;
        notifyOnClose = true;
        constexpr DWORD events = WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE | WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE |
            WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE | WINHTTP_CALLBACK_STATUS_READ_COMPLETE | WINHTTP_CALLBACK_STATUS_REQUEST_ERROR;
        if (callback(session, notify, events, 0) == WINHTTP_INVALID_STATUS_CALLBACK ||
            !WinHttpSetTimeouts(session, 4000, 4000, 6000, 6000)) return false;
        server = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!server) return false;
        request = WinHttpOpenRequest(server, L"GET", L"/cmsocket/", nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        const auto context = reinterpret_cast<DWORD_PTR>(this);
        const auto deadline = GetTickCount64() + 6000;
        if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable)) ||
            !WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
            !WinHttpSendRequest(request, nullptr, 0, nullptr, 0, 0, context) ||
            !waitFor(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, deadline) ||
            !WinHttpReceiveResponse(request, nullptr) ||
            !waitFor(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, deadline)) return false;
        DWORD code = 0, bytes = sizeof(code);
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &bytes, WINHTTP_NO_HEADER_INDEX) || code != 101) return false;
        socket = upgrade(request, context);
        WinHttpCloseHandle(request);
        request = nullptr;
        return active();
    }

public:
    bool (*cancel)() = nullptr;
    CmWebSocket() = default;
    CmWebSocket(const CmWebSocket&) = delete;
    CmWebSocket& operator=(const CmWebSocket&) = delete;
    ~CmWebSocket() { close(); }

    bool active() const { return socket != nullptr; }
    void close()
    {
        // Closing the child handle cancels pending I/O. Keep the operation
        // buffer, callback context and DLL alive until all callbacks have left.
        if (socket) WinHttpCloseHandle(socket);
        if (request) WinHttpCloseHandle(request);
        if (server) WinHttpCloseHandle(server);
        if (session) WinHttpCloseHandle(session);
        if (notifyOnClose) WaitForSingleObject(drained, INFINITE);
        if (completed) CloseHandle(completed);
        if (drained) CloseHandle(drained);
        socket = request = server = session = nullptr;
        completed = drained = nullptr;
        notifyOnClose = false;
    }

    bool open(const CmEndpoint& ep)
    {
        close();
        if (!IsCmWebSocketEndpoint(ep) || (cancel && cancel())) return false;
        if (handshake(std::wstring(ep.host.begin(), ep.host.end()))) return true;
        close();
        return false;
    }

    bool send(const std::vector<uint8_t>& data)
    {
        if (!active() || data.empty() || data.size() > MaxMessage) return false;
        if (writeFrame(socket, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE,
                       const_cast<uint8_t*>(data.data()), DWORD(data.size())) == NO_ERROR &&
            waitFor(WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE, GetTickCount64() + 6000)) return true;
        close();
        return false;
    }

    bool receive(std::vector<uint8_t>& out)
    {
        out.clear();
        if (!active()) return false;
        const auto deadline = GetTickCount64() + 10000;
        uint8_t buffer[16384];
        DWORD unusedCount = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE unusedType{};
        while (GetTickCount64() < deadline) {
            if (readFrame(socket, buffer, sizeof(buffer), &unusedCount, &unusedType) != NO_ERROR ||
                !waitFor(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, deadline)) break;
            const auto count = packet.dwBytesTransferred;
            const bool final = packet.eBufferType == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE;
            if ((!final && packet.eBufferType != WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) ||
                count > sizeof(buffer) || count > MaxMessage - out.size() || (!final && !count)) break;
            out.insert(out.end(), buffer, buffer + count);
            if (final && !out.empty()) return true;
            if (final) break;
        }
        close();
        out.clear();
        return false;
    }
};
} // namespace ghdl
