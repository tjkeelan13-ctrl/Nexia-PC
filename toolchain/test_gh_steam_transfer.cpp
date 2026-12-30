// Offline Windows end-to-end test. The origin serves encrypted, generated ZIP chunks on loopback.
#include "cm_downloader.h"
#include "../src/loader/gh_background_download.h"
#include <future>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>

using namespace ghdl;

static void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

static Bytes read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    require(input.is_open(), "cannot read fixture file");
    return Bytes(std::istreambuf_iterator<char>(input), {});
}

static void write_file(const std::string& path, const Bytes& data) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(data.data()), data.size());
    require(output.good(), "cannot write fixture file");
}

static Bytes digest(const Bytes& data) {
    Bytes result(20);
    require(sha1_hash(data, result.data()), "SHA-1 fixture generation failed");
    return result;
}

static int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Sample {
    Bytes plain;
    Chunk chunk;
};

struct Origin {
    INTERNET_PORT port;
    const Bytes key = Bytes(32, 0x61); // test data, generated independently of any account
    std::array<Sample, 4> samples;
    std::wstring scenario;
    std::array<std::atomic<unsigned>, 4> requests{};
    std::atomic<bool> fetching{false};
    std::atomic<bool> unexpectedRequest{false};
    std::atomic<int64_t> firstGetNs{0};
    std::atomic<uint64_t> wireBytes{0};

    explicit Origin(INTERNET_PORT port) : port(port) {
        for (size_t i = 0; i < samples.size(); ++i) loadSample(i, std::to_string(i));
    }

    void loadSample(size_t i, const std::string& stem) {
        const Bytes iv(16, 0x17);
        auto& sample = samples[i];
        sample.plain = read_file(stem + ".raw");
        const auto archive = read_file(stem + ".zip");
        Bytes mismatched;
        require(!unzip_first(archive, mismatched, static_cast<uint32_t>(sample.plain.size() - 1)),
                "accepted ZIP with a different declared output size");
        Bytes wrappedIv, body;
        require(aes256(key.data(), 0, true, nullptr, iv, wrappedIv), "cannot encode test IV");
        require(aes256(key.data(), 1, true, iv.data(), pkcs7_pad(archive), body), "cannot encode test data");
        wrappedIv.insert(wrappedIv.end(), body.begin(), body.end());
        write_file(std::to_string(i) + ".chunk", wrappedIv);
        sample.chunk.sha = digest(sample.plain);
        sample.chunk.cb_original = static_cast<uint32_t>(sample.plain.size());
        sample.chunk.cb_compressed = static_cast<uint32_t>(wrappedIv.size());
    }

    void begin(const wchar_t* name) {
        scenario = name;
        fetching = false;
        firstGetNs = 0;
        wireBytes = 0;
        for (auto& count : requests) count = 0;
    }

    void expect(std::array<unsigned, 4> expected) const {
        require(!unexpectedRequest, "requested a chunk outside the generated manifest");
        for (size_t i = 0; i < expected.size(); ++i)
            require(requests[i] == expected[i], "unexpected per-chunk request count");
    }
};

struct HttpHandle {
    HINTERNET value;
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};

static Bytes fetch(void* context, size_t, uint32_t, const Chunk& chunk, size_t cap,
                   const std::atomic<bool>& stop) {
    auto& origin = *static_cast<Origin*>(context);
    size_t i = 0;
    while (i < origin.samples.size() && chunk.sha != origin.samples[i].chunk.sha) ++i;
    if (i == origin.samples.size()) { origin.unexpectedRequest = true; return {}; }
    ++origin.requests[i];
    origin.fetching = true;

    HttpHandle session{WinHttpOpen(L"Nexia transfer fixture", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 3000, 3000, 5000, 8000)) return {};
    HttpHandle peer{WinHttpConnect(session.value, L"127.0.0.1", origin.port, 0)};
    if (!peer.value) return {};
    const auto path = L"/" + origin.scenario + L"/" + std::to_wstring(i);
    HttpHandle request{WinHttpOpenRequest(peer.value, L"GET", path.c_str(), nullptr, nullptr, nullptr, 0)};
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    int64_t unset = 0;
    origin.firstGetNs.compare_exchange_strong(unset, now_ns());
    if (!request.value ||
        !WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
        !WinHttpSendRequest(request.value, nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) return {};
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, 0) || status != 200) return {};
    TransferMetrics metrics(GetTickCount64());
    WinHttpCdnTransport transport{false, cap, &stop, &metrics};
    auto bytes = transport.readBody(request.value);
    origin.wireBytes += metrics.Read(GetTickCount64()).networkBytes;
    return bytes;
}

