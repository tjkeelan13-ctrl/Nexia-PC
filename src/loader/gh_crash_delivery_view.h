// Controller-visible status for the most recent reportable session.
#pragma once
#include <string>

namespace ghcollect {
enum class DeliveryState { Empty, Ready, Queued, Sending, Sent, Retry, Expired, StorageError };
struct DeliveryView {
    DeliveryState state = DeliveryState::Empty;
    std::string receipt; // Canonical inbox UUID, exposed only after acknowledgement.
};
}
