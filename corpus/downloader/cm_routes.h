// Select a small, mixed set of Steam transports. A directory can list dozens
// of TCP endpoints before the first WebSocket, or the other way around.
#pragma once
#include "cm_directory.h"

namespace ghdl {
inline std::vector<CmEndpoint> CmRoutes(const std::vector<CmEndpoint>& directory,
                                        bool preferWebSocket, unsigned round)
{
    std::vector<CmEndpoint> tcp, tls, routes;
    for (const auto& ep : directory) (ep.websocket ? tls : tcp).push_back(ep);
    // SteamKit's public bootstrap addresses are only used when both directory
    // reads fail. Use the same server verification as for advertised peers.
    if (tcp.empty() && tls.empty()) {
        tls.push_back({"cmp1-sea1.steamserver.net", "443", true});
        tcp.push_back({"ext1-sea1.steamserver.net", "27017"});
    }
    const auto add = [&](const auto& list, size_t i) {
        if (i < list.size() && routes.size() < 4)
            routes.push_back(list[(round + i) % list.size()]);
    };
    for (size_t i = 0; i < 4; ++i) {
        add(preferWebSocket ? tls : tcp, i);
        add(preferWebSocket ? tcp : tls, i);
    }
    return routes;
}
} // namespace ghdl