struct Download {
    ChunkPipeline pipeline;
    TransferMetrics metrics{GetTickCount64()};
    RepairCtx repair;
    int files = 0, chunks = 0, failures = 0;
    unsigned long long bytes = 0;
    bool full = false;

    Download(Origin& origin, int fileCount, int chunkCount) {
        repair.pipeline = &pipeline;
        repair.metrics = &metrics;
        repair.fetchChunk = fetch;
        repair.fetchContext = &origin;
        repair.key = &origin.key;
        repair.totalFiles = fileCount;
        repair.totalChunks = chunkCount;
        repair.nfiles = &files;
        repair.nchunks = &chunks;
        repair.failures = &failures;
        repair.totbytes = &bytes;
        repair.disk_full = &full;
    }
};

static FileEntry make_entry(const std::vector<Sample>& samples, const std::string& name) {
    FileEntry entry;
    entry.name = name;
    Bytes all;
    for (const auto& sample : samples) {
        Chunk chunk = sample.chunk;
        chunk.offset = all.size();
        entry.chunks.push_back(chunk);
        all.insert(all.end(), sample.plain.begin(), sample.plain.end());
    }
    entry.size = all.size();
    entry.sha_content = digest(all);
    return entry;
}

static Origin* cancelOrigin = nullptr;
static int check_cancel() { return cancelOrigin && cancelOrigin->fetching.load(); }

static void exercise_file(Origin& origin) {
    const auto entry = make_entry({origin.samples.begin(), origin.samples.end()}, "game.bin");
    Bytes expected;
    for (const auto& sample : origin.samples)
        expected.insert(expected.end(), sample.plain.begin(), sample.plain.end());

    auto run = [&](const wchar_t* name, bool verify, bool success, uint64_t newBytes, uint64_t readBytes) {
        origin.begin(name);
        Download job(origin, 1, 4);
        job.repair.verify = verify;
        const bool ok = write_or_repair_file(entry, L"game.bin", job.repair, false);
        const auto finishedNs = now_ns();
        require(ok == success && ((job.failures == 0) == success), "incorrect transfer result");
        if (success) {
            require(job.files == 1 && job.chunks == 4 && job.bytes == expected.size(), "incorrect progress");
            require(read_file("game.bin") == expected, "incorrect file contents");
        }
        const auto snapshot = job.metrics.Read(GetTickCount64());
        require(snapshot.installedBytes == newBytes, "wrong installed-byte metric");
        require(snapshot.diskReadBytes == readBytes, "wrong verification disk-read byte count");
        if (origin.scenario == L"fresh") {
            uint64_t wire = origin.wireBytes;
            uint64_t planned = 0;
            for (const auto& sample : origin.samples) planned += sample.chunk.cb_compressed;
            require(wire == planned, "loopback wire byte total differs from the served chunks");
            double seconds = (finishedNs - origin.firstGetNs.load()) * 1e-9;
            require(seconds > 0, "transfer clock did not advance");
            std::printf("Loopback, first GET through verified write: %llu response bytes, %llu installed bytes, "
                        "%.3f s, %.1f Mbit/s of response data\n",
                        static_cast<unsigned long long>(wire), static_cast<unsigned long long>(newBytes),
                        seconds, wire * 8.0 / seconds / 1000000.0);
        }
    };

    run(L"fresh", false, true, expected.size(), 0); // The origin holds chunk 0 until chunk 1 is served.
    origin.expect({1, 1, 1, 1});

    write_file("game.bin", origin.samples[0].plain);
    const uint64_t prefixBytes = origin.samples[0].plain.size();
    run(L"resume", false, true, expected.size() - prefixBytes, prefixBytes);
    origin.expect({0, 1, 1, 1});

    Bytes damaged = expected;
    damaged[origin.samples[0].plain.size()] ^= 0x80;
    write_file("game.bin", damaged);
    // The whole-file digest misses; the downloader then hashes each extent to locate the repair.
    const uint64_t scannedTwice = 2 * expected.size();
    run(L"bad", true, false, 0, scannedTwice); // Valid fixture ciphertext for the wrong chunk.
    origin.expect({0, 1, 0, 0});
    require(read_file("game.bin") == damaged, "failed integrity check changed an existing file");

    run(L"repair", false, true, origin.samples[1].plain.size(), scannedTwice);
    origin.expect({0, 1, 0, 0});
    run(L"verified", true, true, 0, expected.size());
    origin.expect({0, 0, 0, 0});
    require(origin.wireBytes == 0, "verification-only disk reads reported network traffic");

    auto chunkOnly = entry;
    chunkOnly.sha_content.clear();
    Download serial(origin, 1, 4);
    serial.repair.pipeline = nullptr;
    serial.repair.verify = true;
    require(write_or_repair_file(chunkOnly, L"game.bin", serial.repair, false), "serial verification failed");
    const auto serialStats = serial.metrics.Read(GetTickCount64());
    require(serialStats.diskReadBytes == expected.size() && serialStats.installedBytes == 0,
            "serial per-chunk verification miscounted disk activity");

    write_file("damaged-same-size.bin", damaged);
    Download serialRetry(origin, 1, 4);
    serialRetry.repair.pipeline = nullptr;
    require(!write_or_repair_file(chunkOnly, L"damaged-same-size.bin", serialRetry.repair, false) &&
            serialRetry.files == 0 && serialRetry.chunks == 3 && serialRetry.failures > 0,
            "serial resume accepted damaged same-length data without a repair source");

    TransferMetrics truncated(GetTickCount64());
    uint8_t hash[20]{};
    require(!sha1_path_range(L"game.bin", 17, expected.size(), hash, nullptr, nullptr, &truncated),
            "hashing beyond EOF succeeded");
    require(!sha1_path_range(L"missing.bin", 0, 50, hash, nullptr, nullptr, &truncated),
            "hashing a missing file succeeded");
    require(truncated.Read(GetTickCount64()).diskReadBytes == expected.size() - 17,
            "incomplete verification counted bytes beyond the real file");

    write_file("game.bin", origin.samples[0].plain);
    cancelOrigin = &origin;
    g_cancelFn = check_cancel;
    run(L"cancel", false, false, 0, prefixBytes);
    g_cancelFn = nullptr;
    cancelOrigin = nullptr;
    require(read_file("game.bin") == origin.samples[0].plain, "cancel damaged existing partial data");
    run(L"after-cancel", false, true, expected.size() - prefixBytes, prefixBytes);
    origin.expect({0, 1, 1, 1});
}

