# Nexia PC spill compression

The experimental launcher includes a controller-operated LZ4 memory experiment. The guest pager continues to use its existing raw and XPRESS paths. Enabling LZ4 for live games will require a separate integration and Series X measurements.

## Run the Xbox memory experiment

Open **Settings → Diagnostics → Memory experiment** at the dashboard. Choose the 128 MiB quick test or the 6 GiB full test with the D-pad, left stick or bumpers, then press **A** to run the selected test. **X** is a shortcut to the full test. **B** cancels during a run. At the result, **LB/RB** switch between the summary and measurements. Each run writes the latest aggregate result to `LocalState/NexiaMemoryExperiment.json`.

With **Auto reports** enabled, finishing a test sends its status and numeric measurements to the private Nexia inbox in the background. On an in-place update, the launcher also checks for a saved result from an earlier build. It can send that result automatically if automatic sharing was already enabled when the console saved it and is still enabled. The console keeps separate delivery records for the latest quick and full runs, including when automatic sharing is off. On the experiment start screen, press **D-pad left** for the quick result or **D-pad right** for the full result. **Y** sends or retries only the selected result. Each size displays its own receipt after delivery. The package version identifies the build that first saved the delivery record, which can be newer than the build that ran an imported test.

The temporary inbox stores only aggregate measurements for up to three days before they become eligible for deletion. The hourly cleanup removes expired rows even after submissions close. Maintainers can inspect the private `memory_experiments` table. The client keeps the latest result in LocalState so it can also be inspected offline. [Submission and retention](../../services/crash-intake/README.md)

The test reserves one contiguous 64-bit address range and touches every 64 KiB page with a page-specific pattern. It writes packed LZ4 or raw records to one temporary file under DevelopmentFiles and decommits each 4 MiB window. Once the entire working set has been written simultaneously to storage, it restores windows alternating between high and low addresses. Each restored byte is checked against independently regenerated data. A short read, a short write, corruption, or a refused commit stops the test. The OS releases the reservation and deletes the scratch file when its handle closes, including process termination.

The full workload deliberately uses 63 repeating pages and one incompressible page per window. It caps writes at 512 MiB and preserves 256 MiB of free-space headroom. The quick test caps writes at 16 MiB. Buffered I/O can involve the OS file cache. Measurements include actual file API transfer bytes, evicted and verified bytes, peak test-window commit, separate index/scratch bytes, sampled application usage and limit, and end-to-end read/verification times. Zero for the application limit or usage indicates unavailable telemetry. The test does not change the console's memory limit or route a game's allocations through this experiment.

On a Linux host the full test reserved, evicted and verified 6,442,450,944 bytes. It committed up to 4 MiB of test pages at once, with 2,498,560 bytes of index and scratch. It wrote and read 474 MiB each, across 96,768 compressed and 1,536 raw pages. This synthetic result does not predict a game's compression ratio, SSD bandwidth or frame times. Series X results and a real game trace are pending.

Run `toolchain/test_gh_memory_experiment.sh` for the quick regression and failure cases, or append `--full` to reproduce the 6 GiB host experiment. The experimental Windows signing job exercises the full Windows storage and reservation backend against a temporary test directory.

### Retiring the console experiment

Keep the field test available while Series X measurements are still needed to decide whether to try LZ4 on the live guest pager. Once that decision is recorded, remove `GH_NEXIA_MEMORY_EXPERIMENT_SHARING` from the experimental package profile to retire the menu, startup import and uploader together. Disable the deployed intake with `NEXIA_MEMORY_EXPERIMENT_INTAKE` set to `0` and publish the configuration. Keep expiry running until the last accepted result has aged out and the table is empty. The shared pager, its codec tests and ordinary crash reporting have separate lifecycles.

## Existing pager

Greenhouse can move cold read-write CPU granules to a spill file on the DevelopmentFiles volume. The default granule is 64 KiB. Eviction freezes page writes while taking a copy, writes the granule or keeps it in the victim ring, then decommits it. Restore runs synchronously on the faulting thread. Placeholder mode permits staging a restored page before making it visible to the guest. DevelopmentFiles has its own free-space constraints and contends with game streaming. LocalState is reserved for app data and has a smaller budget. The user's console storage latency and throughput still need measurement against the existing pager. [Upstream pager](memory.md#6-the-spill-pager) · [Storage](memory.md#13-where-the-backing-files-live)

The opt-in upstream `gh_spill_lz` uses XPRESS through `ntdll`. Its compression disables read-ahead and slot reuse. Upstream experiments found sequential allocation and a file-backed victim ring helped one workload. Compression was among the options without a demonstrated win there. The results do not establish the trade-off for LZ4 on Series X. [Upstream hitch-tuning results](../writeups/the-pagers.md)

## Codec contract

- `ghlz4::EncodeBlock` emits one standard LZ4 block for up to 64 KiB of input. The caller owns an 8 KiB workspace and the output buffer. The function returns zero if encoding fails or exceeds the caller's output budget.
- `ghspill::PrepareBlock` returns a transfer view, an encoding, and the exact payload length. The transfer is a view of the original bytes in raw mode. The LZ4 transfer is zero-padded in caller-owned scratch to the configured I/O alignment. The default policy requires at least 8 KiB of actual transfer savings after rounding to 4 KiB. A missing workspace allocation should route around the codec and use the existing raw path. An insufficient output buffer, unsuitable granule size, or insufficient savings selects raw.
- `ghspill::RestoreBlock` checks the encoding, transfer size, expected decoded size, and LZ4 block structure. It writes to staging owned by the caller. A failed block may leave scratch partially filled. The caller must verify the page checksum and publish only after all checks pass. A compressed record with bad metadata cannot safely be retried as raw.
- The pager must keep format, payload length and original checksum in a slot's process-local metadata. It must pin the source, scratch, and slot during I/O and maintain exclusive ownership through publication and slot release. No heap allocations or diagnostic logging belong inside the codec. The fixed-size workspace must be allocated ahead of the pager fault path and borrowed for each encode.
- The shared LZ4 decoder serves the existing shader-bake format. No external codec package is needed. The spill format stays process-local and has no persistence compatibility requirement.

