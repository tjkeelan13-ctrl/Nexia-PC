#include "gh_workshop.h"
#include <cassert>
#include <cstdio>

using namespace ghws;

int main() {
    const std::string rows = "1\t55\t99\t19\tC:\\Workshop\\1\tMap one\n"
                             "2\t66\t33\t20\tC:\\Workshop\\2\tMap two\n";
    Policy active;
    assert(MountList(rows,active)==rows);
    Policy changed;
    changed.disabled.insert(1);
    Policy loaded;
    assert(ParsePolicy(Serialize(changed),loaded));
    assert(!loaded.Mount(1) && loaded.Mount(2));
    assert(MountList(rows,loaded)==rows.substr(rows.find('\n')+1));
    assert(MountList("bogus\tname\n+1\tfake\n2\tdata",loaded)=="2\tdata\n");
    assert(ActiveInventory(rows,loaded)=="#disabled\t1\n"+MountList(rows,loaded));
    changed.paused=true;
    assert(ParsePolicy(Serialize(changed),loaded));
    assert(MountList(rows,loaded).empty() && loaded.disabled.count(1));
    assert(ActiveInventory(rows,loaded)=="#paused\n");
    loaded.paused=false;
    assert(loaded.Mount(2) && !loaded.Mount(1));
    assert(rows.starts_with("1\t55")); // the full install inventory stays intact
    for (const auto* invalid : {"", "paused", "nexia.workshop/1\nactive\n1",
             "nexia.workshop/1\nactive\n1\n1\n", "nexia.workshop/1\nactive\n0\n",
             "nexia.workshop/1\nactive\n18446744073709551616\n",
             "nexia.workshop/1\nactive\n021\n"}) {
        assert(!ParsePolicy(invalid,loaded) && !loaded.Mount(1));
    }
    auto huge=Serialize(active);
    for (size_t i=1;i<=MaxItems+1;++i) huge+=std::to_string(i)+'\n';
    assert(!ParsePolicy(huge,loaded));
    const std::string url="https://images.steamusercontent.com/ugc/123/";
    assert(PictureURL(url));
    for (const auto* bad : {"http://images.steamusercontent.com/foo",
        "https://images.steamusercontent.com.evil.example/a", "https://attacker@images.steamusercontent.com/a",
        "https://images.steamusercontent.com/a#x","https://images.steamusercontent.com/",
        "https://images.steamusercontent.com/a\\b", "https://127.0.0.1/workshop"}) assert(!PictureURL(bad));
    std::vector<std::string> images;
    AddPicture(images,url); AddPicture(images,url);
    assert(images.size()==1);
    for (size_t i=0;i<30;++i) AddPicture(images,url+std::to_string(i));
    assert(images.size()==MaxPictures && images.front()==url);
    Snapshot snapshot;
    assert(snapshot.Page(3,{1,2})==Snapshot::More);
    assert(snapshot.Page(3,{3})==Snapshot::Complete);
    assert(Snapshot{}.Page(0,{})==Snapshot::Complete);
    assert(Snapshot{}.Page(5001,{1})==Snapshot::Invalid);
    assert(Snapshot{}.Page(2,{7,7})==Snapshot::Invalid);
    assert(Snapshot{}.Page(1,{0})==Snapshot::Invalid);
    assert(Snapshot{}.Page(1,{1,2})==Snapshot::Invalid);
    assert(Snapshot{}.Page(1,{})==Snapshot::Invalid);
    Snapshot changing;
    assert(changing.Page(2,{7})==Snapshot::More);
    assert(changing.Page(1,{8})==Snapshot::Invalid);
    std::vector<uint64_t> batch{9,2,9,3,2};
    assert(PrepareBatch(batch) && (batch==std::vector<uint64_t>{2,3,9}));
    batch.push_back(0);
    assert(!PrepareBatch(batch));
    batch.clear(); assert(!PrepareBatch(batch));
    batch.resize(MaxItems+1,1); assert(!PrepareBatch(batch));
    puts("Workshop policy round trips, mount filters, gallery, snapshots and batch selection passed");
}
