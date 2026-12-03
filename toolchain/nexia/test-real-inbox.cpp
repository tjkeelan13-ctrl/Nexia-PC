#define GH_NEXIA_CRASH_COLLECTION_ENDPOINT L"https://nexia-pc-crash-intake.yummy-badge-3091.chatgpt.site/v1/crashes"
#include "gh_crash_delivery.h"
#include <cstdio>
bool Allowed(uint64_t p) noexcept { return p == 1; }
int main(int argc, char** argv) {
    if (argc != 2 || !ghcollect::ValidReportId(argv[1])) return 1;
    const std::string id = argv[1];
    ghsession::Result sample{};
    sample.outcome = ghsession::Outcome::Interrupted;
    sample.reason = ghsession::Reason::MissingExitEvidence;
    ghcollect::Trace trace;
    trace.Add(ghcollect::TraceEvent::GuestRead);
    const auto body = ghcollect::WithTrace(ghsession::ToJson(sample), trace);
    const auto send = [&] {
        auto r = ghcollect::PostPrivate(ghcollect::kEndpoint.path, body, id, Allowed, 1);
        const bool ack = ghcollect::AcceptedReceipt(r.status, id, r.receipt);
        std::printf("synthetic inbox HTTP=%lu matching receipt=%d native=%lu\n", r.status, ack, GetLastError());
        return ack ? r.status : 0;
    };
    if (send() != 201) return 8;
    return send() == 200 ? 0 : 9;
}