static void exercise_small_files(Origin& origin) {
    require(CreateDirectoryW(L"small", nullptr) != 0, "cannot create small-file directory");
    std::vector<FileEntry> entries;
    for (size_t i = 0; i < origin.samples.size(); ++i)
        entries.push_back(make_entry({origin.samples[i]}, "small-" + std::to_string(i)));
    origin.begin(L"small");
    Download job(origin, 4, 4);
    ghdownload::BackgroundDownload<int> background;
    std::promise<void> entered, foregroundFrame;
    auto frame = foregroundFrame.get_future();
    require(background.Start(7, true, 0, [&](auto& transfer) {
        transfer.Update([](int& pct){ pct = 1; });
        entered.set_value();
        // Model a game accepting input after the installer has started.
        if (frame.wait_for(std::chrono::seconds(5)) != std::future_status::ready) return false;
        return download_small_file_batch(entries, 0, L"small", job.repair) == 4;
    }), "could not start background acquisition");
    require(entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "background worker never started");
    require(background.Active(7) && !background.Active(8) && background.Current()->Read().second == 1,
            "another game could not run beside the downloading game");
    foregroundFrame.set_value();
    const auto deadline = GetTickCount64() + 15000;
    while (background.Active() && GetTickCount64() < deadline) Sleep(1);
    require(background.Current()->Read().first == ghdownload::Result::Installed, "background install failed");
    require(job.files == 4 && job.chunks == 4 && job.failures == 0, "incorrect small-file counts");
    unsigned long long total = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        require(read_file("small/" + entries[i].name) == origin.samples[i].plain, "small-file content mismatch");
        total += entries[i].size;
    }
    require(job.bytes == total, "incorrect small-file byte count");
    require(job.metrics.Read(GetTickCount64()).installedBytes == total, "incorrect small-file write metric");
    origin.expect({1, 1, 1, 1});
    origin.begin(L"existing");
    require(download_small_file_batch(entries, 0, L"small", job.repair) == 0, "existing file entered fresh batch");
    origin.expect({0, 0, 0, 0});
}

