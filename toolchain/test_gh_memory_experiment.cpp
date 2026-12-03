// Exercise the same page loop as the Xbox launcher with real VA and file I/O.
#include "gh_memory_experiment.h"
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <sys/mman.h>
#include <unistd.h>

using namespace ghmemexp;
class Storage {
public:
    uint8_t* base;
    const size_t size;
    FILE* file = nullptr;
    bool failWrite = false, failRead = false, corrupt = false, failFlush = false;
    size_t current = 0, maxCommit = 0;
    explicit Storage(size_t length) : size(length)
    {
        base = static_cast<uint8_t*>(mmap(nullptr, length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        if (base == MAP_FAILED) throw std::runtime_error("reserve failed");
        file = std::tmpfile();
        if (!file) { munmap(base, size); throw std::runtime_error("create temporary file failed"); }
    }
    ~Storage() { fclose(file); munmap(base, size); }
    uint8_t* Commit(uint64_t off, size_t count) {
        assert(off + count <= size && current == 0);
        if (mprotect(base + off, count, PROT_READ | PROT_WRITE)) return nullptr;
        current = count;
        maxCommit = std::max(current, maxCommit);
        return base + off;
    }
    bool Decommit(uint64_t off, size_t count) {
        assert(current == count);
        if (madvise(base + off, count, MADV_DONTNEED) || mprotect(base + off, count, PROT_NONE)) return false;
        current = 0;
        return true;
    }
    bool Write(uint64_t off, std::span<const uint8_t> data) {
        return !failWrite && pwrite(fileno(file), data.data(), data.size(), off) == static_cast<ssize_t>(data.size());
    }
    bool Read(uint64_t off, std::span<uint8_t> data) {
        if (failRead || pread(fileno(file), data.data(), data.size(), off) != static_cast<ssize_t>(data.size())) return false;
        if (corrupt) data[0] ^= 0xff;
        return true;
    }
    bool Flush() { return !failFlush && fdatasync(fileno(file)) == 0; }
};

int main(int argc, char** argv)
{
    const uint64_t target = argc == 1 ? QuickBytes : FullBytes;
    if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != "--full")) return 2;
    auto free = std::filesystem::space(std::filesystem::temp_directory_path()).available;
    if (free < BackingLimit(target) + StorageReserve) throw std::runtime_error("insufficient temp volume space");
    auto proceed = [](Result& r, bool) { return r.state; };
    Storage volume(target);
    auto r = Run(target, volume, proceed);
    assert(r.state == State::Verified && r.verified == target && r.evicted == target);
    assert(volume.maxCommit == WindowBytes && r.peakCommitted == volume.maxCommit && volume.current == 0);
    assert(r.read == r.written && r.written <= BackingLimit(target));
    assert(r.rawPages == target / WindowBytes && r.lz4Pages == target / PageBytes - r.rawPages);
    assert(r.written == r.rawPages * PageBytes + r.lz4Pages * ghspill::kDefaultAlignment);
    std::fputs(Json(r).c_str(), stdout);
    if (argc == 2) return 0;

    for (int flag = 0; flag < 4; ++flag) {
        Storage bad(WindowBytes);
        bad.failWrite = flag == 0;
        bad.failRead = flag == 1;
        bad.corrupt = flag == 2;
        bad.failFlush = flag == 3;
        const auto failure = Run(WindowBytes, bad, proceed);
        const State expected[] = {State::Write, State::Read, State::Integrity, State::Write};
        assert(failure.state == expected[flag] && !failure.verified);
        if (bad.failWrite) assert(!failure.evicted);
    }
    assert(Run(1, volume, proceed).state == State::Invalid);
    assert(Run(FullBytes + WindowBytes, volume, proceed).state == State::Invalid);
    auto cancel = [](Result& r, bool) { return r.evicted == WindowBytes ? State::Cancelled : r.state; };
    assert(Run(2 * WindowBytes, volume, cancel).state == State::Cancelled);
    std::puts("Bounded VA, raw/LZ4 spill, shuffled restore, corruption, cancellation and I/O failures passed");
}
