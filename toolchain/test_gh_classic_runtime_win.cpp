// Exercise the same interpreter, local file resolution and published input
// mask as the Windows launcher. Only the controller/guest event endpoints
// below are fixtures. Run from an empty scratch directory.
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "gh_repo.h"

static constexpr auto kLocalState=L".\\";
struct GhTitle { unsigned steamAppId; std::string input; };
static GhTitle* g_title=nullptr;
static bool g_customRun=false,g_overlayOpen=false,g_guestRunning=true,g_padConnected=true,g_synSticky=false;
static bool g_vkDown[256]{},g_kmActive=false;
static LONG g_kmCurX=0,g_kmCurY=0,g_winW=1280,g_winH=720;
static std::atomic<bool> g_kmRemapOn{},g_kmPadPointer{},g_guestInputReady{},g_guestCursorNull{},g_guestCursorReported{};
static std::atomic<int> g_guestCursorCount{};
static std::wstring g_guestRootDir;
static std::mutex g_kmMutex,g_padMutex;
static XINPUT_GAMEPAD g_padState{};
struct GhWgiPadReading {
    unsigned Buttons{}; double LeftTrigger{},RightTrigger{},LeftThumbstickX{},LeftThumbstickY{},RightThumbstickX{},RightThumbstickY{};
};
static void Diag(const std::string&) {}
namespace ghdiag { enum class Cause { SavedProfileUnavailable }; }
static int missing=0;
static void GhRecordDiagnostic(ghdiag::Cause) { ++missing; }
static void EnsureRealDir(const std::wstring& path) { std::filesystem::create_directories(path); }
static void EnsureParentOf(const std::wstring& path) { EnsureRealDir(std::filesystem::path(path).parent_path().wstring()); }
static bool ReadWholeFile(const std::wstring& p,std::vector<uint8_t>& b) { return ghrepo::ReadFileAll(p,b,256*1024); }
static std::wstring GhResolveGuestFilePath(const wchar_t* path) { return std::filesystem::absolute(path).wstring(); }
static unsigned GhRawInput() { return 4; }
struct KeyEvent { UINT msg, vk; };
static std::vector<KeyEvent> events;
static std::vector<unsigned> rawDown;
static void KM_Push(UINT msg,WPARAM vk,LPARAM) { events.push_back({msg,UINT(vk)}); }
static void PushRawKeyboard(USHORT vk,USHORT,bool down,bool) { if (down) rawDown.push_back(vk); }
static int mouse=0,wheel=0,lookX=0,lookY=0;
static bool wrapMenuX=false;
static void ApplyMouseSample(unsigned buttons,short dx,short dy,short scroll,bool wrap=false) {
    wrapMenuX=wrap; mouse=buttons; wheel+=scroll; lookX+=dx; lookY+=dy;
}
#include "gh_input.h"

static void launch(GhTitle& title) {
    g_guestInputReady=false; g_title=&title; g_padState={};
    GhInputOnGuestStart(title.steamAppId,L".\\",L"game.exe");
    g_guestInputReady=true;
}
static void tick(WORD buttons=0,BYTE rt=0,SHORT lx=0,SHORT rx=0) {
    g_padState={}; g_padState.wButtons=buttons; g_padState.bRightTrigger=rt; g_padState.sThumbLX=lx; g_padState.sThumbRX=rx;
    GhInputApply();
}
// Replay one second of physical controller readings through the launcher's
// actual profile selection, input pump and event sinks using its monotonic clock.
static std::vector<std::pair<int,int>> cameraTrace(GhTitle title,int rate,SHORT strafe,SHORT aimX,SHORT aimY)
{
    launch(title);
    g_guestCursorNull=true;
    GhInputApplyAt(1000); // center on entry to arm both sticks
    lookX=lookY=0;
    std::vector<std::pair<int,int>> trace;
    for (int sample=1;sample<=rate;++sample) {
        g_padState.sThumbLX=strafe;
        g_padState.sThumbRX=aimX;
        g_padState.sThumbRY=aimY;
        GhInputApplyAt(1000+1000*sample/rate);
        trace.emplace_back(lookX,lookY);
    }
    return trace;
}