Run `toolchain/test_gh_spill_codec.sh` to check bounded encoding and restore, literal and match boundaries, malformed input, raw fallback, partial blocks and zeroed transfer padding with ASan and UBSan.

## Pager integration and storage measurements

1. Spill file slots and XPRESS worker buffers now use the configured granule stride for full and partial transfers alike. Placeholder and staged restores reject a disk CRC mismatch before exposing the page, keeping the source slot allocated. The older unstaged path still reads directly into the guest allocation. The Linux regression exercises adjacent full and partial transfers and mixed-length worker buffers. Confirm the fault path on hardware before enabling compression in a game profile. [Pager source](../../src/loader/guest_loader.cpp)
2. Query quota and I/O alignment on the actual DevelopmentFiles volume. Put a cap on backing-store growth and account for that volume's existing game data and spill files. Keep slot stride fixed independently of compressed transfer size, and return an explicit error on insufficient backing space or short writes. Retain the resident page until its replacement is committed.
3. A/B test adjacent runs for raw, XPRESS, and the new default-off LZ4 path. Measure I/O bytes after alignment, compressed and raw pages, workspace commit, free-space headroom, write and restore latency, cache hit rate, and stalls over 50, 100 and 200 ms. Compare frame-time distributions during the same scene and report workloads with frequent restores separately from cold pools.
4. Prefer nearby slot writes and cache hot restores. Use the measured bytes saved and decode cost to decide whether to compress each workload. A smaller encoded size alone does not justify longer frame stalls. Keep pager diagnostics to counters and reasons, with no spill contents in exported diagnostics.

## Host feasibility benchmark

Run the same synthetic workload against raw and LZ4 records on a Linux host. The chosen directory must be on a writable filesystem. The program uses a private temporary file on that filesystem.

```sh
toolchain/nexia/bench-spill.sh --self-check
toolchain/nexia/bench-spill.sh --directory /path/to/test-volume --slots 256 --rounds 3
toolchain/nexia/bench-spill.sh --directory /path/to/test-volume --slots 256 --rounds 3 --lz4-first
```

Each round writes a new generation of full and partial granules to 64 KiB slots. The fixtures include repeating data, pseudorandom data, and an unaligned tail. The restore pass reads cold slots once and hot slots four times in a reproducible shuffled order. Every restored byte is compared with the expected generation. The self-check also verifies that adjacent slots stay intact and that short reads fail.

Output compares logical bytes with transfer bytes, including LZ4 padding. Timings cover preparation, writes, `fdatasync`, reads, and restore. Synthetic fixture generation and verification are outside the reported work time. Reads use the host file cache. Hot and cold labels describe access frequency, and the transfer counts describe bytes submitted to the file APIs. Compare repeated runs in both orders on the same filesystem. Host work time depends on cache, CPU, and filesystem conditions and provides no Series X acceptance measurement.

## Xbox swap feasibility

The repository exercises user-space file-backed memory and spill files. `GetDiskFreeSpaceExW` queries volume quota, `CreateFileW` opens the file, and `ReadFile` and `WriteFile` transfer spill records. The arena uses `CreateFileMappingW` and `MapViewOfFile`. The opt-in `gh_memprobe` compares file-backed and private commit and reports free space. That probe touches a 1 GiB file-backed view and attempts a separate 1 GiB private allocation, so it belongs in a dedicated diagnostic session with the required disk space. [Probe source](../../src/loader/guest_loader.cpp) · [Knob reference](../reference/knobs.md#instruments)

Upstream observed that the Developer Mode app container has a commit ceiling and no OS pagefile. `TrySetAppMemoryUsageLimit` did not raise the ceiling. User-space spill on DevelopmentFiles is therefore the feasible memory interpretation of Xbox swap evidenced in the repository. OS swap, privileged storage access, and a distinct product or API named Xbox-swap have no established integration in this code. [Container measurements](memory.md#1-the-commit-ceiling)

## Series X experiment receipts for 0.1.2.28

The private inbox received both results on December 3. Each test restored and verified its entire logical data set. Both recorded a 4 MiB peak test arena and an app memory limit of 5 GiB.

| Synthetic workload | Bytes written to the spill file | Bytes read back | Eviction time | Restore time | Slowest verified window |
|---|---:|---:|---:|---:|---:|
| 128 MiB | 9.875 MiB | 9.875 MiB | 147 ms | 109 ms | 10.273 ms |
| 6 GiB | 474 MiB | 474 MiB | 6.318 s | 7.196 s | 28.653 ms |

The results establish that the console could restore this deliberately compressible test data from disk. The worst observed full-test window takes longer than a 60 Hz frame budget. Real game data, frame times under load and usable guest working-set size still need measurement. [Experiment implementation](../../src/loader/gh_memory_experiment.h)