static void exercise_concurrent_games(Origin& first) {
    Origin second(first.port);
    first.begin(L"game-a");
    second.begin(L"game-b");
    ghdownload::BackgroundDownload<int> queue;
    auto install = [&](Origin& origin, int index, const wchar_t* folder, uint32_t app) {
        require(CreateDirectoryW(folder, nullptr) != 0, "cannot create concurrent install directory");
        return queue.Start(app, true, 0, [&, index, folder, app](auto& job) {
            const std::vector<FileEntry> files = {
                make_entry({origin.samples[index]}, "shared-name.bin"),
                make_entry({origin.samples[index + 1]}, "second.bin")};
            Download download(origin, 2, 2);
            if (!write_install_marker(folder, app, false) ||
                download_small_file_batch(files, 0, folder, download.repair) != 2 ||
                download.files != 2 || download.failures || download.bytes != files[0].size + files[1].size)
                return false;
            job.Update([&](int& count) { count = download.files; });
            return write_install_marker(folder, app, true);
        });
    };
    require(install(first, 0, L"game-a", 700) && install(second, 2, L"game-b", 800),
            "two background installs could not start");
    const auto deadline = GetTickCount64() + 20000;
    while (queue.Active() && GetTickCount64() < deadline) Sleep(1);
    require(queue.Find(700)->Status() == ghdownload::Result::Installed &&
            queue.Find(800)->Status() == ghdownload::Result::Installed, "concurrent install failed");
    require(read_file("game-a/shared-name.bin") == first.samples[0].plain &&
            read_file("game-b/shared-name.bin") == second.samples[2].plain &&
            read_file("game-a/second.bin") == first.samples[1].plain &&
            read_file("game-b/second.bin") == second.samples[3].plain, "concurrent game trees mixed");
    require(completed_install(L"game-a", 700) && completed_install(L"game-b", 800) &&
            !completed_install(L"game-a", 800), "concurrent game markers mixed");
    first.expect({1, 1, 0, 0});
    second.expect({0, 0, 1, 1});
}

static void exercise_space_reservations() {
    ULARGE_INTEGER free{};
    require(GetDiskFreeSpaceExW(L".", &free, nullptr, nullptr) && free.QuadPart > (1u << 24),
            "space fixture requires at least 16 MiB free");
    auto reserve = g_dlReserve;
    g_dlReserve = free.QuadPart / 20;
    const uint64_t planned = free.QuadPart / 10 * 7;
    {
        InstallSpace first, second;
        first.Add(L"game-a/missing.bin", planned);
        second.Add(L"game-b/missing.bin", planned);
        const auto accepted = first.Reserve(L".");
        require(accepted.measured && !accepted.shortfall && accepted.need == planned,
                "first install could not reserve space");
        const auto blocked = second.Reserve(L".");
        require(blocked.measured && blocked.shortfall && blocked.need == planned &&
                blocked.shortfall == g_dlReserve + 2 * planned - blocked.available,
                "second install's shortfall omitted the active game or safety reserve");
        const auto recheck = first.Recheck();
        require(recheck.measured && !recheck.shortfall,
                "remeasuring a mid-write failure counted its own reservation twice");

        // A partially written local file reduces both its own claim and any
        // subsequent caller's estimate of what this active install still needs.
        write_file("game-a/missing.bin", Bytes(4096));
        auto partial = second.Recheck();
        require(partial.shortfall == g_dlReserve + 2 * planned - 4096 - partial.available,
                "shortfall did not track the other install's existing bytes");
        require(DeleteFileW(L"game-a/missing.bin") != 0, "cannot remove space fixture");
    }
    InstallSpace later;
    write_file("resumed.bin", Bytes(2048));
    later.Add(L"resumed.bin", 4096);
    later.Add(L"game-b/shared-name.bin", 1); // Larger existing payload contributes only its planned size.
    auto resumed = later.Reserve(L".");
    require(resumed.measured && !resumed.shortfall && resumed.need == 2048,
            "resume charged already installed bytes or retained a finished claim");
    g_dlReserve = UINT64_MAX;
    InstallSpace saturated;
    saturated.Add(L"huge-fixture.bin", UINT64_MAX);
    require(saturated.Reserve(L".").shortfall == UINT64_MAX, "near-limit manifests wrapped the shortfall");

    InstallSpace unknown;
    auto noMeasurement = unknown.Reserve(L"missing-volume-for-space-test");
    require(!noMeasurement.measured && !noMeasurement.shortfall, "failed volume query invented a deficit");
    g_dlReserve = reserve;
}

