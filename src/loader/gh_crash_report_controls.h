// Private report screen copy and controller selection are shared with host regressions.
#pragma once
#include "gh_crash_delivery_view.h"

namespace ghreportui {
enum class Action { Send, Sharing, Export };
enum class Mark { Envelope, Clock, Check, Warning };
struct Message {
    const wchar_t* title;
    const wchar_t* text;
    const wchar_t* send;
    Mark mark;
};
inline Message Describe(const ghcollect::DeliveryView& view)
{
    using S = ghcollect::DeliveryState;
    switch (view.state) {
    case S::Empty:
        return {L"No crash report available", L"A failed game session makes a report available here.", nullptr, Mark::Envelope};
    case S::Ready:
        return {L"Crash report ready", L"Send the latest failure to the private Nexia PC inbox.", L"Send crash report", Mark::Envelope};
    case S::Queued:
        return {L"Waiting to send", L"The report is saved on this console and has no receipt yet.", L"Send now", Mark::Clock};
    case S::Sending:
        return {L"Sending crash report", L"Waiting for the private inbox to confirm delivery.", nullptr, Mark::Clock};
    case S::Sent:
        if (ghcollect::ConfirmedReceipt(view))
            return {L"Crash report received", L"The private Nexia PC inbox confirmed delivery.", nullptr, Mark::Check};
        [[fallthrough]];
    case S::Retry:
        return {L"Delivery unconfirmed", L"The inbox has not returned a receipt. Check your connection and retry.", L"Retry send", Mark::Warning};
    case S::Expired:
        return {L"Report expired", L"This session is past the three-day reporting window.", nullptr, Mark::Clock};
    case S::StorageError:
        return {L"Could not save report", L"Nexia could not update local report storage. Retry when storage is available.", L"Retry send", Mark::Warning};
    }
    return {L"Report unavailable", L"", nullptr, Mark::Warning};
}

struct Menu {
    Action actions[3];
    int count = 0;
    Menu(bool send, bool exportZip)
    {
        if (send) actions[count++] = Action::Send;
        actions[count++] = Action::Sharing;
        if (exportZip) actions[count++] = Action::Export;
    }
    int Index(Action action) const {
        for (int i = 0; i < count; ++i) if (actions[i] == action) return i;
        return 0;
    }
    Action Move(Action action, int delta) const {
        const int next = Index(action) + delta;
        return actions[next < 0 ? 0 : next >= count ? count - 1 : next];
    }
};
}
