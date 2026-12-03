#pragma once

// Included inside ghdl after the file repair code. Only group new one-chunk
// files; the regular path owns resume, verification, and multi-chunk files.
inline size_t download_small_file_batch(const std::vector<FileEntry>& files, size_t first,
                                        const std::wstring& outdir, RepairCtx& x) {
    if (!x.pipeline || !x.fetchChunk || !x.key || x.key->size() != 32 || x.verify) return 0;
    constexpr size_t maxBatch = 32;
    std::vector<std::wstring> paths;
    for (size_t i = first; i < files.size() && paths.size() < maxBatch; ++i) {
        const auto& file = files[i];
        if ((file.flags & (FLAG_DIRECTORY | FLAG_SYMLINK)) || file.chunks.size() != 1 ||
            is_20xx_exe(file.name)) break;
        const Chunk& chunk = file.chunks.front();
        const size_t wireLimit = chunk_wire_limit(chunk);
        if (!file.size || chunk.offset != 0 || chunk.cb_original != file.size ||
            !wireLimit || wireLimit > kChunkWireLimit || chunk.cb_original > kChunkWireLimit) break;
        auto rel = towide(file.name);
        std::replace(rel.begin(), rel.end(), L'/', L'\\');
        auto path = outdir + L"\\" + rel;
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) break;
        const DWORD err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) break;
        paths.push_back(std::move(path));
    }
    if (paths.size() < 2) return 0;

    size_t committed = 0;
    DWORD lastTick = GetTickCount();
    auto chunkAt = [&](size_t i) -> const Chunk& { return files[first + i].chunks.front(); };
    const bool complete = x.pipeline->run(paths.size(),
        [&](size_t i) { return chunk_wire_limit(chunkAt(i)); },
        [&](size_t lane, size_t i, size_t cap, const std::atomic<bool>& stop) {
            return x.fetchChunk(x.fetchContext, lane, x.depot, chunkAt(i), cap, stop);
        },
        [&](size_t i, const Bytes& wire) {
            const auto& chunk = chunkAt(i);
            Bytes raw;
            if (!decode_verified_chunk(chunk, *x.key, wire, raw)) return false;
            // A file created by someone else during the fetch must stay intact.
            const auto& path = paths[i];
            auto create = [&] {
                return CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
            };
            HANDLE file = create();
            if (file == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND) {
                mkdirs(path.substr(0, path.find_last_of(L'\\') + 1));
                file = create();
            }
            if (file == INVALID_HANDLE_VALUE) {
                const DWORD err = GetLastError();
                if (x.disk_full && (err == ERROR_DISK_FULL || err == ERROR_HANDLE_DISK_FULL))
                    *x.disk_full = true;
                return false;
            }
            const bool wrote = commit_chunk(file, chunk, raw, x);
            CloseHandle(file);
            if (!wrote) return false;
            ++committed;
            if (x.nfiles) ++*x.nfiles;
            repair_cb(x, "downloading");
            return true;
        }, [&] { return poll_transfer(x, "downloading", lastTick); });
    if (!complete) {
        if (x.failures) ++*x.failures;
        // Retry untouched later files through the normal depot loop. The failed
        // file is left incomplete for Resume. All earlier writes were verified.
        return committed + 1;
    }
    return paths.size();
}
