#include "gh_spill_codec.h"
#include "gh_spill_layout.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

static uint32_t Next(uint32_t& state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static void TestLz4()
{
    ghlz4::EncodeWorkspace workspace;
    std::vector<uint8_t> input(ghlz4::kMaxBlock);
    std::vector<uint8_t> encoded(input.size() + 512);
    std::vector<uint8_t> decoded(input.size());
    uint32_t random = 0xB846D233u;
    for (const size_t size : {0, 1, 5, 12, 13, 14, 15, 16, 254, 255, 256, 270, 271,
                              4096, 4097, 32768, 65535, 65536}) {
        for (unsigned period : {0u, 1u, 17u, 255u, 4096u}) {
            for (size_t i = 0; i < size; ++i)
                input[i] = period && i >= period ? input[i - period] : uint8_t(Next(random));
            const auto source = std::span<const uint8_t>(input).first(size);
            const size_t count = ghlz4::EncodeBlock(source, encoded, workspace);
            assert(count != 0);
            assert(ghlz4::DecodeBlock(encoded.data(), count, decoded.data(), size));
            assert(std::equal(source.begin(), source.end(), decoded.begin()));
            if (size) assert(!ghlz4::DecodeBlock(encoded.data(), count, decoded.data(), size - 1));
            assert(ghlz4::EncodeBlock(source, std::span(encoded).first(count - 1), workspace) == 0);
        }
    }
    // An offset-one match repeats the preceding byte, followed by five
    // literal bytes as required by the block format.
    constexpr std::array<uint8_t, 10> sample{0x13, 'a', 1, 0, 0x50, 'b', 'c', 'd', 'e', 'f'};
    constexpr std::array<uint8_t, 13> plaintext{'a','a','a','a','a','a','a','a','b','c','d','e','f'};
    assert(ghlz4::DecodeBlock(sample.data(), sample.size(), decoded.data(), plaintext.size()));
    assert(std::equal(plaintext.begin(), plaintext.end(), decoded.begin()));
    for (size_t truncated = 0; truncated < sample.size(); ++truncated)
        assert(!ghlz4::DecodeBlock(sample.data(), truncated, decoded.data(), plaintext.size()));
    auto zeroOffset = sample;
    zeroOffset[2] = 0;
    assert(!ghlz4::DecodeBlock(zeroOffset.data(), zeroOffset.size(), decoded.data(), plaintext.size()));
}

static void TestSpillBlock()
{
    using namespace ghspill;
    ghlz4::EncodeWorkspace workspace;
    std::vector<uint8_t> source(ghlz4::kMaxBlock, 0x15);
    std::vector<uint8_t> scratch(source.size(), 0xC7);
    std::vector<uint8_t> stage(source.size());

    const Block compressed = PrepareBlock(source, scratch, workspace);
    assert(compressed.encoding == Encoding::Lz4);
    assert(compressed.payloadBytes < compressed.transfer.size());
    assert(compressed.transfer.size() == kDefaultAlignment);
    const auto padding = compressed.transfer.subspan(compressed.payloadBytes);
    assert(std::all_of(padding.begin(), padding.end(), [](uint8_t v) { return v == 0; }));
    assert(RestoreBlock(compressed, stage) && stage == source);

    const auto bytes = compressed.transfer;
    assert(!RestoreBlock({Encoding::Lz4, compressed.payloadBytes, bytes.first(bytes.size() - 1)}, stage));
    assert(!RestoreBlock({Encoding::Lz4, bytes.size() + 1, bytes}, stage));
    assert(!RestoreBlock({static_cast<Encoding>(255), compressed.payloadBytes, bytes}, stage));
    assert(!RestoreBlock({Encoding::Raw, compressed.payloadBytes, bytes}, stage));
    scratch[0] = 0; // Invalid first match, as there is no output to look back into.
    scratch[1] = 0;
    scratch[2] = 0;
    assert(!RestoreBlock(compressed, stage));

    assert(PrepareBlock(source, {}, workspace).encoding == Encoding::Raw);
    assert(PrepareBlock(source, scratch, workspace, 0).encoding == Encoding::Raw);
    assert(PrepareBlock(source, scratch, workspace, kDefaultAlignment, source.size()).encoding == Encoding::Raw);
    auto partial = std::span<const uint8_t>(source).first(16 * 1024);
    auto partialStage = std::span<uint8_t>(stage).first(partial.size());
    const Block partialCompressed = PrepareBlock(partial, scratch, workspace);
    assert(partialCompressed.encoding == Encoding::Lz4);
    assert(RestoreBlock(partialCompressed, partialStage));
    assert(std::equal(partial.begin(), partial.end(), partialStage.begin()));
    assert(PrepareBlock(partial.first(partial.size() - 1), scratch, workspace).encoding == Encoding::Raw);

    uint32_t random = 0xAE0162F7u;
    for (uint8_t& byte : source) byte = uint8_t(Next(random));
    const Block raw = PrepareBlock(source, scratch, workspace);
    assert(raw.encoding == Encoding::Raw);
    assert(raw.payloadBytes == source.size());
    assert(raw.transfer.data() == source.data());
    assert(RestoreBlock(raw, stage) && stage == source);
    assert(!RestoreBlock({Encoding::Raw, raw.payloadBytes, raw.transfer.first(raw.transfer.size() - 1)}, stage));

    source.resize(ghlz4::kMaxBlock + 1, 0);
    assert(ghlz4::EncodeBlock(source, scratch, workspace) == 0);
    assert(PrepareBlock(source, scratch, workspace).encoding == Encoding::Raw);
}

static void TestSlotLayout()
{
    constexpr ghspill::SlotLayout layout{64 * 1024};
    static_assert(layout.FileOffset(98303) == 6ull * 1024 * 1024 * 1024 - layout.granule);
    std::vector<uint8_t> scratch(layout.CodecOffset(16), 0);
    for (unsigned worker = 0; worker < 16; ++worker) {
        auto* first = scratch.data() + layout.CodecOffset(worker);
        const size_t count = (worker % 2 == 0 ? layout.granule : layout.granule / 2) + 4096;
        std::fill_n(first, count, uint8_t(worker + 1));
    }
    for (unsigned worker = 0; worker < 16; ++worker) {
        auto* first = scratch.data() + layout.CodecOffset(worker);
        const size_t count = (worker % 2 == 0 ? layout.granule : layout.granule / 2) + 4096;
        assert(std::all_of(first, first + count, [worker](uint8_t v) { return v == worker + 1; }));
    }
}

int main()
{
    TestSlotLayout();
    TestLz4();
    TestSpillBlock();
    std::puts("LZ4 spill codec tests passed");
}
