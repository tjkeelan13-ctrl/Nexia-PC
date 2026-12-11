#include "../corpus/downloader/cm_directory.h"
#include <cassert>
#include <iostream>

int main()
{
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
