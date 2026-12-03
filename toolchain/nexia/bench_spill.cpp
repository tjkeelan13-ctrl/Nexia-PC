// Linux host-only benchmark for the Nexia PC experimental spill codec.
#include "gh_spill_codec.h"
#include "gh_spill_layout.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <unistd.h>

using Clock = std::chrono::steady_clock;
using Duration = Clock::duration;

constexpr size_t kSlotStride = ghlz4::kMaxBlock;
constexpr size_t kHotRestores = 4;

class SpillFile {
public:
    explicit SpillFile(const std::filesystem::path& directory)
    {
        std::string name = (directory / "nexia-spill-XXXXXX").string();
        fd_ = mkstemp(name.data());
        if (fd_ == -1) throw std::system_error(errno, std::generic_category(), "create spill file");
        if (unlink(name.c_str()) == -1) {
            const int error = errno;
            close(fd_);
            throw std::system_error(error, std::generic_category(), "unlink spill file");
        }
    }

    SpillFile(const SpillFile&) = delete;
    SpillFile& operator=(const SpillFile&) = delete;
    ~SpillFile() { close(fd_); }

    void Write(size_t slot, std::span<const uint8_t> bytes) const
    {
        size_t done = 0;
        while (done < bytes.size()) {
            const ssize_t n = pwrite(fd_, bytes.data() + done, bytes.size() - done, Offset(slot, done));
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) throw std::system_error(errno, std::generic_category(), "spill write");
            if (!n) throw std::runtime_error("spill write made no progress");
            done += static_cast<size_t>(n);
        }
    }

    bool Read(size_t slot, std::span<uint8_t> bytes) const
    {
        size_t done = 0;
        while (done < bytes.size()) {
            const ssize_t n = pread(fd_, bytes.data() + done, bytes.size() - done, Offset(slot, done));
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) throw std::system_error(errno, std::generic_category(), "spill read");
            if (!n) return false;
            done += static_cast<size_t>(n);
        }
        return true;
    }

    void Sync() const
    {
        int result;
        do { result = fdatasync(fd_); } while (result == -1 && errno == EINTR);
        if (result == -1) throw std::system_error(errno, std::generic_category(), "sync spill file");
    }

private:
    static off_t Offset(size_t slot, size_t done)
    {
        constexpr ghspill::SlotLayout layout{kSlotStride};
        return static_cast<off_t>(layout.FileOffset(static_cast<uint32_t>(slot)) + done);
    }
    int fd_;
};

struct Fixture {
    size_t bytes;
    bool hot;
    bool compressible;
};

constexpr Fixture kFixtures[] = {
    {kSlotStride, true, true},       {kSlotStride, true, false},
    {kSlotStride, false, true},      {kSlotStride, false, false},
    {16 * 1024, true, true},          {16 * 1024, false, true},
    {12'345, false, false},           {4096, false, true},
};

void FillPage(std::span<uint8_t> page, size_t slot, size_t generation)
{
    uint32_t state = static_cast<uint32_t>(slot + 1) ^ (0x9e3779b9u * static_cast<uint32_t>(generation + 1));
    const size_t prefix = kFixtures[slot % std::size(kFixtures)].compressible && page.size() > 256
                              ? 256 : page.size();
    for (size_t i = 0; i < prefix; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        page[i] = static_cast<uint8_t>(state);
    }
    for (size_t i = prefix; i < page.size(); ++i)
        page[i] = page[i % prefix];
}

struct Record {
    ghspill::Encoding encoding;
    size_t payloadBytes;
    size_t transferBytes;
};

struct Totals {
    uint64_t writes = 0, compressed = 0, hotRestores = 0, coldRestores = 0;
    uint64_t logicalWrites = 0, logicalReads = 0, writeBytes = 0, hotReadBytes = 0, coldReadBytes = 0;
    Duration prepare{}, write{}, sync{}, read{}, restore{};
    Duration WorkTime() const { return prepare + write + sync + read + restore; }
};

Totals Run(const std::filesystem::path& directory, size_t slots, size_t rounds, bool lz4)
{
    SpillFile file(directory);
    std::vector<Record> records(slots);
    std::vector<uint8_t> page(kSlotStride), io(kSlotStride), restored(kSlotStride);
    std::vector<size_t> order(slots);
    std::iota(order.begin(), order.end(), size_t{0});
    std::mt19937 random(1647123);
    ghlz4::EncodeWorkspace workspace;
    Totals result;

    for (size_t generation = 0; generation < rounds; ++generation) {
        for (size_t slot = 0; slot < slots; ++slot) {
            auto source = std::span(page).first(kFixtures[slot % std::size(kFixtures)].bytes);
            FillPage(source, slot, generation);
            const auto beforePrepare = Clock::now();
            const auto block = lz4 ? ghspill::PrepareBlock(source, io, workspace)
                                   : ghspill::Block{ghspill::Encoding::Raw, source.size(), source};
            const auto beforeWrite = Clock::now();
            file.Write(slot, block.transfer);
            result.write += Clock::now() - beforeWrite;
            result.prepare += beforeWrite - beforePrepare;
            records[slot] = {block.encoding, block.payloadBytes, block.transfer.size()};
            ++result.writes;
            if (block.encoding == ghspill::Encoding::Lz4) ++result.compressed;
            result.logicalWrites += source.size();
            result.writeBytes += block.transfer.size();
        }
        const auto beforeSync = Clock::now();
        file.Sync();
        result.sync += Clock::now() - beforeSync;

        std::shuffle(order.begin(), order.end(), random);
        for (size_t pass = 0; pass < kHotRestores; ++pass) {
            for (const size_t slot : order) {
                const auto& fixture = kFixtures[slot % std::size(kFixtures)];
                if (pass && !fixture.hot) continue;
                const auto& record = records[slot];
                const auto data = std::span(io).first(record.transferBytes);
                auto target = std::span(restored).first(fixture.bytes);
                const auto beforeRead = Clock::now();
                if (!file.Read(slot, data)) throw std::runtime_error("short spill read");
                const auto beforeRestore = Clock::now();
                const bool valid = ghspill::RestoreBlock({record.encoding, record.payloadBytes, data}, target);
                result.restore += Clock::now() - beforeRestore;
                result.read += beforeRestore - beforeRead;

                auto expected = std::span(page).first(target.size());
                FillPage(expected, slot, generation);
                if (!valid || !std::equal(expected.begin(), expected.end(), target.begin()))
                    throw std::runtime_error("invalid restore at slot " + std::to_string(slot) +
                                             ", generation " + std::to_string(generation));
                if (fixture.hot) {
                    ++result.hotRestores;
                    result.hotReadBytes += data.size();
                } else {
                    ++result.coldRestores;
                    result.coldReadBytes += data.size();
                }
                result.logicalReads += target.size();
            }
        }
    }
    return result;
}

void CheckIO(const std::filesystem::path& directory)
{
    SpillFile file(directory);
    std::vector<uint8_t> full(kSlotStride, 0x57), tail(4096, 0x29), restored(kSlotStride);
    file.Write(0, full);
    file.Write(1, tail);
    if (!file.Read(0, restored) || restored != full)
        throw std::runtime_error("partial-slot write overlapped the previous slot");
    if (file.Read(1, restored)) throw std::runtime_error("accepted a short spill read");
    auto restoredTail = std::span(restored).first(tail.size());
    if (!file.Read(1, restoredTail) || !std::equal(tail.begin(), tail.end(), restoredTail.begin()))
        throw std::runtime_error("partial slot round trip failed");
}

double Milliseconds(Duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

void Report(const char* name, const Totals& totals)
{
    const auto value = [](uint64_t n) { return static_cast<unsigned long long>(n); };
    std::printf("%s  writes=%llu compressed=%llu hot_restores=%llu cold_restores=%llu\n", name,
                value(totals.writes), value(totals.compressed), value(totals.hotRestores), value(totals.coldRestores));
    std::printf("  bytes  logical_write=%llu logical_read=%llu write=%llu hot_read=%llu cold_read=%llu\n",
                value(totals.logicalWrites), value(totals.logicalReads), value(totals.writeBytes),
                value(totals.hotReadBytes), value(totals.coldReadBytes));
    std::printf("  ms     prepare=%.3f write=%.3f sync=%.3f read=%.3f restore=%.3f work=%.3f\n",
                Milliseconds(totals.prepare), Milliseconds(totals.write), Milliseconds(totals.sync),
                Milliseconds(totals.read), Milliseconds(totals.restore), Milliseconds(totals.WorkTime()));
}

size_t ReadCount(std::string_view value, size_t min, size_t max)
{
    size_t n = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), n);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || n < min || n > max)
        throw std::invalid_argument("count out of range: " + std::string(value));
    return n;
}

