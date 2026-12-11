#include "gh_steam_reauth.h"
#include <cassert>
#include <thread>

int main()
{
    ghsteamlib::Reauthentication account;
    unsigned generation = 12;
    assert(!account.Blocked(generation) && !account.TakePrompt(false));
    assert(!account.Due(60000));
    account.Schedule(4000);
    assert(!account.Due(4000 + account.CheckIntervalMs - 1));
    assert(account.Due(4000 + account.CheckIntervalMs));
    // A response from an earlier login, even for the same user, is obsolete.
    account.Report(generation - 1);
    assert(!account.Blocked(generation));
    std::thread worker([&] { account.Report(generation); });
    worker.join();
    assert(account.Blocked(generation) && account.Require());
    ++generation;
    assert(account.Blocked(generation) && !account.Due(10000000));
    // Wait for the old request to leave the provider. B consumes only this
    // presentation and leaves authentication required until a QR succeeds.
    assert(!account.TakePrompt(true) && account.TakePrompt(false));
    assert(!account.TakePrompt(false) && !account.Require() && account.Blocked(generation));
    account.Clear();
    assert(!account.Blocked(++generation) && !account.TakePrompt(false));
    account.Report(generation);
    assert(account.Rejected(generation) && account.Require() && account.TakePrompt(false));
}
