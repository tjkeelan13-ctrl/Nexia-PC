// Native Windows: exact Xbox backend uses its own unique, temporary backing file.
#include "gh_memory_experiment_win.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
int wmain(int argc, wchar_t** argv)
{
    using namespace ghmemexp;
    namespace fs = std::filesystem;
    assert(argc == 2);
    fs::path root(argv[1]);
    assert(fs::create_directory(root));
    Result r;
    {
        ConsoleStorage io(root.wstring());
        assert(io.Open(FullBytes) == State::Writing);
        bool visitedHigh = false;
        r = Run(FullBytes, io, [&](Result& sample, bool resident) {
            if (resident && sample.state == State::Reading && sample.verified == WindowBytes) visitedHigh = true;
            return sample.state;
        });
        assert(visitedHigh && r.state == State::Verified && r.verified == FullBytes && r.evicted == FullBytes);
        assert(r.peakCommitted == WindowBytes && r.written == r.read && r.written <= BackingLimit(FullBytes));
        assert(r.rawPages == FullBytes / WindowBytes && r.lz4Pages == FullBytes / PageBytes - r.rawPages);
    }
    assert(fs::is_empty(root) && fs::remove(root));
    std::fputs(Json(r).c_str(), stdout);
}
