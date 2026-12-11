// Exercise the same page loop as the Xbox launcher with real VA and file I/O.
#define GH_NEXIA_CRASH_COLLECTION_TEST
#include "gh_memory_report.h"
#include "gh_memory_experiment_menu.h"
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

static void CheckFieldSharing(const Result& measurement)
{
    using namespace ghmemreport;
    auto body = Json(measurement);
    const auto legacy = ParseResult(body);
    assert(legacy && Json(*legacy) == body);
    body.pop_back();
    auto invalid = body;
    invalid.insert(1, R"("notes":"unexpected",)");
    assert(!ParseResult(invalid));
    invalid = body;
    invalid.replace(invalid.find("verified"), 8, "writing");
    assert(!ParseResult(invalid));
    invalid = body;
    invalid.insert(invalid.find(std::to_string(measurement.target)), "-");
    assert(!ParseResult(invalid));
    auto bad = measurement;
    --bad.verified;
    assert(!ParseResult(Json(bad)));

    constexpr uint64_t saved = 500, now = 550, originalVersion = 0x100020019;
    const std::string id = "00000000-0000-4000-8000-000000000001";
    const std::string other = "00000000-0000-4000-8000-000000000002";
    Journal journal;
    auto* row = journal.Observe(saved, body, id, now, originalVersion);
    assert(row && journal.Observe(saved, body, other, now, originalVersion + 1) == row);
    assert(!row->Eligible(0, now, false) && !row->Eligible(saved + 1, now, false));
    assert(!journal.Begin(*row, saved, now, false, [] { return false; }) && !row->attempts);
    assert(journal.Begin(*row, saved, now, false, [] { return true; }));
    assert(!Journal::Finish(*row, 201, other) && !Journal::Finish(*row, 503, id));
    Journal restored;
    assert(restored.Restore(journal.Encode()));
    row = restored.Find(id);
    assert(row && row->version == originalVersion && row->body == body);
    assert(restored.Begin(*row, saved, now + 1, false, [] { return true; }));
    assert(!row->Eligible(saved, now + 2, false));
    assert(row->Eligible(0, now + 2, true) && !row->Eligible(0, now + SendWindow, true));
    assert(restored.Begin(*row, 0, now + 2, true, [] { return true; }));
    assert(Journal::Finish(*row, 200, id) && !row->Eligible(saved, now + 2, true));
    assert(journal.Restore(restored.Encode()) && journal.Find(id)->sent);
    for (const unsigned status : {404u, 410u}) {
        auto retired = *row;
        retired.sent = false;
        assert(Journal::Finish(retired, status, "") && retired.retired);
        assert(!retired.Eligible(saved, now + 2, true));
    }
    assert(!journal.Restore("damaged journal") && journal.Find(id)->sent);

    Journal pair;
    Result sample;
    sample.state = State::Cancelled;
    sample.target = QuickBytes;
    auto quickBody = Json(sample);
    quickBody.pop_back();
    auto* quick = pair.Observe(saved, quickBody, id, now, originalVersion);
    assert(quick && pair.Begin(*quick, 0, now, true, [] { return true; }));
    assert(Journal::Finish(*quick, 201, id));
    sample.target = FullBytes;
    auto fullBody = Json(sample);
    fullBody.pop_back();
    for (unsigned i = 1; i <= Slots + 2; ++i) {
        auto runId = id;
        runId[0] = "0123456789abcdef"[i];
        auto* full = pair.Observe(saved+i, fullBody, runId, now+i, originalVersion);
        assert(full && pair.Begin(*full, 0, now+i, true, [] { return true; }));
        assert(Journal::Finish(*full, 201, runId));
    }
    // Repeated full runs must not evict the latest quick receipt.
    assert(pair.rows.size() == Slots && pair.Latest(QuickBytes)->id == id);
    assert(pair.Restore(pair.Encode()) && pair.Latest(QuickBytes)->sent && pair.Latest(FullBytes)->sent);

    Journal local;
    auto* localQuick = local.Observe(saved, quickBody, id, now, originalVersion);
    assert(localQuick && local.Observe(saved+1, quickBody, other, now, originalVersion, id));
    assert(local.rows.size() == 1 && !local.Find(id) && local.Latest(QuickBytes)->id == other);
    assert(local.Begin(*local.Latest(QuickBytes), 0, now, true, [] { return true; }));
    // An attempted result retains its original identity for a receipt retry.
    assert(local.Observe(saved+2, quickBody, id, now, originalVersion, other));
    assert(local.rows.size() == 2 && local.Find(other)->attempts == 1);
}

int main(int argc, char** argv)
{
    TestMenu menu;
    assert(menu.Input(ghinput::A, 0) == QuickBytes);
    assert(menu.Input(ghinput::DpadRight, 0) == 0 && menu.target == FullBytes);
    assert(menu.Input(ghinput::A, 0) == FullBytes);
    assert(menu.Input(0, 1) == 0 && menu.target == QuickBytes);
    assert(menu.Input(0, -1) == 0 && menu.target == FullBytes);
    assert(menu.Input(ghinput::DpadLeft, 0) == 0 && menu.target == QuickBytes);
    assert(menu.Input(ghinput::X, 0) == FullBytes);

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
    CheckFieldSharing(r);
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
