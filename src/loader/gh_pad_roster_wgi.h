// Windows adapter for the optional roster. WGI is used only by the existing
// background poller. UI and guest code never get the provider identity.
#pragma once

#include "gh_pad_roster.h"

static std::atomic<bool> g_nexiaPadRosterEnabled{false};
static std::atomic<bool> g_nexiaPadAssignmentOpen{false};
static ghinput::PadRoster g_nexiaPadRoster;

struct GhPadRosterView {
    std::array<ghinput::DeviceSnapshot, ghinput::PadRoster::PlayerCount> players;
    ghinput::AssignmentEvent assignment;
};

static GhPadRosterView GhPadRosterViewLocked()
{
    return {
        {g_nexiaPadRoster.PlayerSnapshot(ghinput::PlayerId::One),
         g_nexiaPadRoster.PlayerSnapshot(ghinput::PlayerId::Two)},
        g_nexiaPadRoster.LastAssignment(),
    };
}

static GhPadRosterView GhReadPadRoster()
{
    std::lock_guard<std::mutex> lock(g_padMutex);
    return GhPadRosterViewLocked();
}

static void GhNeutralPadRoster()
{
    std::lock_guard<std::mutex> lock(g_padMutex);
    g_nexiaPadRoster.Update({}, GetTickCount64());
}

// Keep canonical COM references in a bounded cache so an interface address
// cannot be recycled as a different device while its fallback key is live.
static ghinput::ProviderKey GhPadProviderKey(const WGI::Gamepad& pad)
{
    struct Identity {
        winrt::com_ptr<::IUnknown> canonical;
        ghinput::ProviderKey key = 0;
        uint64_t lastSeen = 0;
    };
    static std::array<Identity, 8> cache;
    static uint64_t clock = 0, nextFallback = 0;
    static const uint64_t salt = GetTickCount64();
    const auto identity = pad.as<::IUnknown>();
    if (!identity) return 0;
    ++clock;
    for (auto& known : cache) {
        if (known.canonical.get() != identity.get()) continue;
        known.lastSeen = clock;
        return known.key;
    }

    ghinput::ProviderKey key = ++nextFallback;
    try {
        const auto raw = WGI::RawGameController::FromGameController(pad);
        const auto providerId = raw ? raw.NonRoamableId() : winrt::hstring{};
        if (!providerId.empty()) {
            // WGI can create a new COM object when a physical device rejoins.
            // Its identifier is hashed for this process and never kept or logged.
            uint64_t hash = 14695981039346656037ull ^ salt;
            for (wchar_t unit : providerId) {
                hash ^= static_cast<uint16_t>(unit);
                hash *= 1099511628211ull;
            }
            key = hash | (1ull << 63);
        }
    } catch (...) {
        // An unavailable hardware key leaves object identity working until
        // the controller rejoins as a new object.
    }
    auto oldest = std::min_element(cache.begin(), cache.end(),
        [](const Identity& a, const Identity& b) { return a.lastSeen < b.lastSeen; });
    *oldest = {identity, key, clock};
    return key;
}

static void GhUpdatePadRoster(
    const winrt::Windows::Foundation::Collections::IVectorView<WGI::Gamepad>& pads)
{
    std::array<ghinput::PadObservation, ghinput::PadRoster::MaxConnected> observations{};
    size_t count = 0;
    const auto size = (std::min)(pads.Size(), static_cast<uint32_t>(observations.size()));
    for (uint32_t i = 0; i < size; ++i) {
        try {
            auto pad = pads.GetAt(i);
            const auto key = GhPadProviderKey(pad);
            if (!key) continue;
            bool duplicate = false;
            for (size_t j = 0; j < count; ++j)
                duplicate |= observations[j].key == key;
            if (duplicate) continue;

            GhWgiPadReading raw{};
            void* abi = winrt::get_abi(pad);
            if (!abi) continue;
            auto* vtable = *static_cast<void***>(abi);
            if (g_realWgiPadRead && vtable[8] == reinterpret_cast<void*>(&Hook_WgiPadRead)) {
                // The guest hook masks the pad while an overlay owns input.
                // Read the real state for this particular controller.
                if (FAILED(g_realWgiPadRead(abi, &raw))) continue;
            } else {
                GhWgiHostPollGuard hostPoll;
                const auto r = pad.GetCurrentReading();
                raw = {r.Timestamp, static_cast<uint32_t>(r.Buttons), r.LeftTrigger, r.RightTrigger,
                       r.LeftThumbstickX, r.LeftThumbstickY, r.RightThumbstickX, r.RightThumbstickY};
            }
            observations[count++] = {key, {
                GhWgiButtonsToXi(raw.Buttons), static_cast<float>(raw.LeftTrigger),
                static_cast<float>(raw.RightTrigger), static_cast<float>(raw.LeftThumbstickX),
                static_cast<float>(raw.LeftThumbstickY), static_cast<float>(raw.RightThumbstickX),
                static_cast<float>(raw.RightThumbstickY),
            }};
        } catch (...) {
            // A device can disappear between enumeration and the read. Keep
            // the other devices active and let this one publish neutral state.
        }
    }

    GhPadRosterView before, after;
    {
        std::lock_guard<std::mutex> lock(g_padMutex);
        before = GhPadRosterViewLocked();
        g_nexiaPadRoster.Update(std::span(observations.data(), count), GetTickCount64(),
            g_nexiaPadAssignmentOpen.load(std::memory_order_relaxed));
        after = GhPadRosterViewLocked();
    }
    static unsigned loggedTransitions = 0;
    for (size_t i = 0; i < after.players.size(); ++i) {
        const auto& prior = before.players[i];
        const auto& current = after.players[i];
        if (current.id != prior.id || current.generation != prior.generation) {
            if (loggedTransitions < 80) {
                ++loggedTransitions;
                Diag("INPUT roster player=" + std::to_string(i + 1) +
                     " device=" + std::to_string(current.id) +
                     " generation=" + std::to_string(current.generation) +
                     " connected=" + std::to_string(current.connected));
            }
        }
    }
}
