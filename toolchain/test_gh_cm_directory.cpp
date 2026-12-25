#include "../corpus/downloader/cm_directory.h"
#include <cassert>
#include <iostream>

static void TestTransportDiscovery()
{
    const auto modern = ghdl::CmDirectoryEndpoints(R"({"response":{"success":true,"serverlist":[
        {"realm":"steamglobal","type":"netfilter","endpoint":"tcp.example:27017","wtd_load":0.25},
        {"realm":"steamglobal","type":"websockets","endpoint":"CMS.STEAMSERVER.NET:443"},
        {"type":"websockets","endpoint":"cms.steamserver.net:443"},
        {"type":"websockets","endpoint":"other.steampowered.com:443"},
        {"type":"netfilter","endpoint":"TCP.EXAMPLE:27017"},
        {"realm":"other","type":"websockets","endpoint":"skip.steamserver.net:443"},
        {"realm":"other","type":"netfilter","endpoint":"skip.example:27017"},
        {"type":"unknown","endpoint":"skip.example:1234"},
        {"type":"websockets","endpoint":"ws.steamserver.net:27019"},
        {"type":"websockets","endpoint":"ws.steamserver.net.example:443"},
        {"type":"netfilter"}, {"type":"netfilter","endpoint":12}, null, "not-a-server:1"
    ]}})");
    assert(modern.size() == 3);
    assert(!modern[0].websocket && modern[0].host == "tcp.example" && modern[0].port == "27017");
    assert(modern[1].websocket && modern[1].host == "cms.steamserver.net" && modern[1].port == "443");
    assert(modern[2].websocket && modern[2].host == "other.steampowered.com");
    assert(ghdl::IsCmWebSocketEndpoint(modern[1]) && ghdl::IsCmWebSocketEndpoint(modern[2]));
    assert(ghdl::CmDirectoryEndpoints(R"({"response":{"success":1,"serverlist":[
        {"type":"netfilter","endpoint":"tcp.example:27018"}]}})").size() == 1);
    for (auto status : {"false","0","2","null","\"true\"","\"1\""}) {
        const std::string body = std::string(R"({"response":{"success":)") + status +
            R"(,"serverlist":[{"type":"netfilter","endpoint":"tcp.example:27017"}]}})";
        assert(ghdl::CmDirectoryEndpoints(body).empty());
    }
    assert(ghdl::CmDirectoryEndpoints(R"({"response":{"success":true,"result":2,"serverlist":[
        {"type":"netfilter","endpoint":"tcp.example:27018"}]}})").empty());

    // A legacy TCP list can run to hundreds of entries. It must not crowd out
    // the separate list of secure WebSocket candidates.
    std::string legacy = R"({"response":{"result":1,"serverlist":[)";
    for (unsigned i = 0; i < 160; ++i) {
        if (i) legacy += ',';
        legacy += "\"tcp" + std::to_string(i) + ".example:27017\"";
    }
    legacy += R"(],"serverlist_websockets":["valid.steamserver.net:443","invalid.example:443",
        "valid.steamserver.net:443","other.steamserver.net:27019"]}})";
    const auto old = ghdl::CmDirectoryEndpoints(legacy);
    assert(old.size() == 65 && old.back().websocket && old.back().host == "valid.steamserver.net");
    assert(ghdl::CmDirectoryEndpoints(R"({"response":{"serverlist_websockets":["ws.steamserver.net:443"]}})").empty());
    assert(!ghdl::IsCmWebSocketEndpoint({"ws.steamserver.net", "443"}));
    assert(!ghdl::IsCmWebSocketEndpoint({"ws.steamserver.net", "80", true}));
    for (auto host : {"steamserver.net", ".steamserver.net", "evilsteamserver.net", "bad..steamserver.net",
                      "x@ws.steampowered.com", "x-.steamserver.net", "ws.steampowered.com.example",
                      "ws.steamserver.net/other", "192.0.2.1", "[2001:db8::1]"})
        assert(!ghdl::IsCmWebSocketEndpoint({host,"443",true}));
}

int main()
{
    TestTransportDiscovery();
    const auto endpoints = ghdl::CmDirectoryEndpoints(R"({"response":{"result":1,
        "serverlist_websockets":["ignore:443"],"serverlist":[null,"bad","a:-1",
        "a:0","a:66000","a:1/path","a:1","a:01","[2001:db8::1]:27017","next.example:27018"]}})");
    assert(endpoints.size() == 3);
    assert(endpoints[1].host == "2001:db8::1" && endpoints[1].port == "27017");
    assert(ghdl::CmDirectoryEndpoints(R"({"response":{"result":2,"serverlist":["a:1"]}})").empty());
    assert(ghdl::CmDirectoryEndpoints("{").empty());
    assert(ghdl::CmDirectoryEndpoints(std::string(ghdl::CmDirectoryLimit + 1, ' ')).empty());

    unsigned calls = 0;
    auto noCancel = [] { return false; };
    auto connect = [&](const ghdl::CmEndpoint& ep) { ++calls; return ep.host == "next.example"; };
    assert(ghdl::TryCmEndpoints(endpoints, connect, noCancel) && calls == 3);
    calls = 0;
    assert(!ghdl::TryCmEndpoints(endpoints, connect, [&] { return calls == 1; }) && calls == 1);
    unsigned failed = 0;
    const std::vector<ghdl::CmEndpoint> many(12, {"unavailable.example","1"});
    assert(!ghdl::TryCmEndpoints(many, [&](const auto&) { ++failed; return false; }, noCancel));
    assert(failed == 4);
    std::cout << "Steam directory parsing, connection failover, cancellation and retry limit passed\n";
}
