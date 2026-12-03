#include "../src/loader/gh_crash_report_controls.h"
#include <cassert>
#include <cwchar>

int main() {
    using namespace ghreportui;
    using State = ghcollect::DeliveryState;
    constexpr auto receipt = "ae390fca-a6a3-4ca9-80c8-011223344557";
    assert(Describe({State::Sent, "invalid receipt"}).mark != Mark::Check);
    for (const auto state : {State::Empty, State::Ready, State::Queued, State::Sending, State::Sent,
                             State::Retry, State::Expired, State::StorageError}) {
        const auto message = Describe({state, receipt});
        assert((state == State::Sent) == (message.mark == Mark::Check));
        assert(Describe({state, {}}).mark != Mark::Check);
        const bool send = state == State::Ready || state == State::Queued ||
                          state == State::Retry || state == State::StorageError;
        assert((message.send != nullptr) == send);
        for (const bool exportZip : {false, true}) {
            const Menu menu(send, exportZip);
            assert(menu.count == 1 + int(exportZip) + int(send));
            auto selected = menu.Move(Action::Send, -1);
            assert(selected == (send ? Action::Send : Action::Sharing));
            for (int i = 0; i < menu.count; ++i) {
                assert(selected == menu.actions[i]);
                selected = menu.Move(selected, 1);
            }
            assert(selected == (exportZip ? Action::Export : Action::Sharing));
            for (int i = menu.count - 1; i >= 0; --i) {
                assert(selected == menu.actions[i]);
                selected = menu.Move(selected, -1);
            }
        }
    }
}
