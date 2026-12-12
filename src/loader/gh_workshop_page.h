// Controller-driven Steam Workshop manager, included beside the title page.
#pragma once
#include "gh_ui_workshop_detail.h"

namespace luiworkshop {
struct Item {
    uint64_t id = 0, bytes = 0;
    uint32_t flags = 0, subscribers = 0;
    std::wstring title, description;
    std::vector<std::string> pictures;
};
enum class Task { Query, Snapshot, Change };
struct Job {
    Task task = Task::Query;
    int tab = 0, rc = 0;
    uint32_t page = 1, total = 0;
    bool subscribe = false;
    std::wstring query;
    std::atomic_bool done{false}, cancel{false};
    std::atomic_uint attempted{0};
    std::vector<Item> items;
    std::vector<uint64_t> ids, successful;
};
inline void AcceptItem(void* ctx, const GhWorkshopItem* w)
{
    auto& j = *static_cast<Job*>(ctx);
    if (!w || !w->id || j.items.size() >= 100) return;
    Item it;
    it.id = w->id; it.bytes = w->bytes; it.flags = w->flags; it.subscribers = w->subscriptions;
    if (w->title) it.title.assign(w->title, wcsnlen(w->title, 256));
    if (it.title.empty()) it.title = L"Workshop item " + std::to_wstring(it.id);
    if (w->desc) it.description.assign(w->desc, wcsnlen(w->desc, 16384));
    if (w->size >= offsetof(GhWorkshopItem,pictureCount)+sizeof(w->pictureCount) && w->pictures)
        for (size_t i=0; i<(std::min<size_t>)(w->pictureCount,ghws::MaxPictures); ++i)
            if (w->pictures[i]) ghws::AddPicture(it.pictures,w->pictures[i]);
    j.items.push_back(std::move(it));
}
inline void BatchResult(void* ctx, uint64_t id, int result)
{
    auto& j = *static_cast<Job*>(ctx);
    ++j.attempted;
    if (!result) j.successful.push_back(id);
}
inline void Run(const std::shared_ptr<Job>& job, GhAddonApi api, uint32_t app, uint32_t sort)
{
    std::thread([job,api,app,sort] {
        auto& j = *job;
        std::unique_lock session(g_luiSteamMetadataMutex,std::defer_lock);
        if (!strcmp(api.id,"steam") && !ghdownload::WaitForSession(session,[&]{
            Sleep(50); return !j.cancel && !LuiSteamLoginStalled();
        })) j.rc=-1;
        else if (j.cancel) j.rc=-1;
        else if (j.task==Task::Query)
            j.rc=api.workshopQuery(app,sort,j.page,j.query.c_str(),&j,AcceptItem,&j.total);
        else if (j.task==Task::Snapshot) {
            if (GH_ADDON_HAS(&api,workshopSubscriptions))
                j.rc=api.workshopSubscriptions(app,&j,[](void* ctx,uint64_t id){
                    auto& ids=static_cast<Job*>(ctx)->ids;
                    if (ids.size()<=ghws::MaxItems) ids.push_back(id);
                });
            else j.rc=-3; // A legacy provider cannot promise a complete account snapshot.
            if (j.ids.size()>ghws::MaxItems) j.rc=-3;
        } else if (GH_ADDON_HAS(&api,workshopBatch))
            j.rc=api.workshopBatch(app,j.ids.data(),static_cast<uint32_t>(j.ids.size()),j.subscribe,&j,
                [](void* ctx)->int{return static_cast<Job*>(ctx)->cancel.load();},BatchResult);
        else {
            for (auto id:j.ids) {
                if (j.cancel) break;
                BatchResult(&j,id,api.workshopSubscribe(app,id,j.subscribe));
            }
        }
        j.done=true;
    }).detach();
}

struct Picture {
    std::string url;
    std::vector<uint8_t> pixels;
    uint32_t w=0,h=0;
    std::atomic_bool done{false};
};
class Gallery {
    std::shared_ptr<Picture> job;
    std::string loaded;
    GhCom<ID2D1Bitmap> bitmap;
public:
    ID2D1Bitmap* Show(const std::string& url) {
        if (job && job->done) {
            if (job->url==url) {
                loaded=url;
                bitmap.reset();
                if (!job->pixels.empty()) {
                    const auto properties=D2D1::BitmapProperties(
                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96.f,96.f);
                    g_ghUi.dc->CreateBitmap(D2D1::SizeU(job->w,job->h),job->pixels.data(),job->w*4,&properties,bitmap.put());
                }
            }
            job.reset();
        }
        if (url.empty()) return nullptr;
        if (loaded==url) return bitmap.get();
        if (!job) {
            job=std::make_shared<Picture>();
            job->url=url;
            std::thread([p=job]{
                const auto com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                std::vector<uint8_t> bytes; std::string why;
                if (SUCCEEDED(com)) {
                    if (ghws::PictureURL(p->url) && ghrepo::HttpGet(p->url,3u<<20,&bytes,nullptr,nullptr,nullptr,why,
                                                                     nullptr,0,0,nullptr,false))
                        ghart::DecodeToPixels(bytes,800,p->pixels,p->w,p->h,8u<<20);
                    CoUninitialize();
                }
                p->done=true;
            }).detach();
        }
        return nullptr;
    }
    bool Loading() const {return job!=nullptr;}
};
struct Tab {
    std::vector<Item> items;
    uint32_t page=0,total=0; int sel=0;
    bool requested=false, exhausted=false;
};
}

