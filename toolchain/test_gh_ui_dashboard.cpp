#include "../src/loader/gh_binding_preview.h"
#include "../src/loader/gh_metro_menu.h"
#include "../src/loader/gh_settings_menu.h"
#include "../src/loader/gh_manage_menu.h"
#include <set>
#include <vector>

#include <cassert>
#include <string_view>

using std::wstring_view;

#ifdef GH_NEXIA_CONSOLE_THEME
static_assert(wstring_view(GH_PRODUCT_HEADING) == L"NEXIA PC");
static_assert(wstring_view(GH_PRODUCT_NAME_W) == L"Nexia PC");
#else
static_assert(wstring_view(GH_PRODUCT_HEADING) == L"GREENHOUSE");
static_assert(wstring_view(GH_PRODUCT_NAME_W) == L"Greenhouse");
#endif

static_assert(wstring_view(GhDashboardLabelsFor(0, 0).title) == GH_PRODUCT_HEADING);
static_assert(wstring_view(GhDashboardLabelsFor(0, 0).breadcrumb) == L"Library  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(0, 1).breadcrumb) == L"Library  ›  Installed");
static_assert(wstring_view(GhDashboardLabelsFor(0, 2).breadcrumb) == L"Library  ›  Not installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, 0).title) == L"NEXIA PC");
static_assert(wstring_view(GhDashboardLabelsFor(1, 0).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(1, 1).breadcrumb) == L"Dashboard  ›  Installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, 2).breadcrumb) == L"Dashboard  ›  Not installed");
static_assert(wstring_view(GhDashboardLabelsFor(1, -1).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(1, 3).breadcrumb) == L"Dashboard  ›  All titles");
static_assert(wstring_view(GhDashboardLabelsFor(2, 0).title) == GH_PRODUCT_HEADING);

static void CheckMosaic()
{
    using enum GhDashboardAction;
    for (bool recent : {false,true}) for (bool diagnostic : {false,true}) {
        for (auto hub : {GhMetroHub::Home,GhMetroHub::System}) {
            GhMetroMenu menu(diagnostic);
            menu.SetRecent(recent);
            menu.SelectHub(hub,false);
            const auto b = menu.Board();
            std::set<GhDashboardAction> unique;
            for (int i=0;i<b.count;++i) assert(unique.insert(b.tiles[i].action).second);
            assert(!unique.contains(None));
            assert(unique.contains(Recent) == (recent && hub != GhMetroHub::System));
            const bool system = hub==GhMetroHub::System;
            assert(unique.contains(Settings)==system && unique.contains(Updates)==system);
            assert(unique.contains(Manage)==system && unique.contains(Diagnostics)==(system && diagnostic));
            for (auto game : {Library,Installed,Available,Search,Store}) assert(unique.contains(game)!=system);
            for (int x=0;x<5;++x) for (int y=0;y<b.rows;++y) {
                int hits = 0;
                for (int i=0;i<b.count;++i) {
                    const auto& t = b.tiles[i];
                    hits += x>=t.x && x<t.x+t.w && y>=t.y && y<t.y+t.h;
                }
                assert(hits==1 && b.At(x,y));
            }
            // Traverse from the default focus using only D-pad and A. A large
            // tile may remember a different entry cell even with the same action.
            std::set<GhDashboardAction> reached;
            std::vector<GhMetroMenu> states{menu};
            for (int depth=0;depth<8 && reached!=unique;++depth) {
                std::vector<GhMetroMenu> next;
                for (auto state: states) {
                    reached.insert(state.Apply(ghinput::Open));
                    for (auto direction: {ghinput::Up,ghinput::Down,ghinput::Left,ghinput::Right}) {
                        auto moved=state;
                        moved.Apply(direction);
                        if (moved.Hub()==hub && !moved.OnTabs() && moved.Focus()!=state.Focus()) next.push_back(moved);
                    }
                }
                states.swap(next);
            }
            assert(reached==unique);
            for (auto size : {GhMetroRect{35,25,1245,695},GhMetroRect{80,55,1840,1025}}) {
                for (float text : {1.f,1.4f}) {
                    const auto frame=GhMetroArrange(size,text,hub);
                    assert(frame.header.b < frame.board.t && frame.board.b < frame.footer.t);
                    assert(frame.tabs.back().r < size.r);
                    for (int i=0;i<b.count;++i) {
                        const auto r=frame.Tile(b.tiles[i]);
                        assert(r.l>=size.l && r.r<=size.r && r.b<=frame.board.b+0.01f && r.t>=frame.board.t);
                        auto pointer = menu;
                        assert(GhMetroClick(pointer,frame,(r.l+r.r)*.5f,(r.t+r.b)*.5f)==b.tiles[i].action);
                        assert(pointer.Focus()==b.tiles[i].action);
                        // An edge accepts a near miss, the centre of the gutter and corners do not.
                        assert(GhMetroClick(pointer,frame,r.r+frame.gap*.25f,(r.b+r.t)*.5f)==b.tiles[i].action);
                        assert(GhMetroClick(pointer,frame,r.r+frame.gap*.5f,(r.b+r.t)*.5f)==None);
                        assert(GhMetroClick(pointer,frame,r.r,r.b)==None);
                        for (int tab=0;tab<GhMetroHubCount;++tab) {
                            const auto rect=frame.tabs[tab];
                            assert(GhMetroClick(pointer,frame,(rect.l+rect.r)*.5f,(rect.t+rect.b)*.5f)==None);
                            assert(int(pointer.Hub())==tab && !pointer.OnTabs());
                        }
                        for(int j=0;j<i;++j) {
                            const auto other=frame.Tile(b.tiles[j]);
                            assert(r.r<=other.l || r.l>=other.r || r.b<=other.t || r.t>=other.b);
                        }
                    }
                }
            }
        }
    }
    GhMetroMenu baseline(true,false);
    for (bool recent : {true,false}) {
        baseline.SetRecent(recent);
        assert(!baseline.RestoreFocus(Store));
        for (int x=0;x<5;++x) assert(baseline.Board().At(x,2));
    }
    GhMetroMenu m(true);
    m.SetRecent(true);
    assert(m.Focus()==Library && !m.Revision());
    m.Apply(ghinput::Up); assert(m.OnTabs());
    m.Apply(ghinput::Right); assert(m.Hub()==GhMetroHub::System && m.OnTabs());
    m.Apply(ghinput::Down); assert(!m.OnTabs() && m.Focus()==Settings);
    m.Apply(ghinput::Right); m.Apply(ghinput::Down); assert(m.Focus()==Manage);
    const auto systemRevision=m.Revision();
    assert(!m.StepHub(1) && m.Revision()==systemRevision && m.Focus()==Manage);
    assert(m.StepHub(-1) && m.Focus()==Library && m.Hub()==GhMetroHub::Home);
    assert(!m.StepHub(-1) && m.Focus()==Library);
    m.Apply(ghinput::Right); assert(m.Focus()==Recent);
    m.StepHub(1); assert(m.Focus()==Manage && m.SelectionDirection()==1);
    m.Apply(ghinput::Back); assert(m.Focus()==Recent && m.Hub()==GhMetroHub::Home);
    assert(m.Apply(ghinput::Back)==None && m.Focus()==Recent);
    // Back leaves tab focus first, then returns to Home. It never opens the library.
    m.Apply(ghinput::PreviousTab);
    assert(m.Hub()==GhMetroHub::Home && m.Focus()==Recent);
    m.Apply(ghinput::NextTab);
    assert(m.Hub()==GhMetroHub::System && m.Focus()==Manage);
    m.SelectHub(GhMetroHub::System,true);
    m.Apply(ghinput::Back);
    assert(m.Hub()==GhMetroHub::System && m.Focus()==Manage);
    m.Apply(ghinput::Back | ghinput::NextTab | ghinput::Open);
    assert(m.Hub()==GhMetroHub::Home && m.Focus()==Recent);
    m.SetRecent(false); assert(m.Focus()==Available);
    m.SetRecent(true); assert(m.Focus()==Available); // keep the selected action across metadata refresh
    m.Apply(ghinput::Right);
    assert(m.Focus()==Settings && m.SelectionDirection()==1); // entered System at the bottom left
    m.Apply(ghinput::Right); assert(m.Focus()==Diagnostics);
    const auto edgeRevision=m.Revision();
    m.Apply(ghinput::Right); assert(m.Focus()==Diagnostics && edgeRevision==m.Revision());
    m.Apply(ghinput::Left); assert(m.Focus()==Settings);
    m.Apply(ghinput::Left); assert(m.Focus()==Available);
    m.Apply(ghinput::Up); assert(m.Focus()==Recent);
    const auto prior=m.Revision();
    m.Apply(ghinput::Left|ghinput::Right);
    assert(m.Focus()==Recent && prior==m.Revision());

    // Check the same path with the production stick gate and repeat timer.
    ghinput::MenuController controller;
    GhMetroMenu stick;
    controller.Poll({0,0,0,true},{},0);
    stick.Apply(controller.Poll({0,24000,0,true},{},1));
    assert(stick.Focus()==Available);
    stick.Apply(controller.Poll({0,24000,0,true},{},200));
    assert(stick.Hub()==GhMetroHub::Home);
    stick.Apply(controller.Poll({0,24000,0,true},{},321));
    assert(stick.Hub()==GhMetroHub::System && stick.Focus()==Settings);
    for (bool analog : {false,true}) {
        auto goBack = stick;
        ghinput::MenuController nav;
        const uint16_t left = analog ? 0 : ghinput::DpadLeft;
        const int16_t x = analog ? -24000 : 0;
        nav.Poll({0,0,0,true},{},0);
        for (uint32_t t : {1u,30u,60u}) {
            goBack.Apply(nav.Poll({left,x,0,true},{},t));
            assert(goBack.Hub()==GhMetroHub::Home && goBack.Focus()==(t==1 ? Available : Library));
            goBack.Apply(nav.Poll({0,0,0,true},{},t+1));
        }
    }
    stick.Apply(controller.Poll({0,0,0,false},{},410));
    assert(stick.Apply(controller.Poll({ghinput::A,0,0,true},{},411))==None); // neutral until released

    for (auto hub : {GhMetroHub::Home,GhMetroHub::System}) {
        GhMetroMenu tab;
        tab.SelectHub(hub,true);
        const auto rev=tab.Revision();
        tab.Apply(hub==GhMetroHub::Home ? ghinput::Left : ghinput::Right);
        assert(tab.OnTabs() && tab.Hub()==hub && tab.Revision()==rev);
    }
    const GhMetroRect safe{80,55,1840,1025};
    const auto frame=GhMetroArrange(safe,1.f,GhMetroHub::Home);
    const auto systemFrame=GhMetroArrange(safe,1.f,GhMetroHub::System);
    assert(frame.peek.l>frame.board.r && frame.peek.r<=1840.f);
    const auto peekX=(frame.peek.l+frame.peek.r)*.5f, peekY=(frame.peek.t+frame.peek.b)*.5f;
    assert(GhMetroTarget(m,frame,peekX,peekY).kind==GhMetroHit::Peek);
    assert(GhMetroClick(m,frame,peekX,peekY)==None && m.Hub()==GhMetroHub::System);
    const auto leftX=(systemFrame.peek.l+systemFrame.peek.r)*.5f;
    assert(systemFrame.peek.r < systemFrame.board.l && systemFrame.peek.l==safe.l);
    assert(GhMetroTarget(m,systemFrame,peekX,peekY).kind==GhMetroHit::None);
    assert(GhMetroTarget(m,systemFrame,leftX,peekY).index==-1);
    assert(GhMetroClick(m,systemFrame,leftX,peekY)==None && m.Hub()==GhMetroHub::Home);
    assert(GhMetroTarget(m,frame,leftX,peekY).kind==GhMetroHit::None);
    GhMetroClick(m,frame,peekX,peekY);
    auto sliding=systemFrame;
    sliding.Slide(.25f);
    assert(!sliding.atRest && GhMetroTarget(m,sliding,leftX,peekY).kind==GhMetroHit::None);
    assert(GhMetroTarget(m,sliding,sliding.board.r-5,peekY).kind==GhMetroHit::None);
    assert(GhMetroTarget(m,sliding,peekX,peekY).kind==GhMetroHit::Tile);
    const auto settings=sliding.Tile(m.Board().tiles[0]);
    assert(GhMetroClick(m,sliding,settings.l+8,settings.b-8)==Settings);
    m.Apply(ghinput::Right); assert(m.Focus()==Diagnostics); // pointer selected the bottom row
    const auto heading=frame.tabs[0];
    assert(GhMetroClick(m,sliding,heading.l+1,heading.t+1)==None && m.Hub()==GhMetroHub::Home);
    GhMetroHover hover;
    const GhMetroHit tile{GhMetroHit::Tile,0}, tab{GhMetroHit::Tab,1};
    assert(!hover.Moved(2,3,tile));       // first draw
    assert(!hover.Moved(3,3,tile));       // still inside
    assert(hover.Moved(4,3,tab));         // crossing a boundary
    assert(!hover.Moved(4,3,tile));       // controller moved board under stationary mouse
    assert(!hover.Moved(5,3,{}));         // empty gutter
    assert(hover.Moved(6,3,tile));
    hover.Reset();
    assert(!hover.Moved(10,0,tile));

}

int main()
{
    {
        using ghmanage::Action;
        ghmanage::Menu manage;
        const auto local = ghmanage::Browsers(false, true, true);
        assert(manage.Input(local,ghinput::Open) == Action::None);
        assert(manage.Input(local,ghinput::Open) == Action::TurnOn);
        manage.Input(local,ghinput::Down);
        assert(manage.Input(local,ghinput::Open) == Action::ForgetBrowsers);
        manage.Input(local,ghinput::Right);
        assert(manage.Input(local,ghinput::Open) == Action::Remote);
        const auto updated = ghmanage::Browsers(false, false, false);
        assert(manage.Input(updated,ghinput::Open) == Action::None && manage.Row() == 0);
        assert(manage.Input(updated,ghinput::Back | ghinput::Open) == Action::Back);
        const auto phones = ghmanage::Phones(true, false, true);
        manage.Input(phones,0);
        assert(manage.Input(phones,ghinput::Open) == Action::Pair);
        manage.Input(phones,ghinput::Right);
        assert(manage.Input(phones,ghinput::Open) == Action::ForgetPhones);
        manage.Input(phones,ghinput::Down);
        assert(manage.Input(phones,ghinput::Open) == Action::TurnOff);
        const auto scanning = ghmanage::Phones(true, true, true);
        manage.Input(scanning,0);
        assert(manage.Input(scanning,ghinput::Open) == Action::StopPairing);
    }

    CheckMosaic();
    static_assert(GhCanInstallPackage(true, false, 1, 0));
    static_assert(GhCanInstallPackage(true, true, 2, 1));
    static_assert(!GhCanInstallPackage(true, true, 2, 2));
    static_assert(!GhCanInstallPackage(true, true, 1, 2));
    static_assert(!GhCanInstallPackage(false, false, 2, 1));
    using namespace ghsettings;
    for (bool reports : {false,true}) for (bool memory : {false,true}) {
        Menu settings(reports,memory);
        settings.Input(ghinput::PreviousTab,0,0);
        assert(int(settings.tab) == settings.Tabs()-1);
        settings.Input(ghinput::NextTab,0,0);
        assert(settings.tab == Tab::Display);
        settings.Input(ghinput::Open,7,2);
        settings.Input(ghinput::NextTab | ghinput::Open,7,2);
        assert(settings.tab == Tab::Controls && !settings.dropdown);
        settings.Input(ghinput::PreviousTab,0,0);
        assert(settings.At(-1) == Action::None && settings.At(settings.Count()) == Action::None);
        assert(settings.At(settings.row) == Action::Theme);
        assert(settings.Input(ghinput::Open,7,5) == Action::None);
        assert(settings.dropdown && settings.choice == 5);
        settings.Input(ghinput::Down,7,5);
        assert(settings.choice == 6);
        assert(settings.Input(ghinput::Back,7,5) == Action::None && !settings.dropdown);
        settings.Input(ghinput::Down,7,5);
        settings.Input(ghinput::Open,5,3);
        assert(settings.dropdown && settings.choice == 3);
        settings.Input(ghinput::Up,5,3);
        assert(settings.Input(ghinput::Open,5,3) == Action::ApplyChoice && settings.choice == 2);
        assert(!settings.dropdown);
        assert(settings.Input(ghinput::Right,0,0) == Action::None && settings.tab == Tab::Controls);
        assert(settings.Input(ghinput::Open,0,0) == Action::Bindings);
        assert(settings.Input(ghinput::Right,0,0) == Action::None);
        if (reports || memory) {
            assert(settings.tab == Tab::Diagnostics && settings.Count() == int(reports)+int(memory));
            assert(settings.Input(ghinput::Open,0,0) == (reports ? Action::Reports : Action::Memory));
            if (memory) { settings.Input(ghinput::Down,0,0); assert(settings.Input(ghinput::Open,0,0) == Action::Memory); }
            settings.StepTab(1);
        }
        assert(settings.tab == Tab::Display && settings.Input(ghinput::Back,0,0) == Action::Close);
    }
    {
        ghbinding::PreviewSource preview;
        assert(preview.Select(220,false,true,1,0));
        assert(!preview.Art(150) && !preview.Poll(150));
        // Rapidly moving to another title discards the first title immediately.
        assert(preview.Select(70,false,true,1,150));
        assert(!preview.Art(200) && !preview.Poll(200));
        assert(preview.Art(330) == 70 && preview.Poll(330));
        assert(!preview.Select(70,false,true,1,340) && !preview.Poll(340));
        // Opening the player selector and deeper editors leaves the source intact.
        assert(preview.Poll(580) && preview.Art(580) == 70);
        // An independent local file, a signed-out store row, and a new account
        // sharing the same app ID must never inherit the previous description.
        assert(preview.Select(70,true,true,1,600));
        assert(!preview.Art(800) && !preview.Poll(800));
        assert(!preview.Select(70,false,false,1,810));
        assert(preview.Select(70,false,true,2,820));
        assert(preview.Select(70,false,true,3,900));
        assert(!preview.Poll(1050) && preview.Poll(1080));
    }
    using enum GhDashboardAction;

    GhDashboardMenu basic(false);
    assert(basic.ConsoleCount() == 2);
    assert(basic.ConsoleAction(-1) == None && basic.ConsoleAction(2) == None);
    assert(basic.Apply(ghinput::Open) == Library);
    assert(basic.Apply(ghinput::Up) == None && basic.Focus() == Library);
    assert(basic.Apply(ghinput::Right) == None && basic.Focus() == Updates);
    assert(basic.Apply(ghinput::Open) == Updates);
    assert(basic.Apply(ghinput::Down) == None && basic.Focus() == Settings);
    assert(basic.Apply(ghinput::Down) == None && basic.Focus() == Settings);
    assert(basic.Apply(ghinput::Up | ghinput::Down) == None && basic.Focus() == Settings);
    assert(basic.Apply(ghinput::Open) == Settings);
    assert(basic.Apply(ghinput::Back | ghinput::Open) == None && basic.Focus() == Settings);
    assert(basic.Apply(ghinput::Left) == None && basic.Focus() == Library);
    basic.SetRecent(true);
    assert(basic.Apply(ghinput::Up) == None && basic.Focus() == Recent);
    assert(basic.Apply(ghinput::Open) == Recent);
    assert(basic.Apply(ghinput::Down) == None && basic.Focus() == Library);
    assert(basic.Apply(ghinput::Up) == None && basic.Focus() == Recent);
    basic.SetRecent(false);
    assert(basic.Focus() == Library);

    GhDashboardMenu full(true);
    assert(full.ConsoleCount() == 2 && full.ConsoleAction(2) == None);
    ghinput::MenuController controller;
    const ghinput::MenuBindings bindings;
    auto update = [&](ghinput::PadSample sample, uint32_t now) {
        return full.Apply(controller.Poll(sample, bindings, now));
    };
    assert(update({ghinput::A, 0, 0, true}, 0) == None);
    assert(update({0, 0, 0, true}, 1) == None);
    assert(update({ghinput::DpadRight, 0, 0, true}, 2) == None && full.Focus() == Updates);
    assert(update({ghinput::A, 0, 0, true}, 3) == Updates);
    controller.Reset(); // a subpage returned while its confirm button was held
    assert(update({ghinput::A, 0, 0, true}, 4) == None);
    assert(update({0, 0, -20000, true}, 5) == None && full.Focus() == Settings);
    assert(update({0, 0, 0, true}, 6) == None);
    assert(update({ghinput::DpadDown, 0, 0, true}, 7) == None && full.Focus() == Settings);
    assert(update({ghinput::A, 0, 0, true}, 8) == Settings);
    assert(update({0, 0, 0, false}, 9) == None);
    assert(update({ghinput::B, 0, 0, true}, 10) == None);
    assert(update({0, 0, 0, true}, 11) == None);
    assert(update({ghinput::B, 0, 0, true}, 12) == None && full.Focus() == Settings);

    assert(GhDashboardRecentEligible(true, false, false, true, 1));
    assert(!GhDashboardRecentEligible(true, false, false, true, 0));
    assert(!GhDashboardRecentEligible(false, false, false, true, 1));
    assert(!GhDashboardRecentEligible(true, true, false, true, 1));
    assert(!GhDashboardRecentEligible(true, false, true, true, 1));
    assert(!GhDashboardRecentEligible(true, false, false, false, 1));

    assert(GhDashboardLibraryStatus(0) == L"No games installed");
    assert(GhDashboardLibraryStatus(1) == L"1 game installed");
    assert(GhDashboardLibraryStatus(12) == L"12 games installed");
    assert(GhDashboardPackagesStatus(-2) == L"Checking…");
    assert(GhDashboardPackagesStatus(-1) == L"Check unavailable");
    assert(GhDashboardPackagesStatus(0) == L"No updates");
    assert(GhDashboardPackagesStatus(1) == L"1 update available");
    assert(GhDashboardPackagesStatus(2) == L"2 updates available");
}