static void exercise_large_chunks(Origin& origin) {
    origin.loadSample(0, "large");
    for (bool hasSize : {true, false}) {
        auto entry = make_entry({origin.samples[0]}, "large.bin");
        if (!hasSize) entry.chunks.front().cb_compressed = 0;
        origin.begin(L"large");
        Download job(origin, 1, 1);
        auto second = entry;
        second.name = "large-second.bin";
        require(download_small_file_batch({entry, second}, 0, L".", job.repair) == 0,
                "oversized decoded chunks entered the ordinary small-file batch");
        const auto name = hasSize ? L"known.bin" : L"unknown.bin";
        require(write_or_repair_file(entry, name, job.repair, false), "large chunk did not install");
        require(job.files == 1 && job.chunks == 1 && job.failures == 0 && job.bytes == entry.size,
                "bad progress for large chunk");
        require(read_file(hasSize ? "known.bin" : "unknown.bin") == origin.samples[0].plain,
                "incorrect large chunk output");
        origin.expect({1, 0, 0, 0});
    }
}

// A depot contains directory records alongside payload files. Even ten directory
// records after the last file must leave the counter at exactly one of one.
static void exercise_file_accounting(Origin& origin) {
    Bytes payload;
    auto add = [&](const std::string& name, uint32_t flags) {
        Bytes mapping;
        pb_str(mapping, 1, name);
        pb_u32(mapping, 3, flags);
        pb_bytes(payload, 1, mapping);
    };
    add("empty.bin", 0);
    for (unsigned i=0; i<10; ++i) add("assets/dir" + std::to_string(i) + "/", FLAG_DIRECTORY);
    add("unused-link", FLAG_SYMLINK);

    auto envelope = [](const Bytes& payload) {
        Bytes manifest;
        auto word = [&](uint32_t value) {
            for (unsigned i=0; i<4; ++i) manifest.push_back(static_cast<uint8_t>(value >> (i*8)));
        };
        word(0x71F617D0u);
        word(static_cast<uint32_t>(payload.size()));
        manifest.insert(manifest.end(), payload.begin(), payload.end());
        word(0x32C415ABu);
        return manifest;
    };
    bool encrypted = false;
    std::vector<FileEntry> files;
    auto manifest = envelope(payload);
    require(parse_manifest(manifest, files, encrypted) && !encrypted &&
            prepare_manifest_names(files, encrypted, {}), "valid fixture manifest was rejected");
    const int total = static_cast<int>(std::count_if(files.begin(), files.end(), installable_file));
    require(files.size() == 12 && total == 1, "directory or link counted as a payload file");
    require(ensure_manifest_directory(L"counts"), "cannot create accounting fixture folder");
    for (const auto& file : files)
        if (file.flags & FLAG_DIRECTORY)
            require(ensure_manifest_directory(L"counts\\" + towide(file.name)), "missing required directory");

    for (bool parallel : {false, true}) {
        const auto dir = parallel ? L"counts\\fast" : L"counts\\serial";
        require(ensure_manifest_directory(dir), "cannot create fixture install");
        const auto path = std::wstring(dir) + L"\\empty.bin";
        require(write_install_marker(dir, 7, false), "cannot start fixture install");
        auto final = [&](int files, int chunks, bool stopped=false) {
            return finalize_install(dir, 7, files, total, chunks, 0, 0, false, stopped);
        };
        require(final(0, 0).failures && final(1, 1).failures && final(1, 0, true).failures &&
                !completed_install(dir, 7), "partial or stopped transfer incorrectly marked complete");

        Download create(origin, total, 0);
        if (!parallel) create.repair.pipeline = nullptr;
        require(write_or_repair_file(files.front(), path, create.repair, false) &&
                existing_size(path) == 0 && create.files == 1, "missing zero-byte file was never created");
        require(!final(create.files, create.chunks).failures && completed_install(dir, 7),
                "complete install never promoted its marker");

        write_file(parallel ? "counts/fast/empty.bin" : "counts/serial/empty.bin", Bytes{1,2,3});
        Download retry(origin, total, 0);
        if (!parallel) retry.repair.pipeline = nullptr;
        require(write_or_repair_file(files.front(), path, retry.repair, false) && existing_size(path) == 0 &&
                retry.files == 1 && !retry.failures, "retry failed to truncate stale empty file");
    }
    auto invalid = [&](Bytes data) {
        std::vector<FileEntry> rejected;
        require(!parse_manifest(data, rejected, encrypted), "incomplete manifest accepted");
    };
    manifest.pop_back();
    invalid(manifest);
    payload.pop_back(); // Section is complete but its final protobuf field is truncated.
    invalid(envelope(payload));
    require(!prepare_manifest_names(files, true, {}), "encrypted filenames accepted without decryption");
}