static void LauncherWorkshop(const GhTitle& title)
{
    using namespace luiworkshop;
    if (!LuiInit()) return;
    auto* addon=LuiWorkshopAddon();
    if (!addon) return;
    const GhAddonApi& api=LuiWorkshopApi(*addon);
    const uint32_t app=title.steamAppId;
    const auto tname=ghrepo::Widen(title.name.empty()?title.id:title.name);
    enum { Subscribed,Popular,Trending,Newest,Search,TabCount };
    static constexpr const wchar_t* names[]={L"Subscribed",L"Popular",L"Trending",L"Newest",L"Search"};
    static constexpr uint32_t sort[]={GH_WS_SORT_SUBSCRIBED,GH_WS_SORT_POPULAR,GH_WS_SORT_TRENDING,GH_WS_SORT_NEWEST,GH_WS_SORT_POPULAR};
    Tab tabs[TabCount];
    int tab=Subscribed, action=0;
    std::set<uint64_t> selected;
    std::shared_ptr<Job> job;
    bool menu=false, detail=false, typing=false, confirming=false, subscribe=false, bad=false;
    std::vector<uint64_t> pending;
    std::wstring status,query;
    ghws::Policy policy;
    bool vanilla=false;
    bool policyOK=LuiReadWorkshopPolicy(app,policy,&vanilla);
    if (!policyOK) {status=L"Local Workshop settings could not be read"; bad=true;}
    int confirmChoice=0;
    unsigned picture=0;
    float scroll=0;
    Gallery gallery;
    const auto savedSearch=g_pickQuery;
    DWORD changedTab=GetTickCount()-200;
    ghinput::MenuController nav;

    auto save=[&](ghws::Policy changed) {
        if (!policyOK || !LuiSaveWorkshopPolicy(app,changed)) {
            status=L"Could not save local Workshop settings"; bad=true; return;
        }
        policyOK=LuiReadWorkshopPolicy(app,policy,&vanilla); bad=!policyOK;
        if (!policyOK) { status=L"Could not read local Workshop settings"; return; }
        status=policy.paused?L"All Workshop items disabled for this game":L"Launch preferences saved";
    };
    auto request=[&](std::vector<uint64_t> ids,bool to) {
        if (job) {status=L"Steam is busy. Try again when it finishes.";return;}
        if (!ghws::PrepareBatch(ids)) {status=L"No matching items";return;}
        pending=std::move(ids);subscribe=to;confirming=true;confirmChoice=0;nav.Reset();
    };
    auto load=[&] {
        auto& current=tabs[tab]; current.requested=true;
        job=std::make_shared<Job>();job->tab=tab;job->page=current.page+1;
        if (tab==Search) job->query=query;
        Run(job,api,app,sort[tab]);
    };
    auto sync=[&] {
        if (job) {status=L"Wait for the current Steam request";return;}
        std::unique_lock session(g_luiSteamMetadataMutex,std::defer_lock);
        if (!strcmp(api.id,"steam") && !LuiWaitForTransferMetadata(session,L"Waiting for Steam.   B  Back")) return;
        g_dlProg=LauncherDlProg{}; g_dlProg.name=tname; g_dlProg.head=L"Updating Workshop items";
        g_luiAddonAcqTid=GetCurrentThreadId();g_luiAddonAcquiring=true;
        g_luiAddonCancellable = true;
        g_luiAddonCancel = false;
        g_luiCancelInput.Reset();
        int rc=api.workshopSync(app);
        g_luiAddonCancellable=false;g_luiAddonAcquiring=false;
        status=rc==0?L"Workshop sync completed":L"Workshop sync incomplete";bad=rc!=0;tabs[Subscribed]=Tab{};
    };
    auto finish=[&] {
        if (!job || !job->done) return;
        auto j=std::move(job);
        if (j->task==Task::Snapshot) {
            if (j->rc) {bad=true;status=L"Could not read the full subscription list. Nothing changed.";return;}
            request(std::move(j->ids),false);
        } else if (j->task==Task::Change) {
            std::set<uint64_t> ok(j->successful.begin(),j->successful.end());
            for (auto id:ok) selected.erase(id);
            for (auto& t:tabs) for (auto& it:t.items) if (ok.count(it.id)) {
                if (j->subscribe) it.flags|=GH_WS_SUBSCRIBED;
                else it.flags&=~GH_WS_SUBSCRIBED;
            }
            if (!ok.empty()) {tabs[Subscribed]=Tab{}; if (tab==Subscribed) detail=false;}
            const size_t failed=j->attempted.load()-ok.size(), untouched=j->ids.size()-j->attempted.load();
            bad=j->rc!=0 || failed || untouched;
            status=std::to_wstring(ok.size())+L" changed, "+std::to_wstring(failed)+L" failed, "+std::to_wstring(untouched)+L" untouched";
            Diag("WORKSHOP changes app="+std::to_string(app)+" applied="+std::to_string(ok.size())+" failed="+std::to_string(failed)+" untouched="+std::to_string(untouched));
        } else if (j->tab!=Search || j->query==query) {
            auto& t=tabs[j->tab];
            if (j->rc) {bad=true;status=L"Workshop unavailable. Check Steam sign-in and retry in Actions.";return;}
            t.page=j->page;t.total=j->total;t.exhausted=j->items.empty();
            std::set<uint64_t> ids; for (const auto& i:t.items) ids.insert(i.id);
            auto before=t.items.size();
            for (auto& i:j->items) if (ids.insert(i.id).second) t.items.push_back(std::move(i));
            if (before==t.items.size() || t.items.size()>=t.total || t.items.size()>=ghws::MaxItems) t.exhausted=true;
        }
    };

    enum Action { LoadoutMenu, Pause, SubSelected, UnsubSelected, SubShown, UnsubAll, MarkAll, Clear, Sync, Refresh };
    auto labels=[&] {return std::vector<std::wstring>{
        L"Workshop loadouts", vanilla?L"Restore standard Workshop settings":policy.paused?L"Resume Workshop on launch":L"Disable all Workshop items on launch",
        L"Subscribe selected",L"Unsubscribe selected",L"Subscribe all shown",L"Unsubscribe all for "+tname,
        L"Select all shown",L"Clear selection",L"Sync enabled items now",L"Refresh this tab"};};
    auto activate=[&] {
        auto& items=tabs[tab].items;
        menu=false;
        std::vector<uint64_t> ids;
        switch (action) {
        case Pause: {auto changed=policy; changed.paused=!changed.paused;save(std::move(changed));break;}
        case SubSelected: case UnsubSelected:
            ids.assign(selected.begin(),selected.end());request(std::move(ids),action==SubSelected);break;
        case SubShown:
            for (const auto& i:items) if (!(i.flags&GH_WS_SUBSCRIBED)) ids.push_back(i.id);
            request(std::move(ids),true);break;
        case UnsubAll:
            if (job) {status=L"Wait for the current Steam request";break;}
            job=std::make_shared<Job>();job->task=Task::Snapshot;Run(job,api,app,0);break;
        case MarkAll:
            for (const auto& i:items) if (selected.size()<ghws::MaxItems) selected.insert(i.id);
            break;
        case Clear: selected.clear();break;
        case Sync: sync();break;
        case LoadoutMenu:
            LuiWorkshopLoadoutPicker(app,selected);
            policyOK=LuiReadWorkshopPolicy(app,policy,&vanilla);
            status=policyOK?L"Launch preferences refreshed":L"Could not read local Workshop settings";
            bad=!policyOK;nav.Reset();break;
        case Refresh: if (!job) {tabs[tab]=Tab{};status.clear();bad=false;} else status=L"Wait for the current Steam request";break;
        }
    };

    auto draw=[&] {
        auto& t=tabs[tab];
        const Item* it=t.sel>=0 && t.sel<(int)t.items.size()?&t.items[t.sel]:nullptr;
        g_lui.dc->BeginDraw();
        if (confirming) {
            GhUiModalVM vm;vm.overPage=false;vm.danger=!subscribe;
            vm.heading.set(subscribe?L"Subscribe on Steam?":L"Unsubscribe on Steam?");
            vm.detail.setElided((std::to_wstring(pending.size())+L" Workshop item(s) for "+tname).c_str());
            vm.note.set(L"This changes subscriptions for your Steam account on every device.");
            vm.addChoice(subscribe?L"Subscribe":L"Unsubscribe");vm.addChoice(L"Cancel");vm.sel=confirmChoice;
            vm.addHint(GH_GLYPH_A,L"Select");vm.addHint(GH_GLYPH_B,L"Back");GhUiPageModal(vm);
        } else if (detail && it) {
            std::wstring state=(it->flags&GH_WS_SUBSCRIBED?L"Subscribed":L"Not subscribed")+std::wstring(L"  ·  ")+
                (policy.paused?L"All items paused":policy.Mount(it->id)?L"Enabled on launch":L"Disabled on launch")+
                L"  ·  "+LuiModsMB(it->bytes)+L"  ·  "+LuiModsThousands(it->subscribers)+L" subscribers";
            if (it->flags&GH_WS_INSTALLED) state+=L"  ·  Cached";
            if (!status.empty()) state+=L"  ·  "+status;
            auto bmp=gallery.Show(it->pictures.empty()?std::string{}:it->pictures[picture]);
            GhUiWorkshopDetail({it->title.c_str(),state.c_str(),it->description.empty()?L"No description provided":it->description.c_str(),
                gallery.Loading()?L"Loading artwork…":L"Artwork unavailable",bmp,(unsigned)it->pictures.size(),picture,
                bool(it->flags&GH_WS_SUBSCRIBED),policy.Includes(it->id)},scroll);
        } else {
            GhUiListVM vm;
            vm.chrome.title.setElided((L"Workshop  ·  "+tname).c_str());
            std::wstring state=status;
            if (job) state=job->task==Task::Snapshot?L"Reading account subscriptions…":job->task==Task::Change?
                L"Updating subscriptions  "+std::to_wstring(job->attempted.load())+L" / "+std::to_wstring(job->ids.size()):
                L"Loading "+std::wstring(names[job->tab])+L"…";
            vm.chrome.status.setElided(state.c_str());vm.chrome.statusDot=!state.empty();
            vm.chrome.statusRole=bad?GH_ROLE_WARN:GH_ROLE_ACCENT;
            auto options=labels();
            if (menu) {
                vm.chrome.subline.setElided((std::to_wstring(selected.size())+L" selected  ·  Workshop actions").c_str());
                vm.sel=action;vm.count=(int)options.size();vm.ctx=&options;
                vm.fill=[](void* c,int i,GhUiRow& row){row.title.setElided((*static_cast<std::vector<std::wstring>*>(c))[i].c_str());};
                vm.chrome.addHint(GH_GLYPH_A,L"Choose");
            } else {
                for (const auto name:names) vm.chrome.addTab(name);
                vm.chrome.tab=tab;
                vm.chrome.subline.setElided((std::to_wstring(selected.size())+L" selected  ·  "+
                    (policy.paused?L"All items disabled on launch":L"Local launch preferences active")).c_str());
                if (tab==Search) {vm.chrome.search=true;vm.chrome.searchActive=typing;vm.chrome.searchLine.setElided((typing?g_pickQuery:query).c_str());}
                vm.count=(int)t.items.size();vm.sel=t.sel;
                struct Rows {const Tab& tab;const std::set<uint64_t>& selected;const ghws::Policy& policy;} rows{t,selected,policy};
                vm.ctx=&rows;
                vm.fill=[](void* c,int i,GhUiRow& row){
                    auto& r=*static_cast<Rows*>(c);const auto& item=r.tab.items[i];
                    row.title.setElided(((r.selected.count(item.id)?L"✓  ":L"")+item.title).c_str());
                    auto tag=(item.flags&GH_WS_SUBSCRIBED)?(r.policy.Mount(item.id)?L"Subscribed":L"Disabled"):L"";
                    row.sub.setElided(item.description.c_str());
                    row.right.setElided((std::wstring(tag)+(*tag?L"  ·  ":L"")+LuiModsMB(item.bytes)).c_str());
                };
                vm.emptyText.set(job?L"Loading…":tab==Search && query.empty()?L"Y to search":bad?L"Workshop unavailable":tab==Subscribed?L"No subscriptions":L"No items");
                vm.chrome.addHint(GH_GLYPH_A,L"Details");vm.chrome.addHint(GH_GLYPH_X,L"Mark");
                vm.chrome.addHint(GH_GLYPH_START,L"Actions");vm.chrome.addHint(GH_GLYPH_LB,L"Previous tab");vm.chrome.addHint(GH_GLYPH_RB,L"Next tab");
                if (tab==Search) vm.chrome.addHint(GH_GLYPH_Y,L"Search");
                vm.chrome.addHint(GH_GLYPH_B,L"Back");
                GhUiPageList(vm);g_lui.dc->EndDraw();LuiPresent();return; // rows only lives inside this block
            }
            vm.chrome.addHint(GH_GLYPH_B,L"Back");GhUiPageList(vm);
        }
        g_lui.dc->EndDraw();LuiPresent();
    };
    for (;;) {
        const WORD pressed = LuiMenuPressed(nav);
        const DWORD now = GetTickCount();
        const bool up = (pressed & XINPUT_GAMEPAD_DPAD_UP) != 0;
        const bool down = (pressed & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
        finish();
        auto& t=tabs[tab];
        Item* it=t.sel>=0 && t.sel<(int)t.items.size()?&t.items[t.sel]:nullptr;
        if (typing) {
            {
                std::lock_guard lock(g_pickKbMu);
                if (g_pickOskOpen && g_pickQueryChanged) {g_pickKbBack=0;g_pickKbChars.clear();}
                g_pickQueryChanged=false;
                if (g_pickKbClear) {g_pickQuery.clear();g_pickKbClear=false;}
                for (;g_pickKbBack>0;--g_pickKbBack) if (!g_pickQuery.empty()) g_pickQuery.pop_back();
                g_pickQuery+=g_pickKbChars;g_pickKbChars.clear();
            }
            if (pressed&XINPUT_GAMEPAD_B) {PickerOskHide();typing=false;}
            else if ((pressed&XINPUT_GAMEPAD_START) || !g_pickOskOpen) {
                typing=false;PickerOskHide();query=g_pickQuery.substr(0,120);
                while (!query.empty() && query.back()==L' ') query.pop_back();
                while (!query.empty() && query.front()==L' ') query.erase(query.begin());
                t=Tab{};status.clear();bad=false;
            }
        } else if (confirming) {
            if (pressed & (XINPUT_GAMEPAD_DPAD_RIGHT|XINPUT_GAMEPAD_DPAD_DOWN)) confirmChoice=1;
            if (pressed & (XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_UP)) confirmChoice=0;
            if ((pressed&XINPUT_GAMEPAD_B) || (confirmChoice && (pressed&XINPUT_GAMEPAD_A))) {confirming=false;pending.clear();}
            else if (pressed&XINPUT_GAMEPAD_A) {
                confirming=false;job=std::make_shared<Job>();job->task=Task::Change;job->subscribe=subscribe;
                job->ids=std::move(pending);Run(job,api,app,0);
            }
        } else if (detail && it) {
            if (pressed&XINPUT_GAMEPAD_B) { detail=false; continue; }
            if (up) scroll-=60*g_ghUi.textScale;
            if (down) scroll+=60*g_ghUi.textScale;
            if (!it->pictures.empty()) {
                const auto count=(unsigned)it->pictures.size();
                if (pressed&XINPUT_GAMEPAD_DPAD_LEFT) picture=(picture+count-1)%count;
                if (pressed&XINPUT_GAMEPAD_DPAD_RIGHT) picture=(picture+1)%count;
            }
            LuiMenuAction chosen = LuiMenuAction::None;
            if (pressed&XINPUT_GAMEPAD_A) {
                chosen = LuiChooseAction(it->title.c_str(), {
                    {LuiMenuAction::Subscription, (it->flags&GH_WS_SUBSCRIBED) ? L"Unsubscribe" : L"Subscribe"},
                    {LuiMenuAction::Mount, policy.Includes(it->id) ? L"Disable on launch" : L"Enable on launch"}
                });
                nav.Reset();
            }
            if (chosen == LuiMenuAction::Subscription) request({it->id},!(it->flags&GH_WS_SUBSCRIBED));
            if (chosen == LuiMenuAction::Mount || (pressed&XINPUT_GAMEPAD_X)) {
                if (vanilla) { status=L"Choose Standard or a named loadout in Workshop actions to edit items"; continue; }
                auto changed=policy;
                changed.Toggle(it->id);
                save(std::move(changed));
            }
        } else if (menu) {
            if (up) action=(std::max)(0,action-1);
            if (down) action=(std::min)((int)labels().size()-1,action+1);
            if (pressed&XINPUT_GAMEPAD_B) menu=false;
            else if (pressed&XINPUT_GAMEPAD_A) activate();
        } else if (pressed&XINPUT_GAMEPAD_B) {
            if (job) job->cancel=true; // checked between remote changes
            g_pickQuery=savedSearch;g_pickSelStart=g_pickSelEnd=(int)g_pickQuery.size();
            return;
        } else if (pressed&(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER)) {
            tab=(tab+((pressed&XINPUT_GAMEPAD_LEFT_SHOULDER)?TabCount-1:1))%TabCount;
            changedTab=now;status.clear();bad=false;
        } else {
            int step=down?1:up?-1:0;
            if (pressed&XINPUT_GAMEPAD_DPAD_LEFT) step=-5;
            if (pressed&XINPUT_GAMEPAD_DPAD_RIGHT) step=5;
            if (step && !t.items.empty()) {
                int last=(int)t.items.size()-1;
                if (step>0 && t.sel==last && !t.exhausted && !job) load();
                t.sel=std::clamp(t.sel+step,0,last);
            }
            it=t.sel>=0 && t.sel<(int)t.items.size()?&t.items[t.sel]:nullptr;
            if (pressed&XINPUT_GAMEPAD_START) {action=LoadoutMenu;menu=true;}
            if ((pressed&XINPUT_GAMEPAD_A) && it) {picture=0;scroll=0;detail=true;}
            if ((pressed&XINPUT_GAMEPAD_X) && it) {
                if (!selected.erase(it->id) && selected.size()<ghws::MaxItems) selected.insert(it->id);
            }
            if ((pressed&XINPUT_GAMEPAD_Y) && tab==Search) {
                typing=true;g_pickQuery=query;g_pickQueryChanged=false;
                {std::lock_guard lock(g_pickKbMu);g_pickKbChars.clear();g_pickKbBack=0;g_pickKbClear=false;}
                PickerOskShow();
            }
        }
        if (!job && !menu && !detail && !typing && !confirming && !tabs[tab].requested &&
            (tab!=Search || !query.empty()) && now-changedTab>=180) load();
        draw();Sleep(16);
    }
}
