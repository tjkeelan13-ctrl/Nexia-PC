#include "gh_download_redraw.h"

#include <cassert>

int main()
{
    GhDownloadRedraw redraw;
    assert(redraw.Due(0, false));
    for (unsigned tick = 1; tick < 200; ++tick) assert(!redraw.Due(tick, false));
    assert(redraw.Due(200, false));
    assert(!redraw.Due(200, false));
    assert(redraw.Due(201, true));  // A phase change, terminal update or cancellation.
    assert(redraw.Due(201, true));  // Distinct transitions can occur on the same tick.
    assert(!redraw.Due(400, false));
    assert(redraw.Due(401, false));

    GhDownloadRedraw nextAcquisition;
    assert(nextAcquisition.Due(402, false));
}
