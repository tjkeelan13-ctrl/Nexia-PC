#include "../corpus/downloader/cm_routes.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace ghdl;
    const std::vector<CmEndpoint> all{
        {"a","1"},{"b","2"},{"c","3"},{"d","4"},{"e","5"},
        {"one.steamserver.net","443",true},{"two.steamserver.net","443",true}};
    auto qr = CmRoutes(all, true, 0);
    assert(qr.size() == 4 && qr[0].websocket && !qr[1].websocket && qr[2].websocket);
    auto retry = CmRoutes(all, false, 1);
    assert(retry.size() == 4 && retry[0].host == "b" && retry[1].host == "two.steamserver.net");
    auto single = CmRoutes({all[0]}, true, 4);
    assert(single.size() == 1 && single.front().host == "a");
    auto fallback = CmRoutes({}, true, 0);
    assert(fallback.size() == 2 && IsCmWebSocketEndpoint(fallback.front()) && !fallback.back().websocket);
    unsigned tried = 0;
    assert(TryCmEndpoints(qr, [&](const auto& ep) { ++tried; return !ep.websocket; },
                          [] { return false; }) && tried == 2);
    std::cout << "Steam QR transport selection, failover, rotation and bootstrap passed\n";
}
