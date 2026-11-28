// Pure device discovery, snapshots and independent assignment. The provider key
// stays inside the roster. Readers get process-local IDs and normalized state.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace ghinput {

using DeviceId = uint32_t;
using ProviderKey = uint64_t;

enum class PlayerId : uint8_t { One, Two };

struct PadValues {
    uint16_t buttons = 0;
    float leftTrigger = 0, rightTrigger = 0;
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0;
};

struct PadObservation {
    ProviderKey key = 0;
    PadValues values;
};

struct DeviceSnapshot {
    DeviceId id = 0;
    uint32_t generation = 0;
    uint64_t sequence = 0, sampleTimeMs = 0;
    bool connected = false;
    PadValues values;
};

struct AssignmentEvent {
    PlayerId player = PlayerId::One;
    DeviceId device = 0;
    uint64_t revision = 0, sampleTimeMs = 0;
};

class PadStartupBackoff {
public:
    bool Ready(uint64_t now) const { return now - failedAt >= delayMs; }

    bool RecordFailure(uint64_t now)
    {
        const bool first = delayMs == 0;
        failedAt = now;
        delayMs = first ? 250 : (std::min)(delayMs * 2, uint64_t{4000});
        return first;
    }

private:
    uint64_t failedAt = 0, delayMs = 0;
};

class PadRoster {
public:
    static constexpr size_t MaxConnected = 4;
    static constexpr size_t PlayerCount = 2;

    void Update(std::span<const PadObservation> observed, uint64_t now, bool assignmentMode = false)
    {
        ++sequence;
        std::array<const PadObservation*, MaxConnected> unique{};
        size_t count = 0;
        for (const auto& reading : observed) {
            if (!reading.key) continue;
            bool duplicate = false;
            for (size_t i = 0; i < count; ++i)
                duplicate |= unique[i]->key == reading.key;
            if (duplicate) continue;
            unique[count++] = &reading;
            if (count == unique.size()) break;
        }
        for (auto& entry : entries) {
            if (!entry.snapshot.connected) continue;
            bool present = false;
            for (size_t i = 0; i < count; ++i)
                present |= unique[i]->key == entry.key;
            if (!present) Publish(entry, false, {}, now);
        }
        for (size_t i = 0; i < count; ++i) {
            const auto& reading = *unique[i];
            auto* entry = FindKey(reading.key);
            if (!entry) entry = Allocate(reading.key);
            if (entry) Publish(*entry, true, Normalize(reading.values), now);
        }

        for (auto& entry : entries) {
            if (!entry.snapshot.connected) continue;
            for (size_t slot = 0; slot < players.size(); ++slot) {
                if (!players[slot] && !manuallyAssigned[slot] && !IsAssigned(entry.snapshot.id))
                    players[slot] = entry.snapshot.id;
            }
            // Menu + one direction claims a slot only while the input hub owns
            // the gesture. A chord already held on entry or reconnect is inert.
            const uint16_t buttons = entry.snapshot.values.buttons;
            constexpr uint16_t menu = 0x0010, left = 0x0004, right = 0x0008;
            const auto direction = static_cast<uint16_t>((buttons & menu) ? buttons & (left | right) : 0);
            if (assignmentMode && wasAssigning && entry.wasConnected && !entry.gesture) {
                if (direction == left) Claim(entry.snapshot.id, PlayerId::One, now);
                if (direction == right) Claim(entry.snapshot.id, PlayerId::Two, now);
            }
            entry.gesture = direction;
            entry.wasConnected = true;
        }
        wasAssigning = assignmentMode;
    }

    bool AssignDevice(DeviceId id, PlayerId player)
    {
        const auto index = static_cast<size_t>(player);
        const auto device = ReadSnapshot(id);
        if (index >= players.size() || !device.connected) return false;
        for (size_t old = 0; old < players.size(); ++old) {
            if (old != index && players[old] == id) {
                players[old] = players[index];
                manuallyAssigned[old] = true;
            }
        }
        players[index] = id;
        manuallyAssigned[index] = true;
        return true;
    }

    bool UnassignDevice(DeviceId id)
    {
        if (!id) return false;
        for (size_t i = 0; i < players.size(); ++i) {
            if (players[i] != id) continue;
            players[i] = 0;
            manuallyAssigned[i] = true;
            return true;
        }
        return false;
    }

    DeviceId DeviceFor(PlayerId player) const
    {
        const auto index = static_cast<size_t>(player);
        return index < players.size() ? players[index] : 0;
    }

    DeviceSnapshot ReadSnapshot(DeviceId id) const
    {
        if (id)
            for (auto& entry : entries)
                if (entry.snapshot.id == id) return entry.snapshot;
        return {};
    }

    DeviceSnapshot PlayerSnapshot(PlayerId player) const { return ReadSnapshot(DeviceFor(player)); }

    std::array<DeviceId, MaxConnected> EnumerateDevices() const
    {
        std::array<DeviceId, MaxConnected> result{};
        size_t index = 0;
        for (const auto& entry : entries)
            if (entry.snapshot.connected) result[index++] = entry.snapshot.id;
        return result;
    }

    AssignmentEvent LastAssignment() const { return lastAssignment; }

private:
    struct Entry {
        ProviderKey key = 0;
        DeviceSnapshot snapshot;
        uint16_t gesture = 0;
        bool wasConnected = false;
    };

    std::array<Entry, MaxConnected + PlayerCount> entries{};
    std::array<DeviceId, PlayerCount> players{};
    std::array<bool, PlayerCount> manuallyAssigned{};
    DeviceId nextId = 0;
    uint64_t sequence = 0;
    bool wasAssigning = false;
    AssignmentEvent lastAssignment;

    static PadValues Normalize(PadValues values)
    {
        auto clamp = [](float x, float low) {
            return std::isfinite(x) ? std::clamp(x, low, 1.f) : 0.f;
        };
        values.leftTrigger = clamp(values.leftTrigger, 0.f);
        values.rightTrigger = clamp(values.rightTrigger, 0.f);
        values.leftX = clamp(values.leftX, -1.f);
        values.leftY = clamp(values.leftY, -1.f);
        values.rightX = clamp(values.rightX, -1.f);
        values.rightY = clamp(values.rightY, -1.f);
        return values;
    }

    bool IsAssigned(DeviceId id) const
    {
        return id != 0 && (players[0] == id || players[1] == id);
    }

    Entry* FindKey(ProviderKey key)
    {
        for (auto& entry : entries)
            if (entry.key == key) return &entry;
        return nullptr;
    }

    Entry* Allocate(ProviderKey key)
    {
        Entry* oldest = nullptr;
        for (auto& entry : entries) {
            if (entry.snapshot.connected || IsAssigned(entry.snapshot.id)) continue;
            if (!oldest || entry.snapshot.sequence < oldest->snapshot.sequence)
                oldest = &entry;
        }
        if (oldest) {
            *oldest = {};
            oldest->key = key;
            oldest->snapshot.id = ++nextId;
        }
        return oldest;
    }

    void Publish(Entry& entry, bool connected, PadValues values, uint64_t now)
    {
        auto& previous = entry.snapshot;
        previous.generation += previous.connected != connected;
        previous.connected = connected;
        previous.values = values;
        previous.sequence = sequence;
        previous.sampleTimeMs = now;
        if (!connected) {
            entry.wasConnected = false;
            entry.gesture = 0;
        }
    }

    void Claim(DeviceId id, PlayerId player, uint64_t now)
    {
        if (AssignDevice(id, player))
            lastAssignment = {player, id, lastAssignment.revision + 1, now};
    }
};

} // namespace ghinput