static void exercise_depot_overlays(Origin& origin) {
    auto first = make_entry({origin.samples[0]}, "game.dll");
    auto second = make_entry({origin.samples[1]}, "GAME.dll");
    FileEntry stub;
    stub.name = second.name;
    for (int scenario=0; scenario<3; ++scenario) {
        // Two different keys make an ownership mix-up observable.
        const bool firstWins = scenario == 0;
        std::vector<DepotWork> work{
            {11, firstWins ? origin.key : Bytes(32, 0xff), {scenario == 1 ? stub : first}},
            {12, firstWins ? Bytes(32, 0xff) : origin.key, {scenario == 0 ? stub : second}},
        };
        resolve_depot_overlays(work);
        require(work[firstWins ? 1 : 0].files.empty(), "shadowed entry still scheduled");
        const auto& selected = work[firstWins ? 0 : 1];
        require(selected.files.size() == 1, "missing winning depot mapping");
        origin.begin(L"resume");
        Download job(origin, 1, 1);
        job.repair.key = &selected.key;
        job.repair.depot = selected.depot;
        auto path = "overlay" + std::to_string(scenario) + ".dll";
        require(write_or_repair_file(selected.files.front(), towide(path), job.repair, false) &&
                job.files == 1 && job.chunks == 1 && job.failures == 0 &&
                read_file(path) == origin.samples[firstWins ? 0 : 1].plain, "wrong overlay payload installed");
    }
}