static void testGameplayCamera()
{
    GhTitle hl{70,"builtin-goldsrc"};
    const GhTitle mapped[]={{4000,"builtin-gmod"},{220,"builtin-wasd-vgui"},
                            {400,"builtin-wasd-vgui"},{10,"builtin-source"},{812,"builtin-wasd"}};
    const auto oneSecond=cameraTrace(hl,60,0,21000,-7000).back();
    assert(oneSecond.first>0 && oneSecond.second>0);
    for (const int rate:{30,60,120}) {
        const auto reference=cameraTrace(hl,rate,0,21000,-7000);
        assert(reference.back()==oneSecond);
        for (const auto& title:mapped) {
            for (const SHORT strafe:{-24000,0,24000}) {
                assert(cameraTrace(title,rate,strafe,21000,-7000)==reference);
                assert(g_vkDown['A']==(strafe<0) && g_vkDown['D']==(strafe>0));
                assert(g_inputFastAim);
            }
        }
    }
    auto fineAim=cameraTrace(hl,120,0,-4000,0);
    assert(fineAim.back().first<0 && fineAim.back().second==0);
    for (const auto& title:mapped) assert(cameraTrace(title,120,24000,-4000,0)==fineAim);

    // A hybrid maps only the right stick. The game still owns the exact
    // physical strafe magnitude, including shallow movement, and every button.
    GhTitle hybrid{813,"builtin-native-look"};
    assert(cameraTrace(hybrid,120,-7300,-4000,0)==fineAim);
    g_padState.sThumbLY=-3001; g_padState.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_SHOULDER;
    g_padState.bLeftTrigger=35; g_padState.bRightTrigger=179;
    GhInputApplyAt(2010);
    XINPUT_GAMEPAD xi=g_padState;
    GhInputMaskXInput(&xi);
    assert(xi.sThumbLX==-7300 && xi.sThumbLY==-3001 && !xi.sThumbRX && !xi.sThumbRY);
    assert(xi.wButtons==g_padState.wButtons && xi.bLeftTrigger==35 && xi.bRightTrigger==179 && !mouse);
    assert(!g_vkDown['A'] && !g_vkDown['S']);
    GhWgiPadReading wgi{0x404,.15,.67,-.25,-.09,-.12,.42};
    GhInputMaskWgi(&wgi);
    assert(wgi.Buttons==0x404 && wgi.LeftTrigger==.15 && wgi.RightTrigger==.67 &&
           wgi.LeftThumbstickX==-.25 && wgi.LeftThumbstickY==-.09 &&
           wgi.RightThumbstickX==0. && wgi.RightThumbstickY==0.);

    // Closing the guide with both sticks held must not turn or walk until
    // they center. An immediate new tilt then resumes the same camera curve.
    const int beforeGuide=lookX;
    g_overlayOpen=true;
    GhInputApplyAt(2020);
    assert(!g_inputFastAim && lookX==beforeGuide);
    g_overlayOpen=false;
    GhInputResumeFromGuide();
    GhInputApplyAt(2030);
    assert(lookX==beforeGuide && !g_inputFastAim);
    g_padState={}; GhInputApplyAt(2040);
    g_padState.sThumbLX=20000; g_padState.sThumbRX=-22000;
    GhInputApplyAt(2050);
    assert(lookX<beforeGuide && g_inputFastAim);

    GhTitle native{814,"builtin-off"};
    auto passthrough=cameraTrace(native,60,-24000,21000,-7000);
    assert(std::all_of(passthrough.begin(),passthrough.end(),
        [](auto xy) {return xy.first==0 && xy.second==0;}));
    xi=g_padState; GhInputMaskXInput(&xi);
    assert(xi.sThumbLX==-24000 && xi.sThumbRX==21000 && xi.sThumbRY==-7000 && !g_inputFastAim);
    std::printf("Gameplay look replay: 30/60/120 Hz, opposed/neutral/same strafe: %d,%d per second; "
                "low deflection %d, hybrid and native ownership passed.\n",
                oneSecond.first,oneSecond.second,fineAim.back().first);
}
static void testGeometryDashPointer()
{
    GhTitle gd{322170,"builtin-geometrydash"};
    g_winW=480; g_winH=270;
    launch(gd);
    assert(GhInputGamePointer() && GhGuestForcedPointer() && g_kmPadPointer && GhInputFilterMerged());
    assert(g_kmActive && g_kmCurX==240 && g_kmCurY==135);
    g_guestCursorCount=-1; g_guestCursorReported=true; g_guestCursorNull=true;
    lookX=lookY=0;
    // The press which launched the game must never confirm a prompt.
    g_padState.wButtons=XINPUT_GAMEPAD_A; g_padState.sThumbLX=32767;
    GhInputApplyAt(1000); GhInputApplyAt(1010);
    assert(!mouse && !lookX && !lookY && GhGuestForcedPointer());
    g_padState={}; GhInputApplyAt(1020);
    g_padState.sThumbLY=-32767;
    for (int n=1;n<=20;++n) GhInputApplyAt(1020+10*n);
    assert(!lookX && lookY==70 && !mouse && g_inputFastAim);
    g_padState.wButtons=XINPUT_GAMEPAD_A;
    GhInputApplyAt(1230); assert(mouse==1);
    XINPUT_GAMEPAD xi=g_padState;
    GhInputMaskXInput(&xi);
    assert(!xi.wButtons && !xi.sThumbLY);
    GhWgiPadReading wgi{4,0,0,0,-1};
    GhInputMaskWgi(&wgi);
    assert(!wgi.Buttons && !wgi.LeftThumbstickY);
    g_padState.sThumbLY=0;
    GhInputApplyAt(1240); assert(mouse==1);
    g_padState={}; GhInputApplyAt(1250); assert(!mouse);
    g_padState.wButtons=XINPUT_GAMEPAD_X;
    GhInputApplyAt(1260); assert(g_vkDown[VK_SPACE] && !mouse);
    g_padState.wButtons=XINPUT_GAMEPAD_B;
    GhInputApplyAt(1270); assert(!g_vkDown[VK_SPACE] && g_vkDown[VK_ESCAPE]);
    g_padState.wButtons=XINPUT_GAMEPAD_A;
    GhInputApplyAt(1280); assert(mouse==1 && !g_vkDown[VK_ESCAPE]);
    g_padConnected=false; GhInputApplyAt(1290); assert(!mouse);
    g_padConnected=true; GhInputApplyAt(1300); assert(!mouse);
    g_padState={}; GhInputApplyAt(1310);
    g_padState.wButtons=XINPUT_GAMEPAD_A; GhInputApplyAt(1320); assert(mouse==1);
    g_overlayOpen=true; GhInputApplyAt(1330); assert(!mouse);
    g_overlayOpen=false; GhInputResumeFromGuide(); GhInputApplyAt(1340); assert(!mouse);
    GhSetGuestMenuMode(ghguestmenu::Mode::Pointer);
    g_padState={}; GhInputApplyAt(1350); assert(!mouse && GhInputGamePointer());
    g_padState.sThumbLX=32767; GhInputApplyAt(1360); assert(lookX==3);
    GhSetGuestMenuMode(ghguestmenu::Mode::Gameplay);
    assert(GhInputSelectId("builtin-off",false));
    assert(!GhInputGamePointer() && !GhGuestForcedPointer() && !g_kmPadPointer && !GhInputFilterMerged());
    g_winW=1280; g_winH=720;
    events.clear(); rawDown.clear();
    lookX=lookY=0;
}

