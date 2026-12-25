// One Windows qualification run. No user data, account, approval or token
// polling. A challenge is checked in memory only. Never emit its contents.
#include "../corpus/addons/steam/steam_addon.cpp"
#include <cstdio>

int main()
{
    using namespace ghdl;
    for (unsigned attempt = 0; attempt != 2; ++attempt) {
        CmClient client;
        CmConnectionCleanup close{client};
        if (!client.connect_and_secure(true, attempt)) {
            puts(client.directoryUnavailable ? "No directory or bootstrap connection" : "No secure connection");
            return 1;
        }
        puts(client.directoryUnavailable ? "Bootstrap connected" : "Directory connected");
        puts(client.directQr ? "Secure WebSocket" : "Secure TCP");
        if (!client.directQr && !client.login_anon()) {
            printf("Anonymous session failed (%d)\n", int(client.logonResult));
            if (client.logonResult == 84) break;
            continue;
        }
        CmClient::QrSession q;
        const int result = client.qr_begin(GH_PRODUCT_DEVICE, q);
        if (result != 1) {
            printf("QR request failed (%d)\n", result);
            if (result == 84) break;
            continue;
        }
        std::vector<uint8_t> image;
        int size = 0;
        const bool ok = QrMatrix(q.url, image, size) && size > 0 && size <= 177 &&
                        image.size() == size_t(size * size);
        Scrub(q.url);
        if (!q.request_id.empty()) SecureZeroMemory(q.request_id.data(), q.request_id.size());
        if (!image.empty()) SecureZeroMemory(image.data(), image.size());
        if (!ok) return 2;
        puts("Steam supplied a challenge and the QR image passed the launcher size check");
        return 0;
    }
    return 3;
}
