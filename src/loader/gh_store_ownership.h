// Observe the launcher's ordinary authenticated library refresh from the store.
// A browser activation, a local install or a cached product card grants no license.
#pragma once
#include "gh_store_link.h"

class LuiStoreOwnershipCheck {
    using Ownership = ghstorelink::Ownership;
public:
    explicit LuiStoreOwnershipCheck(uint32_t app) : app_(app) {}

    Ownership Start() {
        LuiPollLibraryRefresh();
        generation_ = g_luiSteamAccountGeneration.load();
        job_.reset();
        status_ = Ownership::SignInRequired;
        if (!app_) return status_ = Ownership::Unavailable;
        if (LuiSteamQrRequired()) return status_;
        for (int slot = 0; slot < g_luiAddonN; ++slot) {
            const auto& addon = g_luiAddons[slot];
            if (!addon.signedIn || !ghsteamlib::IsLibraryProvider(addon.api)) continue;
            status_ = Ownership::Unavailable;
            if (!addon.library || !ghsteamlib::CanRefreshLibrary(*addon.library)) continue;
            joinedEarlierRequest_ = bool(g_luiLibraryRefresh);
            LuiRefreshLibrary(slot); // Reuse an in-flight request, including offline retries.
            job_ = g_luiLibraryRefresh;
            if (job_) return Poll();
            break;
        }
        return status_;
    }

    Ownership Poll() {
        if (status_ == Ownership::Idle) return status_;
        if (generation_ != g_luiSteamAccountGeneration.load()) return Finish(Ownership::AccountChanged);
        if (LuiSteamQrRequired()) return Finish(Ownership::SignInRequired);
        if (!job_) return status_;
        if (!job_->done.load()) return status_ = job_->waiting.load() ? Ownership::WaitingForSteam : Ownership::Checking;

        // Let the normal launcher consume this result too. It marks its library
        // dirty and handles a concurrent account replacement or rejection.
        LuiPollLibraryRefresh();
        if (generation_ != g_luiSteamAccountGeneration.load()) return Finish(Ownership::AccountChanged);
        if (LuiSteamQrRequired()) return Finish(Ownership::SignInRequired);
        if (job_->result != 0 || job_->slot < 0 || job_->slot >= g_luiAddonN)
            return Finish(Ownership::Unavailable);
        const auto& addon = g_luiAddons[job_->slot];
        const auto* source = addon.library;
        if (!addon.signedIn || !source || !ghsteamlib::CanRefreshLibrary(*source))
            return Finish(Ownership::SignInRequired);

        struct Match { uint32_t app; const char* provider; bool found; } match{app_, source->id, false};
        source->enumerate(&match, [](void* context, const GhAddonRow* row) {
            auto& m = *static_cast<Match*>(context);
            if (row && GH_ROW_HAS(row, app) && row->app == m.app && ghsteamlib::IsOwnedRow(m.provider, true, *row))
                m.found = true;
        });
        // A request started before checkout might have fetched the old list.
        // On a miss from that request, ask once more for the current account.
        if (!match.found && joinedEarlierRequest_) {
            joinedEarlierRequest_ = false;
            LuiRefreshLibrary(job_->slot);
            job_ = g_luiLibraryRefresh;
            return status_ = job_ ? Ownership::Checking : Ownership::Unavailable;
        }
        return Finish(match.found ? Ownership::Owned : Ownership::NotFound);
    }

private:
    Ownership Finish(Ownership result) {
        job_.reset();
        return status_ = result;
    }

    uint32_t app_;
    unsigned generation_ = 0;
    bool joinedEarlierRequest_ = false;
    Ownership status_ = Ownership::Idle;
    std::shared_ptr<ghsteamlib::LibraryRefresh> job_;
};