static void testGmodDpad()
{
    GhTitle gmod{4000,"builtin-gmod"};
    launch(gmod); tick();
    // A direction bound inside Source sends one key-down until release,
    // including a held action that opens and closes its own cursor menu.
    for (const auto [direction,key] : std::vector<std::pair<WORD,unsigned>>{
            {XINPUT_GAMEPAD_DPAD_UP,VK_UP}, {XINPUT_GAMEPAD_DPAD_DOWN,VK_DOWN},
            {XINPUT_GAMEPAD_DPAD_LEFT,VK_LEFT}, {XINPUT_GAMEPAD_DPAD_RIGHT,VK_RIGHT}}) {
        events.clear();
        tick(direction); tick(direction);
        assert(!g_inputMenuFocus.active && g_vkDown[key]);
        g_guestCursorReported=true; g_guestCursorNull=false;
        tick(direction); tick(direction);
        assert(g_inputMenuFocus.visible && !g_inputMenuFocus.active && g_kmPadPointer && g_vkDown[key]);
        tick(direction|XINPUT_GAMEPAD_A); assert(mouse==1 && !g_vkDown[VK_RETURN] && g_vkDown[key]);
        tick(direction); assert(!mouse);
        tick(direction|XINPUT_GAMEPAD_RIGHT_THUMB); tick(direction);
        assert(g_inputMenuFocus.active && !g_kmPadPointer && g_vkDown[key]);
        g_guestCursorNull=true;
        tick(direction); tick(direction);
        assert(!g_inputMenuFocus.active && g_vkDown[key]);
        tick();
        assert(events.size()==2 && events[0].vk==key && events[0].msg==WM_KEYDOWN &&
               events[1].vk==key && events[1].msg==WM_KEYUP);
    }
    // The profile editor can map letters, a single wheel tick and an
    // unbound native control. Exercise all three in the visible menu.
    strcpy_s(g_ghProf.id,"custom-gmod");
    g_ghProf.bind[GH_SRC_DU]={GH_TGT_KEY,'P'};
    g_ghProf.bind[GH_SRC_DD]={GH_TGT_WHEEL_DOWN,0};
    g_ghProf.bind[GH_SRC_DL]={};
    g_ghProf.bind[GH_SRC_DR]={GH_TGT_KEY,'Q'};
    GhPublishInputMask();
    assert((GhInputNavigationCapture() & ghguestmenu::Directions)==
           (XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_DPAD_DOWN|XINPUT_GAMEPAD_DPAD_RIGHT));
    // Reproduce Source's +menu feedback. Its cursor appears immediately
    // after key-down and disappears on key-up. A premature release in
    // response to that cursor used to flash the menu for a single poll.
    events.clear(); rawDown.clear();
    g_padState.wButtons=XINPUT_GAMEPAD_DPAD_RIGHT;
    for (int i=0;i<300;++i) {
        g_guestCursorNull=!g_vkDown['Q'];
        GhInputApplyAt(1000+16*i);
        assert(g_vkDown['Q'] && !g_vkDown[VK_RIGHT] && g_kmPadPointer);
        assert(events.size()==1 && events[0].msg==WM_KEYDOWN && events[0].vk=='Q');
    }
    g_padState.wButtons=0;
    GhInputApplyAt(5800);
    assert(!g_vkDown['Q'] && events.size()==2 && events[1].msg==WM_KEYUP && events[1].vk=='Q');
    assert(rawDown==std::vector<unsigned>{'Q'});
    g_guestCursorNull=true; tick();
    g_guestCursorNull=false; tick();
    tick(XINPUT_GAMEPAD_DPAD_UP);
    assert(g_vkDown['P'] && !g_vkDown[VK_UP]);
    XINPUT_GAMEPAD xi=g_padState; xi.wButtons |= XINPUT_GAMEPAD_DPAD_LEFT;
    GhInputMaskXInput(&xi);
    assert(xi.wButtons==XINPUT_GAMEPAD_DPAD_LEFT);
    GhWgiPadReading wgi{}; wgi.Buttons=0x40|0x100; GhInputMaskWgi(&wgi);
    assert(wgi.Buttons==0x100);
    tick(); wheel=0;
    tick(XINPUT_GAMEPAD_DPAD_DOWN); tick(XINPUT_GAMEPAD_DPAD_DOWN);
    g_guestCursorNull=true; tick(XINPUT_GAMEPAD_DPAD_DOWN);
    g_guestCursorNull=false; tick(XINPUT_GAMEPAD_DPAD_DOWN);
    assert(wheel==-120 && !g_vkDown[VK_DOWN]); tick();
    g_guestCursorNull=true; tick(); g_guestCursorNull=false; tick();
    assert(g_inputMenuFocus.active);
    tick(XINPUT_GAMEPAD_RIGHT_THUMB); tick();
    tick(XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_A);
    assert(mouse==1 && g_kmPadPointer && g_vkDown['P'] && !g_vkDown[VK_UP]);
    g_padConnected=false; tick(); assert(!mouse && !g_vkDown['P']);
    g_padConnected=true; tick(XINPUT_GAMEPAD_DPAD_UP); assert(!g_vkDown['P']);
    tick();
    GhSetGuestMenuMode(ghguestmenu::Mode::Focus); tick();
    tick(XINPUT_GAMEPAD_DPAD_UP); assert(g_vkDown[VK_UP] && !g_vkDown['P']);
    tick(); wheel=lookX=lookY=0;
    events.clear(); rawDown.clear();
    std::puts("GMod D-pad holds, custom actions, automatic and explicit menu routing passed");
}

