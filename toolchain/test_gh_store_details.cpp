#include "gh_store_details.h"
#include "gh_title_scroll.h"
#include "gh_trailer_playback.h"
#include <cassert>
#include <chrono>
#include <iostream>

static void TestTrailerSeeking()
{
    using Span = std::chrono::duration<int64_t, std::ratio<1, ghtrailer::ticksPerSecond>>;
    using namespace std::chrono_literals;
    struct Range { Span Start, End; };
    struct Session {
        Span position{};
        int seeks = 0;
        Span Position() const { return position; }
        void Position(Span target) { ++seeks; position = target; }
        // A paused session also supports Position. No play/pause call is needed.
    } session;
    const std::vector<Range> file;
    auto skip = [&](int direction, const std::vector<Range>& ranges, Span duration) {
        const auto pos = session.Position().count();
        ghtrailer::Skip(session, ghtrailer::WindowAt(ranges, pos, duration.count()), pos, direction);
    };
    session.position = 13375ms;
    skip(1,file,24s); assert(session.position == 23375ms);
    skip(1,file,24s); assert(session.position == 24s);
    skip(1,file,24s); assert(session.seeks == 2);
    skip(-1,file,24s); assert(session.position == 14s);
    skip(-1,file,24s); skip(-1,file,24s); assert(session.position == 0s);
    skip(-1,file,24s); assert(session.seeks == 5);
    // Non-seekable/unknown-length sources have no valid window. A DVR
    // playlist with an unknown duration can still supply seekable ranges.
    ghtrailer::Skip(session, {}, 0, 1);
    skip(1,file,Span::max()); skip(1,file,0s); assert(session.seeks == 5);
    const std::vector<Range> windows{{5s,12s}, {16s,40s}};
    session.position = 8s; skip(-1,windows,0s); assert(session.position == 5s);
    skip(1,windows,0s); assert(session.position == 12s);
    session.position = 14s; skip(1,windows,50s); assert(session.seeks == 7);
    // Reject ambiguous input and saturate even at the upper TimeSpan bound.
    session.position = Span::max()-Span{2};
    skip(0,file,Span::max()-Span{1}); assert(session.seeks == 7);
    skip(1,file,Span::max()-Span{1}); assert(session.position == Span::max()-Span{1});
}