static void exercise_payload_plan(Origin& origin) {
    {
        FileEntry config{}, defaults{}, js{};
        config.name = "Garrysmod/cfg/config.cfg";
        defaults.name = "garrysmod/cfg/config_default.cfg";
        js.name = "garrysmod/html/js/menu/control.menu.js";
        std::vector<DepotWork> files{{4001,{}, {config, defaults, js}}};
        retain_gmod_bindings(70,files,[](auto&){ return true; });
        retain_gmod_bindings(4000,files,[](auto&){ return false; });
        require(files[0].files.size()==3,"initial config download suppressed");
        retain_gmod_bindings(4000,files,[](auto&){ return true; });
        require(files[0].files.size()==2 && files[0].files[0].name==defaults.name &&
                files[0].files[1].name==js.name,"only the existing player bindings should be kept");
    }
    const auto saved = make_entry({origin.samples[0]}, "verified-a.bin");
    const auto fresh = make_entry({origin.samples[1], origin.samples[2], origin.samples[3]}, "verified-b.bin");
    auto shadow = fresh;
    shadow.name = "VERIFIED-A.bin";
    FileEntry dir{}, link{};
    dir.name = "directory"; dir.flags = FLAG_DIRECTORY;
    link.name = "link"; link.flags = FLAG_SYMLINK;
    link.size = dir.size = 100;
    std::vector<DepotWork> work{{1,origin.key,{shadow, dir}}, {2,origin.key,{saved, fresh, link}}};
    resolve_depot_overlays(work);
    InstallTotals plan;
    for (const auto& depot : work)
        for (const auto& file : depot.files) require(plan.Count(file), "invalid manifest total");
    require(plan.files == 2 && plan.chunks == 4 && plan.bytes == saved.size + fresh.size,
            "shadowed depot entry, directory, or link inflated progress denominator");
    InstallTotals overflow;
    overflow.bytes = UINT64_MAX - saved.size + 1;
    require(!overflow.Count(saved) && overflow.files == 0, "manifest total overflow");

    origin.begin(L"resume");
    Download job(origin, plan.files, plan.chunks);
    write_file(saved.name, origin.samples[0].plain);
    require(write_or_repair_file(saved, towide(saved.name), job.repair, false), "existing file hash failed");
    const auto verified = job.metrics.Read(GetTickCount64());
    require(job.bytes == saved.size && job.files == 1 && !verified.networkBytes && !verified.installedBytes,
            "verified on-disk bytes did not advance progress independently of new network or disk writes");
    require(write_or_repair_file(fresh, towide(fresh.name), job.repair, false), "new payload write failed");
    require(job.bytes == plan.bytes && job.files == 2 && job.chunks == 4,
            "fresh content reset or double-counted the existing verified bytes");
}
static void exercise_markers() {
    require(read_install_marker(L"missing", 7) == InstallState::Missing, "legacy installation misclassified");
    require(!write_install_marker(L"missing", 7, true), "succeeded writing marker into absent folder");
    require(CreateDirectoryW(L"markers", nullptr) != 0, "cannot create marker folder");
    require(write_install_marker(L"markers", 7, false) && !completed_install(L"markers", 7),
            "could not record incomplete install");
    // Deny delete sharing, so atomic promotion must fail and preserve the incomplete marker.
    HANDLE lock = CreateFileW(L"markers\\gh_install.txt", GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    require(lock != INVALID_HANDLE_VALUE, "cannot lock install marker");
    bool replaced = write_install_marker(L"markers", 7, true);
    CloseHandle(lock);
    require(!replaced && !completed_install(L"markers", 7), "failed promotion lost incomplete state");
    require(write_install_marker(L"markers", 7, true) && completed_install(L"markers", 7),
            "completed install marker unreadable");
    require(!completed_install(L"markers", 8), "marker accepted another app ID");
    lock = CreateFileW(L"markers\\gh_install.txt", GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    require(lock != INVALID_HANDLE_VALUE, "cannot lock completed marker");
    const auto readLocked = read_install_marker(L"markers", 7);
    CloseHandle(lock);
    require(readLocked == InstallState::Incomplete, "unreadable marker fell back to legacy EXE detection");
    for (const std::string damage : {"", "app=7\ncomplete=10\n", "app=7\ncomplete=1", "app=8\ncomplete=1\n"}) {
        write_file("markers/gh_install.txt", Bytes(damage.begin(), damage.end()));
        require(read_install_marker(L"markers", 7) == InstallState::Incomplete,
                "malformed or mismatched marker allowed launching a managed tree");
    }
}

static void exercise_duplicates() {
    FileEntry first, distinct, more, bigger, tie;
    first.name = "A/b"; first.size = 7; first.chunks.resize(1);
    distinct.name = "a/c";
    more.name = "a\\B"; more.size = 1; more.chunks.resize(2);
    bigger = more; bigger.size = 3; bigger.linktarget = "winner";
    tie = bigger; tie.linktarget = "later";
    std::vector<FileEntry> entries{first, distinct, more, bigger, tie};
    merge_file_entries(entries);
    require(entries.size() == 2 && entries[0].linktarget == "winner" && entries[1].name == "a/c",
            "duplicate path precedence or order changed");
    entries.clear();
    for (unsigned i = 0; i < 4096; ++i) {
        first.name = "Data/" + std::to_string(i);
        more.name = "data\\" + std::to_string(i);
        entries.push_back(first);
        entries.push_back(more);
    }
    merge_file_entries(entries);
    require(entries.size() == 4096, "lost unique paths in large manifest");
    for (unsigned i = 0; i < entries.size(); ++i)
        require(entries[i].name == "data\\" + std::to_string(i), "large manifest reordered or selected wrong entry");
}

int main(int argc, char** argv) {
    try {
        require(argc == 2, "expected loopback port");
        const int port = std::stoi(argv[1]);
        require(port > 0 && port <= 65535, "invalid loopback port");
        Origin origin(static_cast<INTERNET_PORT>(port));
        exercise_file_accounting(origin);
        exercise_depot_overlays(origin);
        exercise_payload_plan(origin);
        exercise_duplicates();
        exercise_file(origin);
        exercise_small_files(origin);
        exercise_concurrent_games(origin);
        exercise_space_reservations();
        exercise_large_chunks(origin);
        exercise_markers();
        std::puts("PASS: Windows Steam parallel download, integrity, resume, cancel, ZIP/large chunks, two concurrent game installs, space reservations, small files, install markers and path merging");
        return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Transfer fixture failed: %s\n", ex.what());
        return 1;
    }
}