int main(int argc, char** argv)
try {
    size_t slots = 256, rounds = 3;
    auto directory = std::filesystem::temp_directory_path();
    bool lz4First = false, selfCheck = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--lz4-first") lz4First = true;
        else if (arg == "--self-check") selfCheck = true;
        else if (arg == "--help") {
            std::puts("bench-spill.sh [--slots 8..4096] [--rounds 1..20] [--directory PATH] [--lz4-first] [--self-check]");
            return 0;
        } else if (i + 1 < argc && arg == "--slots") slots = ReadCount(argv[++i], 8, 4096);
        else if (i + 1 < argc && arg == "--rounds") rounds = ReadCount(argv[++i], 1, 20);
        else if (i + 1 < argc && arg == "--directory") directory = argv[++i];
        else throw std::invalid_argument("invalid or incomplete option: " + std::string(arg));
    }
    if (selfCheck) {
        CheckIO(directory);
        slots = std::size(kFixtures);
        rounds = 1;
    }
    std::printf("Buffered Linux file I/O, data sync after each write pass, slots=%zu rounds=%zu first=%s\n",
                slots, rounds, lz4First ? "LZ4" : "raw");
    const Totals first = Run(directory, slots, rounds, lz4First);
    const Totals second = Run(directory, slots, rounds, !lz4First);
    const Totals& raw = lz4First ? second : first;
    const Totals& lz4 = lz4First ? first : second;
    if (raw.logicalWrites != lz4.logicalWrites || raw.logicalReads != lz4.logicalReads ||
        raw.hotRestores != lz4.hotRestores || raw.coldRestores != lz4.coldRestores ||
        raw.writes != lz4.writes || raw.compressed || !lz4.compressed || lz4.compressed == lz4.writes ||
        lz4.writeBytes >= raw.writeBytes || lz4.hotReadBytes >= raw.hotReadBytes ||
        lz4.coldReadBytes >= raw.coldReadBytes)
        throw std::runtime_error("unexpected A/B workload or transfer counts");
    Report("Raw", raw);
    Report("LZ4", lz4);
    const uint64_t rawReads = raw.hotReadBytes + raw.coldReadBytes;
    const uint64_t lz4Reads = lz4.hotReadBytes + lz4.coldReadBytes;
    std::printf("LZ4 as %% of raw  write=%.1f read=%.1f work=%.1f\n",
                100.0 * lz4.writeBytes / raw.writeBytes,
                100.0 * lz4Reads / rawReads,
                100.0 * Milliseconds(lz4.WorkTime()) / Milliseconds(raw.WorkTime()));
    std::puts("All restores verified byte-for-byte");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Spill benchmark failed: %s\n", error.what());
    return 1;
}