int main(int argc, char** argv) {
    TestTrailerSeeking();
    using ghtrailer::Action;
    assert(ghtrailer::Select(false,false,false,false)==Action::Start);
    assert(ghtrailer::Select(true,false,false,false)==Action::Fullscreen);
    assert(ghtrailer::Select(true,false,false,true)==Action::Toggle);
    assert(ghtrailer::Select(true,false,true,true)==Action::Start);
    assert(ghtrailer::Select(true,true,false,true)==Action::Store);
    ghtrailer::Clock clock;
    constexpr int64_t sec = 10000000;
    assert(clock.Label()==L"--:-- / --:--");
    clock.Observe(3*sec+125,0,false); assert(clock.Label()==L"0:03 / --:--");
    clock.Observe(4*sec,INT64_MAX,false); assert(clock.Label()==L"0:04 / --:--");
    clock.Observe(71*sec,3725*sec,false); assert(clock.Label()==L"1:11 / 1:02:05");
    clock.Observe(72*sec,-1,false); assert(clock.Label()==L"1:12 / 1:02:05");
    clock.Observe(0,0,true); assert(clock.Label()==L"1:02:05 / 1:02:05");
    ghtrailer::Clock stream;
    stream.Observe(74*sec,0,false);
    stream.Observe(0,0,true); assert(stream.Label()==L"1:14 / --:--");
    using namespace ghstore;
    const std::string sample = R"({"response":{"store_items":[{"success":1,"appid":17,"visible":true,
        "basic_info":{"short_description":"A &amp; B<br>   hardware test","developers":[{"name":"Test Studio"}]},
        "reviews":{"summary_filtered":{"review_count":2345,"percent_positive":81,"review_score_label":"Positive"}},
        "trailers":{"highlights":[
          {"all_ages":false,"trailer_name":"hidden","adaptive_trailers":[{"encoding":"hls_h264","cdn_path":"17/hidden.m3u8"}]},
          {"all_ages":true,"trailer_name":"Test clip","adaptive_trailers":[{"encoding":"hls_h264","cdn_path":"17/a/abc/hls_264_master.m3u8"}]},
          {"all_ages":true,"trailer_name":"Duplicate","adaptive_trailers":[{"encoding":"hls_h264","cdn_path":"17/a/abc/hls_264_master.m3u8"}]}]}}]}})";
    Details d;
    assert(Parse(17, sample, d) && d.description == "A & B hardware test" && d.developer == "Test Studio");
    assert(d.reviewCount == 2345 && d.positive == 81 && d.reviewLabel == "Positive");
    assert(d.trailers.size() == 1 && d.trailers[0].name == "Test clip");
    assert(d.trailers[0].url == "https://video.akamai.steamstatic.com/store_trailers/17/a/abc/hls_264_master.m3u8");
    for (auto path : {"17/../x.m3u8","77/sample.m3u8","17/%2e%2e/x.m3u8","https://invalid.local/x.m3u8",
                      "17//x.m3u8","17/a#m.m3u8","17/a\\b.m3u8","17/big.m3u8?x"}) {
        assert(TrailerUrl(17,path,".m3u8").empty());
    }
    assert(!Parse(18,sample,d));
    auto hidden = sample; hidden.replace(hidden.find("\"visible\":true"),14,"\"visible\":false"); assert(!Parse(17,hidden,d));
    auto invalidScore = sample; invalidScore.replace(invalidScore.find(":81,"),4,":101,");
    assert(Parse(17,invalidScore,d) && d.positive < 0 && d.reviewCount == 0);
    assert(!Parse(17,std::string(MaxDocument+1,'x'),d));
    assert(Plain("A\xE2\x82\xAC", 3) == "A");
    const std::string basic = R"({"17":{"success":true,"data":{"steam_appid":17,"short_description":"Owned title"}}})";
    assert(BasicDescription(17, basic) == "Owned title" && BasicDescription(18, basic).empty());
    ghtitle::Scroll page;
    // A long description is reachable without skipping text. Every trailer
    // is actionable, including the last two that share a viewport at the end.
    page.Build(3000, 800, 2440, 180, 3);
    float lastOffset = 0;
    int trailer = 0;
    while (page.index + 1 < static_cast<int>(page.stops.size())) {
        page.Move(1);
        auto stop = page.Current();
        assert(stop.offset >= lastOffset && stop.offset - lastOffset <= 465);
        if (stop.trailer >= 0) assert(stop.trailer == trailer++);
        lastOffset = stop.offset;
    }
    assert(lastOffset == 2200 && trailer == 3);
    assert(page.Offset(1000, true) == 0.f);
    assert(page.Offset(1050, true) > 0.f && page.Offset(1050, true) < lastOffset);
    assert(page.Offset(1150, true) == lastOffset);
    page.Move(1);
    assert(page.Current().trailer == 2);
    while (page.index > 0) page.Move(-1);
    assert(page.Current().offset == 0 && page.Current().trailer == -1);
    page.Build(2400, 600, 1600, 220, 2, 440, 1370);
    assert(page.stops[page.aboutIndex].offset == 410 && page.stops[page.reviewIndex].offset == 1340);
    assert(page.stops[page.aboutIndex].trailer < 0 && page.stops[page.reviewIndex].trailer < 0);
    page.Section(-1); assert(page.index == 0);
    page.Section(1); assert(page.index == page.aboutIndex);
    page.Section(1); assert(page.index == page.reviewIndex);
    page.Section(1); assert(page.Current().trailer == 0);
    page.Section(1); assert(page.Current().trailer == 0);
    page.Section(-1); assert(page.index == page.reviewIndex);
    page.Section(-1); assert(page.index == page.aboutIndex);
    page.Section(-1); assert(page.index == 0);
    page.Build(550, 900, 180, 90, 2);
    page.Section(1); assert(page.Current().trailer == 0);
    page.Section(-1); assert(page.index == 0);
    assert(page.stops.size() == 3 && page.Current().offset == 0);
    page.Move(1); assert(page.Current().trailer == 0 && page.Current().offset == 0);
    page.Move(1); assert(page.Current().trailer == 1);
    page.Build(240, 900, 0, 0, 0);
    assert(page.index == 0 && page.stops.size() == 1);
    if (argc > 1) {
        std::string packet((std::istreambuf_iterator<char>(std::cin)), {});
        assert(Parse(static_cast<uint32_t>(std::stoul(argv[1])),packet,d));
        std::cout << "live description bytes=" << d.description.size() << " reviewers=" << d.reviewCount
                  << " eligible trailers=" << d.trailers.size() << "\n";
    }
    std::cout << "Steam title summaries, rating scope, trailer validation and safe offline parsing passed\n";
}
