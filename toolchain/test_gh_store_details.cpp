#include "gh_store_details.h"
#include <cassert>
#include <iostream>

int main(int argc, char** argv) {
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
    if (argc > 1) {
        std::string packet((std::istreambuf_iterator<char>(std::cin)), {});
        assert(Parse(static_cast<uint32_t>(std::stoul(argv[1])),packet,d));
        std::cout << "live description bytes=" << d.description.size() << " reviewers=" << d.reviewCount
                  << " eligible trailers=" << d.trailers.size() << "\n";
    }
    std::cout << "Steam title summaries, rating scope, trailer validation and safe offline parsing passed\n";
}