int wmain(int argc,wchar_t** argv)
{
    if (argc!=2 || !std::filesystem::create_directory(argv[1])) return 2;
    std::filesystem::current_path(argv[1]);
    testGameplayCamera();
    testGeometryDashPointer();
    testGmodDpad();
    GhTitle hl{70,"builtin-goldsrc"}, gmod{4000,"builtin-gmod"}, hl2{220,"builtin-wasd-vgui"};
    EnsureRealDir(L"valve");
    assert(ghrepo::WriteFileAtomic(L"valve\\config.cfg","unbindall\nbind W +forward\nbind D +moveright\nbind SPACE +moveleft\nbind J +jump\n"));
    launch(hl);
    tick(0,0,16000); tick(0,0,16000);
    assert(!g_vkDown['D']); // stick was already held at launch
    tick(); events.clear(); rawDown.clear();
    tick(0,255,4500);
    assert(g_vkDown['J'] && !g_vkDown[VK_SPACE] && !g_vkDown['D']);
    assert(rawDown==std::vector<unsigned>{'J'});
    XINPUT_GAMEPAD xi=g_padState; GhInputMaskXInput(&xi);
    assert(!xi.sThumbLX && !xi.bRightTrigger && GhInputFilterMerged());
    GhWgiPadReading wgi{}; wgi.LeftThumbstickX=1.; wgi.RightTrigger=1.;
    GhInputMaskWgi(&wgi);
    assert(wgi.LeftThumbstickX==0. && wgi.RightTrigger==0.);
    tick(); assert(!g_vkDown['J'] && events.back().msg==WM_KEYUP);
    assert(ghrepo::WriteFileAtomic(L"valve\\config.cfg","unbindall\nbind D +moveright\nbind K +jump\n"));
    g_classicConfig->nextCheck=0;
    for (int i=0;i<100;++i) {
        tick(); auto snapshot=g_classicConfig->keys.load();
        if (snapshot && (*snapshot)[ghclassic::Jump]=='K') break;
        Sleep(10);
    }
    tick(); tick(0,255);
    assert(g_vkDown['K'] && !g_vkDown['J']); tick();

    // A manual pointer in a reported Half-Life menu can route around Keyboard;
    // neither native arrow selection nor the returning gameplay camera wraps.
    g_guestCursorReported=true;
    tick(); tick(XINPUT_GAMEPAD_DPAD_LEFT); assert(g_vkDown[VK_LEFT]);
    tick(); tick(XINPUT_GAMEPAD_DPAD_RIGHT); assert(g_vkDown[VK_RIGHT]);
    tick(); tick(XINPUT_GAMEPAD_RIGHT_THUMB); tick(0,0,0,24000);
    assert(wrapMenuX && g_kmPadPointer);
    g_guestCursorCount=-1;
    tick(0,0,0,24000); assert(!wrapMenuX);
    lookX=0;

    launch(gmod); tick(); wheel=0;
    tick(XINPUT_GAMEPAD_LEFT_SHOULDER); tick(XINPUT_GAMEPAD_LEFT_SHOULDER); assert(wheel==120);
    tick(); tick(XINPUT_GAMEPAD_RIGHT_SHOULDER); assert(wheel==0); tick();
    tick(XINPUT_GAMEPAD_A,255); assert(mouse==1 && g_vkDown[VK_SPACE]); tick();
    assert(!mouse && !g_vkDown[VK_SPACE]);
    tick(XINPUT_GAMEPAD_DPAD_DOWN); tick(); tick(XINPUT_GAMEPAD_A);
    assert(mouse==1 && !g_vkDown[VK_RETURN]); tick();
    launch(gmod); tick(); tick(XINPUT_GAMEPAD_A); assert(mouse==1);
    g_guestCursorReported=true;
    tick(XINPUT_GAMEPAD_A); assert(!mouse && !g_vkDown[VK_RETURN] && !g_kmPadPointer);
    tick(); tick(XINPUT_GAMEPAD_A); assert(!mouse && g_vkDown[VK_RETURN]);
    tick();
    tick(0,0,24000,-26000); assert(g_vkDown[VK_RIGHT] && !g_vkDown['D'] && !g_kmPadPointer && !lookX);
    tick(); events.clear();
    tick(XINPUT_GAMEPAD_LEFT_SHOULDER); assert(g_vkDown[VK_LEFT] && !g_vkDown[VK_TAB] && !wheel);
    assert(events.size()==1 && events[0].vk==VK_LEFT);
    tick(XINPUT_GAMEPAD_RIGHT_SHOULDER); assert(g_vkDown[VK_RIGHT] && !g_vkDown[VK_LEFT] && !wheel);
    tick(); assert(!g_vkDown[VK_RIGHT]);
    tick(XINPUT_GAMEPAD_RIGHT_THUMB); assert(!g_vkDown[VK_CONTROL] && g_kmPadPointer);
    tick(); tick(XINPUT_GAMEPAD_A); assert(mouse==1 && !g_vkDown[VK_RETURN] && !wrapMenuX);
    tick(XINPUT_GAMEPAD_DPAD_LEFT); assert(!mouse && g_kmPadPointer && g_vkDown[VK_LEFT]);
    tick(); tick(XINPUT_GAMEPAD_RIGHT_THUMB); assert(!g_kmPadPointer && g_inputMenuFocus.active);
    tick(); g_guestCursorNull=true; tick(); assert(!g_inputMenuFocus.active);
    // Movement and camera sweeps in opposite directions must stay independent.
    lookX=0;
    for (int i=0;i<12;++i) {
        const int before=lookX;
        Sleep(8); tick(0,0,-24000,28000);
        assert(g_vkDown['A'] && !g_vkDown['D'] && lookX>=before && g_inputFastAim);
    }
    assert(lookX>0);
    tick(); assert(!g_vkDown['A'] && !g_inputFastAim);
    GhInputScope player{70,true,2};
    assert(player.Store("builtin-off",false) && player.Activate());
    launch(hl); assert(!g_kmRemapOn && g_inputPlayer==2 && !GhInputFilterMerged());
    xi={}; xi.wButtons=XINPUT_GAMEPAD_A; xi.sThumbLX=23000; xi.bRightTrigger=255;
    GhInputMaskXInput(&xi);
    assert(xi.wButtons==XINPUT_GAMEPAD_A && xi.sThumbLX==23000 && xi.bRightTrigger==255);
    assert(player.Store("builtin-source",true));
    launch(hl); assert(!strcmp(g_ghProf.id,"builtin-goldsrc"));
    assert(player.Store("missing-custom",true));
    launch(hl); assert(missing==1 && !strcmp(g_ghProf.id,"builtin-goldsrc"));
    assert(player.Store("title-default",true)); launch(hl); assert(missing==1);
    auto custom=g_ghProf; strcpy(custom.id,"saved-layout");
    custom.bind[GH_SRC_RT]={GH_TGT_KEY,'Z'}; custom.dead=13000; custom.lookDead=6000;
    assert(GhInputSaveProfile(custom) && player.Store(custom.id,true));
    launch(hl); tick(); tick(0,255); assert(g_vkDown['Z'] && !g_vkDown['K'] && g_ghProf.dead==13000 && g_ghProf.lookDead==6000);
    GhInputScope first{70,true,1}; assert(first.Activate());
    assert(ghrepo::WriteFileAtomic(GhInputActivePath(),"70 builtin-off 0\n"));
    launch(hl); assert(!g_kmRemapOn && g_inputPlayer==1);
    assert(first.Store("title-default",true));
    launch(hl); assert(g_kmRemapOn && !strcmp(g_ghProf.id,"builtin-goldsrc"));
    // The guide tunes the active player's look speed without touching valve/config.cfg.
    GhInputSetSens(150);
    assert(g_ghProf.sens==150 && !GhInputIsBuiltinId(g_ghProf.id));
    launch(hl); assert(g_ghProf.sens==150 && g_ghProf.bind[GH_SRC_RT].kind==GH_TGT_GAME_JUMP);
    // Shipped FPS presets share Half-Life's right-stick threshold without
    // replacing a game's own button layout or an existing player's settings.
    for (const char* id : {"builtin-goldsrc","builtin-gmod","builtin-wasd-vgui","builtin-source","builtin-wasd"}) {
        GhInputProfile fps{};
        assert(GhInputBuiltinById(id,fps) && fps.lookDead==3000 && fps.bind[GH_SRC_RS].kind==GH_TGT_MOUSE);
    }
    launch(hl2);
    assert(!strcmp(g_ghProf.id,"builtin-wasd-vgui") && g_ghProf.dead==8000 &&
        g_ghProf.menuArrowTabs && g_ghProf.bind[GH_SRC_LB].vk=='Q');
    GhInputScope sourcePlayer{220,true,2};
    const std::string legacyProfile="id old-wasd\nname Local layout\nsens 135\ninvert 1\ndead 11000\nbind RS mouse\nbind LS wasd\n";
    assert(GhInputWriteBytes(GhInputProfPath("old-wasd"),legacyProfile) &&
        sourcePlayer.Store("old-wasd",true) && sourcePlayer.Activate());
    launch(hl2);
    assert(g_inputPlayer==2 && !strcmp(g_ghProf.id,"old-wasd") && g_ghProf.sens==135 &&
        g_ghProf.invertY && g_ghProf.dead==11000 && g_ghProf.lookDead==-1);
    GhProfileInfo layouts[64]{};
    const auto end=layouts+GhInputList(layouts,64);
    const auto hybrid=std::find_if(layouts,end,[](const GhProfileInfo& info) {
        return !strcmp(info.id,"builtin-native-look");
    });
    assert(hybrid!=end && hybrid->builtin && !wcscmp(hybrid->name,L"Native + Half-Life look"));
    GhInputProfile pointer{};
    assert(GhInputBuiltinById("builtin-mouse",pointer) && pointer.precisionPointer && pointer.lookDead==-1);
    GhTitle native{123,"builtin-off"};
    launch(native); tick(XINPUT_GAMEPAD_A,0,27000);
    // Picking focus with A and a tilted stick cannot operate the guest.
    GhSetGuestMenuMode(ghguestmenu::Mode::Focus);
    tick(XINPUT_GAMEPAD_A,0,27000);
    assert(!g_vkDown[VK_RETURN] && !g_vkDown[VK_RIGHT] && GhGuestMenuCapture());
    xi=g_padState; xi.wButtons|=XINPUT_GAMEPAD_X; GhInputMaskXInput(&xi);
    assert(xi.wButtons==XINPUT_GAMEPAD_X && !xi.sThumbLX && !g_kmRemapOn);
    wgi={}; wgi.Buttons=4; wgi.LeftThumbstickX=1.;
    GhInputMaskWgi(&wgi,false); assert(wgi.Buttons==4 && wgi.LeftThumbstickX==1.);
    GhInputMaskWgi(&wgi,true); assert(!wgi.Buttons && wgi.LeftThumbstickX==0.);
    tick(); tick(XINPUT_GAMEPAD_A); assert(g_vkDown[VK_RETURN] && !mouse);
    tick(); tick(XINPUT_GAMEPAD_B); assert(g_vkDown[VK_ESCAPE]);
    tick(); tick(0,0,-26000); assert(g_vkDown[VK_LEFT]); tick();
    events.clear();
    tick(XINPUT_GAMEPAD_LEFT_SHOULDER);
    assert(events.size()==3 && events[0].vk==VK_CONTROL && events[1].vk==VK_SHIFT && events[2].vk==VK_TAB);
    tick(XINPUT_GAMEPAD_RIGHT_SHOULDER);
    assert(events.size()==6 && events[3].msg==WM_KEYUP && events[3].vk==VK_TAB &&
           events[4].msg==WM_KEYUP && events[4].vk==VK_SHIFT && events[5].msg==WM_KEYDOWN && events[5].vk==VK_TAB);
    tick(); assert(events[6].vk==VK_TAB && events[7].vk==VK_CONTROL && !g_vkDown[VK_CONTROL]);
    tick(XINPUT_GAMEPAD_A,255,24000);
    GhSetGuestMenuMode(ghguestmenu::Mode::Gameplay);
    xi=g_padState; GhInputMaskXInput(&xi);
    assert(!xi.wButtons && !xi.sThumbLX && !xi.bRightTrigger && !g_vkDown[VK_RETURN]);
    tick(XINPUT_GAMEPAD_A,255,24000); xi=g_padState; GhInputMaskXInput(&xi); assert(!xi.wButtons && !xi.sThumbLX);
    tick(); tick(XINPUT_GAMEPAD_A,255,24000); xi=g_padState; GhInputMaskXInput(&xi);
    assert(xi.wButtons==XINPUT_GAMEPAD_A && xi.sThumbLX==24000 && xi.bRightTrigger==255);
    tick(); GhSetGuestMenuMode(ghguestmenu::Mode::Pointer); tick();
    tick(XINPUT_GAMEPAD_A,0,0,24000); assert(mouse==1 && g_kmPadPointer && !g_vkDown[VK_RETURN]); tick();
    tick(XINPUT_GAMEPAD_B); assert(!mouse && g_vkDown[VK_ESCAPE]); tick();
    wheel=0; tick(XINPUT_GAMEPAD_LEFT_SHOULDER); assert(wheel==120); tick();
    g_padConnected=false; tick(); g_padConnected=true; tick(XINPUT_GAMEPAD_A); assert(!mouse);
    tick(); tick(XINPUT_GAMEPAD_A); assert(mouse==1);
    launch(native); tick(); assert(!mouse && !GhGuestMenuCapture() && GhGetGuestMenuMode()==ghguestmenu::Mode::Gameplay);

    // A WASD game waits for a cursor report; Q/F are tab keys only inside its menus.
    GhTitle portal{400,"builtin-wasd-vgui"};
    launch(portal); tick(); tick(XINPUT_GAMEPAD_DPAD_LEFT);
    assert(!g_inputMenuFocus.active); tick();
    g_guestCursorReported=true; tick();
    tick(XINPUT_GAMEPAD_LEFT_SHOULDER); assert(g_vkDown[VK_LEFT] && !g_vkDown['Q']); tick();
    g_guestCursorNull=true; tick(); tick(XINPUT_GAMEPAD_LEFT_SHOULDER); assert(g_vkDown['Q'] && !g_vkDown[VK_LEFT]); tick();
    // A/B and both shoulders are reserved even if the user's remap puts a
    // modifier or another gameplay command on these physical controls.
    g_ghProf.bind[GH_SRC_A]={GH_TGT_KEY,'V'}; g_ghProf.bind[GH_SRC_B]={GH_TGT_KEY,'F'};
    g_ghProf.modifiers[GH_SRC_X]=GH_SRC_A+1;
    GhSetGuestMenuMode(ghguestmenu::Mode::Focus); tick();
    tick(XINPUT_GAMEPAD_A); assert(g_vkDown[VK_RETURN] && !g_vkDown['V']); tick();
    tick(XINPUT_GAMEPAD_B); assert(g_vkDown[VK_ESCAPE] && !g_vkDown['F']); tick();
    puts("Windows title profiles, guest focus and pointer, tab chords, controller masks and gameplay restoration passed");
}
