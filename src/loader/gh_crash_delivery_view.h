// Controller-visible status for the most recent reportable session.
#pragma once
#include <string>
#include <string_view>

namespace ghcollect {
inline bool ValidReportId(std::string_view id)
{
    if (id.size() != 36 || id[14] != '4' || std::string_view("89ab").find(id[19]) == std::string_view::npos)
        return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (id[i] != '-') return false;
        } else if (!(id[i] >= '0' && id[i] <= '9') && !(id[i] >= 'a' && id[i] <= 'f')) return false;
    }
    return true;
}

enum class DeliveryState { Empty, Ready, Queued, Sending, Sent, Retry, Expired, StorageError };
struct DeliveryView {
    DeliveryState state = DeliveryState::Empty;
    std::string receipt; // Canonical inbox UUID, exposed only after acknowledgement.
};
inline bool ConfirmedReceipt(const DeliveryView& view)
{
    return view.state == DeliveryState::Sent && ValidReportId(view.receipt);
}
}
