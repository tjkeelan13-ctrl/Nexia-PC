#include "gh_diagnostics.h"
#include "gh_nexia_config.h"

#include <fstream>
#include <thread>

int main(int argc, char** argv)
{
    if (argc != 3) return 1;
    if (!ghnexia::OptedIn("1") || !ghnexia::OptedIn(" 1\r\n") ||
        ghnexia::OptedIn("") || ghnexia::OptedIn("0") || ghnexia::OptedIn("true") ||
        ghnexia::OptedIn("bad 1") || ghnexia::OptedIn("01") ||
        ghnexia::OptedIn(std::string_view("1\0", 2))) return 1;
    ghdiag::Counters counters;
    const auto write = [&](const char* path, uint64_t version) {
        const std::string zip = counters.ExportZip(version);
        std::ofstream stream(path, std::ios::binary);
        return static_cast<bool>(stream.write(zip.data(), static_cast<std::streamsize>(zip.size())));
    };
    if (!write(argv[1], 0)) return 1;

    for (size_t i = 0; i < ghdiag::kCauses.size(); ++i)
        counters.Record(static_cast<ghdiag::Cause>(i));
    counters.Record(ghdiag::Cause::Count);
    counters.Record(static_cast<ghdiag::Cause>(-1));
    std::array<std::thread, 4> producers;
    for (auto& producer : producers) {
        producer = std::thread([&] {
            for (int i = 0; i < 500; ++i)
                counters.Record(ghdiag::Cause::DeviceRemoved);
        });
    }
    for (auto& producer : producers) producer.join();
    return write(argv[2], 0x0001000200030004ULL) ? 0 : 1;
}
