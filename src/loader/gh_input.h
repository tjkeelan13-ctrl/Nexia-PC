// gh_input.h -- pad → keyboard/mouse profiles (Steam Input-style, overlay-owned).
//
// Header-only, included once from guest_loader.cpp (GH_LAUNCHER) after the
// input beds exist (g_padState, ApplyMouseSample, KM_Push, g_vkDown) and after
// ReadWholeFile / EnsureRealDir. Overlay UI in launcher_ui.h calls the GhInput*
// API; the UI thread pump calls GhInputApply() in place of OverlayPadToMouse.
#pragma once

#include <chrono>

#include "gh_keyboard_delivery.h"
#include "gh_universal_input.h"
#include "gh_pro_controls.h"
#include "gh_guest_menu.h"
#include "gh_repo.h"
#include "gh_classic_controls.h"
#include "gh_classic_config_win.h"

static_assert(ghinput::DpadUp == XINPUT_GAMEPAD_DPAD_UP &&
              ghinput::DpadDown == XINPUT_GAMEPAD_DPAD_DOWN &&
              ghinput::DpadLeft == XINPUT_GAMEPAD_DPAD_LEFT &&
              ghinput::DpadRight == XINPUT_GAMEPAD_DPAD_RIGHT &&
              ghinput::LB == XINPUT_GAMEPAD_LEFT_SHOULDER && ghinput::RB == XINPUT_GAMEPAD_RIGHT_SHOULDER &&
              ghinput::A == XINPUT_GAMEPAD_A && ghinput::B == XINPUT_GAMEPAD_B &&
              ghinput::X == XINPUT_GAMEPAD_X && ghinput::Y == XINPUT_GAMEPAD_Y);

enum {
    GH_SRC_A = 0, GH_SRC_B, GH_SRC_X, GH_SRC_Y,
    GH_SRC_LB, GH_SRC_RB,
    GH_SRC_L3, GH_SRC_R3,
    GH_SRC_DU, GH_SRC_DD, GH_SRC_DL, GH_SRC_DR,
    GH_SRC_START, GH_SRC_BACK,
    GH_SRC_LT, GH_SRC_RT,
    GH_SRC_LS, GH_SRC_RS,
    GH_SRC_COUNT
};

enum {
    GH_TGT_NONE = 0,
    GH_TGT_MOUSE_LEFT,
    GH_TGT_MOUSE_RIGHT,
    GH_TGT_MOUSE_MIDDLE,
    GH_TGT_WHEEL_UP,
    GH_TGT_WHEEL_DOWN,
    GH_TGT_MOUSE,     // analog stick → cursor
    GH_TGT_WASD,
    GH_TGT_ARROWS,
    GH_TGT_KEY,       // extra = virtual-key
    GH_TGT_GAME_MOVE, GH_TGT_GAME_JUMP
};

struct GhBind {
    int kind = GH_TGT_NONE;
    int vk   = 0;
};

struct GhInputProfile {
    char     id[32]   = {};
    wchar_t  name[32] = {};
    int      sens     = 100;   // 25–200, 100 = original OverlayPadToMouse scale
    int      invertY  = 0;
    int      dead     = 8000;
    int      lookDead = -1;   // older profiles use their single configured deadzone
    GhBind   bind[GH_SRC_COUNT]{};
    ghcontrols::Modifiers modifiers{};    // optional hold + press binding for each digital source
    GhBind   combo[ghcontrols::ButtonCount]{};
    bool     menuNavigation = false;
    bool     menuArrowTabs = false;
    bool     precisionPointer = false;
};

struct GhProfileInfo {
    char     id[32]   = {};
    wchar_t  name[32] = {};
    bool     builtin  = false;
};

struct GhPadSwallow {
    WORD buttons = 0;
    bool ls = false, rs = false, lt = false, rt = false;
};

static GhInputProfile g_ghProf{};
static std::atomic<uint32_t> g_ghGameKey = 0;
static bool           g_ghProfOn  = false;  // applied this session (mirrors g_kmRemapOn)
static unsigned       g_synMouse   = 0;
static_assert(GH_SRC_LS == ghcontrols::ButtonCount);
static ghcontrols::Chords g_inputChords;
static ghclassic::Movement g_gameMovement[2];
static bool g_classicTitleActive=false;
static bool g_inputFollowsGame=false;
static ghclassic::Keys g_inputLastGameKeys=ghclassic::DefaultKeys;
static ghcontrols::StickPointer g_inputPointer[2];
static ULONGLONG g_inputTick = 0;
static ghcontrols::MenuFocus g_inputMenuFocus{};
static ghguestmenu::Router g_guestMenuRouter;
static ghcontrols::Chords g_autoMenuButtons;
static std::atomic<ghguestmenu::Mode> g_guestMenuChoice{ghguestmenu::Mode::Gameplay};
static std::atomic<uint32_t> g_guestMenuCaptureMask{};
static std::atomic<uint32_t> g_guestNavigationMask{};
static ghcontrols::StickPointer g_guestMenuPointer;
// Some guests hide the OS cursor as soon as they see a connected controller.
// Publish pointer ownership together with the mapping, never the mutable profile.
static std::atomic<bool> g_gamePointer{};
static ghguestmenu::Mode GhGetGuestMenuMode() { return g_guestMenuChoice.load(); }
static uint32_t GhGuestMenuCapture() { return g_guestMenuCaptureMask.load(); }
static uint32_t GhInputNavigationCapture() { return g_guestNavigationMask.load(); }
static bool GhInputGamePointer() { return g_gamePointer.load(); }
static bool GhGuestForcedPointer() {
    return GhInputGamePointer() || GhGetGuestMenuMode() == ghguestmenu::Mode::Pointer;
}
static bool g_inputFastAim = false;
static uint16_t g_inputPublishedCombos{};
static bool g_inputIsSteam = false;
static int g_inputPlayer = 1;
// Guest polling is concurrent with overlay customization: read one published
// immutable mask instead of dereferencing the UI's editable profile.
static std::atomic<uint32_t> g_inputSwallowMask{};
static void GhPublishInputMask(uint16_t combos = 0);

static const wchar_t* GhSrcLabel(int src)
{
    switch (src) {
        case GH_SRC_A:     return L"A button";
        case GH_SRC_B:     return L"B button";
        case GH_SRC_X:     return L"X button";
        case GH_SRC_Y:     return L"Y button";
        case GH_SRC_LB:    return L"Left bumper";
        case GH_SRC_RB:    return L"Right bumper";
        case GH_SRC_L3:    return L"LS click";
        case GH_SRC_R3:    return L"RS click";
        case GH_SRC_DU:    return L"D-pad up";
        case GH_SRC_DD:    return L"D-pad down";
        case GH_SRC_DL:    return L"D-pad left";
        case GH_SRC_DR:    return L"D-pad right";
        case GH_SRC_START: return L"Start";
        case GH_SRC_BACK:  return L"Back";
        case GH_SRC_LT:    return L"Left trigger";
        case GH_SRC_RT:    return L"Right trigger";
        case GH_SRC_LS:    return L"Left stick";
        case GH_SRC_RS:    return L"Right stick";
        default:           return L"?";
    }
}

static const char* GhSrcTok(int src)
{
    static const char* t[GH_SRC_COUNT] = {
        "A","B","X","Y","LB","RB","L3","R3",
        "DU","DD","DL","DR","START","BACK","LT","RT","LS","RS"
    };
    return (src >= 0 && src < GH_SRC_COUNT) ? t[src] : "?";
}

static int GhSrcFromTok(const char* s)
{
    if (!s || !s[0]) return -1;
    for (int i = 0; i < GH_SRC_COUNT; ++i)
        if (_stricmp(s, GhSrcTok(i)) == 0) return i;
    return -1;
}

static bool GhSrcIsAnalog(int src)
{
    return src == GH_SRC_LS || src == GH_SRC_RS;
}

static void GhTgtLabel(const GhBind& b, wchar_t* out, int cap)
{
    if (!out || cap < 2) return;
    out[0] = 0;
    switch (b.kind) {
        case GH_TGT_NONE:         wcsncpy(out, L"—", cap - 1); break;
        case GH_TGT_MOUSE_LEFT:   wcsncpy(out, L"Left mouse", cap - 1); break;
        case GH_TGT_MOUSE_RIGHT:  wcsncpy(out, L"Right mouse", cap - 1); break;
        case GH_TGT_MOUSE_MIDDLE: wcsncpy(out, L"Middle mouse", cap - 1); break;
        case GH_TGT_WHEEL_UP:     wcsncpy(out, L"Wheel up", cap - 1); break;
        case GH_TGT_WHEEL_DOWN:   wcsncpy(out, L"Wheel down", cap - 1); break;
        case GH_TGT_MOUSE:        wcsncpy(out, L"Mouse", cap - 1); break;
        case GH_TGT_GAME_MOVE:    wcsncpy(out,L"Game movement",cap-1); break;
        case GH_TGT_GAME_JUMP:    wcsncpy(out,L"Game jump",cap-1); break;
        case GH_TGT_WASD:         wcsncpy(out, L"WASD", cap - 1); break;
        case GH_TGT_ARROWS:       wcsncpy(out, L"Arrows", cap - 1); break;
        case GH_TGT_KEY: {
            int vk = b.vk;
            if (vk >= 'A' && vk <= 'Z') { out[0] = (wchar_t)vk; out[1] = 0; }
            else if (vk >= '0' && vk <= '9') { out[0] = (wchar_t)vk; out[1] = 0; }
            else {
                const wchar_t* n = nullptr;
                switch (vk) {
                    case VK_SPACE: n = L"Space"; break;
                    case VK_RETURN: n = L"Enter"; break;
                    case VK_TAB: n = L"Tab"; break;
                    case VK_ESCAPE: n = L"Esc"; break;
                    case VK_BACK: n = L"Backspace"; break;
                    case VK_SHIFT: n = L"Shift"; break;
                    case VK_CONTROL: n = L"Ctrl"; break;
                    case VK_MENU: n = L"Alt"; break;
                    case VK_CAPITAL: n = L"Caps"; break;
                    case VK_LEFT: n = L"Left"; break;
                    case VK_RIGHT: n = L"Right"; break;
                    case VK_UP: n = L"Up"; break;
                    case VK_DOWN: n = L"Down"; break;
                    case VK_OEM_3: n = L"`"; break;
                    case VK_OEM_MINUS: n = L"-"; break;
                    case VK_OEM_PLUS: n = L"="; break;
                    case VK_OEM_4: n = L"["; break;
                    case VK_OEM_6: n = L"]"; break;
                    case VK_OEM_1: n = L";"; break;
                    case VK_OEM_7: n = L"'"; break;
                    case VK_OEM_COMMA: n = L","; break;
                    case VK_OEM_PERIOD: n = L"."; break;
                    case VK_OEM_2: n = L"/"; break;
                    default:
                        if (vk >= VK_F1 && vk <= VK_F12) {
                            swprintf(out, cap, L"F%d", vk - VK_F1 + 1);
                            return;
                        }
                        swprintf(out, cap, L"VK %d", vk);
                        return;
                }
                wcsncpy(out, n, cap - 1);
            }
            break;
        }
        default: wcsncpy(out, L"?", cap - 1); break;
    }
    out[cap - 1] = 0;
}

static std::wstring GhInputDir()
{
    return std::wstring(kLocalState) + L"gh_input\\";
}
static std::wstring GhInputProfDir()
{
    return GhInputDir() + L"profiles\\";
}
static std::wstring GhInputActivePath()
{
    return GhInputDir() + L"active.txt";
}
static std::wstring GhInputProfPath(const char* id)
{
    std::wstring w = GhInputProfDir();
    for (const char* p = id; p && *p; ++p) w.push_back((wchar_t)(unsigned char)*p);
    w += L".txt";
    return w;
}

static bool GhInputIsBuiltinId(const char* id)
{
    return id && (strcmp(id, "builtin-off") == 0 ||
                  strcmp(id, "builtin-geometrydash") == 0 ||
                  strcmp(id, "builtin-mouse") == 0 ||
                  strcmp(id, "builtin-wasd") == 0 || strcmp(id, "builtin-wasd-vgui") == 0 ||
                  strcmp(id, "builtin-source") == 0 || strcmp(id, "builtin-equipment") == 0 ||
                  strcmp(id, "builtin-native-look") == 0 ||
                  strcmp(id,"builtin-goldsrc")==0 || strcmp(id,"builtin-gmod")==0);
}

static void GhInputClearBinds(GhInputProfile& p)
{
    for (int i = 0; i < GH_SRC_COUNT; ++i) { p.bind[i].kind = GH_TGT_NONE; p.bind[i].vk = 0; }
}

static void GhInputMakeOff(GhInputProfile& p)
{
    memset(&p, 0, sizeof(p));
    strncpy(p.id, "builtin-off", 31);
    wcsncpy(p.name, L"Off", 31);
    p.sens = 100; p.dead = 8000; p.lookDead=-1;
}

static void GhInputMakeMouse(GhInputProfile& p)
{
    GhInputMakeOff(p);
    strncpy(p.id, "builtin-mouse", 31);
    wcsncpy(p.name, L"Mouse", 31);
    p.precisionPointer = true;
    p.bind[GH_SRC_A].kind  = GH_TGT_MOUSE_LEFT;
    p.bind[GH_SRC_B].kind  = GH_TGT_MOUSE_RIGHT;
    p.bind[GH_SRC_RT].kind = GH_TGT_WHEEL_UP;
    p.bind[GH_SRC_LT].kind = GH_TGT_WHEEL_DOWN;
    p.bind[GH_SRC_RS].kind = GH_TGT_MOUSE;
}

static void GhInputMakeGeometryDash(GhInputProfile& p)
{
    GhInputMakeOff(p);
    strcpy_s(p.id, "builtin-geometrydash");
    wcscpy_s(p.name, L"Geometry Dash");
    // A mirrors a physical left button, including sustained presses. The
    // secondary jump key never clicks a notice or menu under the pointer.
    p.precisionPointer = true;
    p.dead = 6500;
    p.bind[GH_SRC_LS].kind = GH_TGT_MOUSE;
    p.bind[GH_SRC_A].kind = GH_TGT_MOUSE_LEFT;
    p.bind[GH_SRC_B] = {GH_TGT_KEY, VK_ESCAPE};
    p.bind[GH_SRC_X] = {GH_TGT_KEY, VK_SPACE};
}

static void GhInputMakeNativeLook(GhInputProfile& p)
{
    GhInputMakeOff(p);
    strcpy_s(p.id, "builtin-native-look");
    wcscpy_s(p.name, L"Native + Half-Life look");
    // Every built-in gameplay mouse-look layout shares the Half-Life threshold.
    p.lookDead = 3000;
    p.bind[GH_SRC_RS].kind = GH_TGT_MOUSE;
}

static void GhInputMakeWasd(GhInputProfile& p)
{
    GhInputMakeNativeLook(p);
    strncpy(p.id, "builtin-wasd", 31);
    wcsncpy(p.name, L"WASD + Mouse", 31);
    p.bind[GH_SRC_A].kind  = GH_TGT_MOUSE_LEFT;
    p.bind[GH_SRC_B].kind  = GH_TGT_MOUSE_RIGHT;
    p.bind[GH_SRC_X].kind  = GH_TGT_KEY; p.bind[GH_SRC_X].vk = 'R';
    p.bind[GH_SRC_Y].kind  = GH_TGT_KEY; p.bind[GH_SRC_Y].vk = 'E';
    p.bind[GH_SRC_LB].kind = GH_TGT_KEY; p.bind[GH_SRC_LB].vk = 'Q';
    p.bind[GH_SRC_RB].kind = GH_TGT_KEY; p.bind[GH_SRC_RB].vk = 'F';
    p.bind[GH_SRC_LT].kind = GH_TGT_KEY; p.bind[GH_SRC_LT].vk = 'C';
    p.bind[GH_SRC_RT].kind = GH_TGT_KEY; p.bind[GH_SRC_RT].vk = VK_SPACE;
    p.bind[GH_SRC_L3].kind = GH_TGT_KEY; p.bind[GH_SRC_L3].vk = VK_SHIFT;
    p.bind[GH_SRC_R3].kind = GH_TGT_KEY; p.bind[GH_SRC_R3].vk = VK_CONTROL;
    p.bind[GH_SRC_START].kind = GH_TGT_KEY; p.bind[GH_SRC_START].vk = VK_ESCAPE;
    p.bind[GH_SRC_BACK].kind  = GH_TGT_KEY; p.bind[GH_SRC_BACK].vk  = VK_TAB;
    p.bind[GH_SRC_LS].kind = GH_TGT_WASD;
}

static void GhInputMakeSource(GhInputProfile& p)
{
    GhInputMakeWasd(p); // preserve the already tested movement, aim and face controls
    strcpy(p.id, "builtin-source");
    wcscpy(p.name, L"Classic FPS + menus");
    p.dead = 4500;
    p.menuNavigation = p.menuArrowTabs = p.precisionPointer = true;
    p.bind[GH_SRC_DU] = {GH_TGT_KEY,VK_UP};
    p.bind[GH_SRC_DD] = {GH_TGT_KEY,VK_DOWN};
    p.bind[GH_SRC_DL] = {GH_TGT_KEY,VK_LEFT};
    p.bind[GH_SRC_DR] = {GH_TGT_KEY,VK_RIGHT};
    p.bind[GH_SRC_LB] = {GH_TGT_WHEEL_DOWN,0};
    p.bind[GH_SRC_RB] = {GH_TGT_WHEEL_UP,0};
}

static void GhInputMakeClassicTitle(GhInputProfile& p,bool gmod)
{
    GhInputMakeSource(p);
    strcpy(p.id,gmod ? "builtin-gmod" : "builtin-goldsrc");
    wcscpy(p.name,gmod ? L"Garry's Mod" : L"Half-Life");
    p.dead=8000;      // full-strength digital walking from an intentional left-stick movement
    if (!gmod) {
        p.bind[GH_SRC_LS]={GH_TGT_GAME_MOVE,0};
        p.bind[GH_SRC_RT]={GH_TGT_GAME_JUMP,0};
    } else { // GMod interprets the player's existing WASD/Space/mouse bindings itself.
        p.bind[GH_SRC_LB]={GH_TGT_WHEEL_UP,0};
        p.bind[GH_SRC_RB]={GH_TGT_WHEEL_DOWN,0};
    }
}

static void GhInputMakeEquipment(GhInputProfile& p)
{
    GhInputMakeOff(p);
    strcpy(p.id, "builtin-equipment");
    wcscpy(p.name, L"Native + bumper wheel");
    p.bind[GH_SRC_LB] = {GH_TGT_WHEEL_DOWN,0};
    p.bind[GH_SRC_RB] = {GH_TGT_WHEEL_UP,0};
}

static bool GhInputBuiltinById(const char* id, GhInputProfile& p)
{
    if (!id) return false;
    if (!strcmp(id,"builtin-goldsrc") || !strcmp(id,"builtin-gmod")) {
        GhInputMakeClassicTitle(p,!strcmp(id,"builtin-gmod")); return true;
    }
    if (strcmp(id, "builtin-source") == 0) { GhInputMakeSource(p); return true; }
    if (strcmp(id, "builtin-equipment") == 0) { GhInputMakeEquipment(p); return true; }
    if (strcmp(id, "builtin-native-look") == 0) { GhInputMakeNativeLook(p); return true; }
    if (strcmp(id, "builtin-off") == 0)   { GhInputMakeOff(p);   return true; }
    if (strcmp(id, "builtin-mouse") == 0) { GhInputMakeMouse(p); return true; }
    if (strcmp(id, "builtin-geometrydash") == 0) { GhInputMakeGeometryDash(p); return true; }
    if (strcmp(id, "builtin-wasd-vgui") == 0) {
        GhInputMakeWasd(p);
        strcpy(p.id, id);
        wcscpy(p.name, L"WASD + Source menus");
        p.menuNavigation = p.menuArrowTabs = true;
        return true;
    }
    if (strcmp(id, "builtin-wasd") == 0)  { GhInputMakeWasd(p);  return true; }
    return false;
}

static bool GhInputWriteBytes(const std::wstring& path, const std::string& body)
{
    EnsureParentOf(path);
    return ghrepo::WriteFileAtomic(path, body);
}

static int GhTgtFromTok(const char* t, int* vkOut)
{
    if (!t) return GH_TGT_NONE;
    if (!_stricmp(t,"game_move")) return GH_TGT_GAME_MOVE;
    if (!_stricmp(t,"game_jump")) return GH_TGT_GAME_JUMP;
    if (_stricmp(t, "none") == 0)        return GH_TGT_NONE;
    if (_stricmp(t, "mouse_left") == 0)  return GH_TGT_MOUSE_LEFT;
    if (_stricmp(t, "mouse_right") == 0) return GH_TGT_MOUSE_RIGHT;
    if (_stricmp(t, "mouse_middle") == 0)return GH_TGT_MOUSE_MIDDLE;
    if (_stricmp(t, "wheel_up") == 0)    return GH_TGT_WHEEL_UP;
    if (_stricmp(t, "wheel_down") == 0)  return GH_TGT_WHEEL_DOWN;
    if (_stricmp(t, "mouse") == 0)       return GH_TGT_MOUSE;
    if (_stricmp(t, "wasd") == 0)        return GH_TGT_WASD;
    if (_stricmp(t, "arrows") == 0)      return GH_TGT_ARROWS;
    if (_strnicmp(t, "key", 3) == 0) {
        const char* p = t + 3;
        while (*p == ' ' || *p == '=' || *p == '_') ++p;
        const int vk = ghcontrols::ReadKey(p);
        if (vkOut) *vkOut = vk;
        return vk ? GH_TGT_KEY : GH_TGT_NONE;
    }
    return GH_TGT_NONE;
}

static const char* GhTgtTok(const GhBind& b)
{
    switch (b.kind) {
        case GH_TGT_MOUSE_LEFT:   return "mouse_left";
        case GH_TGT_MOUSE_RIGHT:  return "mouse_right";
        case GH_TGT_MOUSE_MIDDLE: return "mouse_middle";
        case GH_TGT_WHEEL_UP:     return "wheel_up";
        case GH_TGT_WHEEL_DOWN:   return "wheel_down";
        case GH_TGT_MOUSE:        return "mouse";
        case GH_TGT_GAME_MOVE:   return "game_move";
        case GH_TGT_GAME_JUMP:   return "game_jump";
        case GH_TGT_WASD:         return "wasd";
        case GH_TGT_ARROWS:       return "arrows";
        default:                  return "none";
    }
}

static bool GhInputParse(const std::string& text, GhInputProfile& p)
{
    if (text.size() > 8192) return false;
    GhInputMakeOff(p);
    p.id[0] = 0; p.name[0] = 0;
    size_t i = 0;
    while (i < text.size()) {
        size_t e = text.find('\n', i);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(i, e - i);
        i = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        size_t sp = line.find(' ');
        std::string k = (sp == std::string::npos) ? line : line.substr(0, sp);
        std::string v = (sp == std::string::npos) ? std::string() : line.substr(sp + 1);
        if (k == "id") {
            strncpy(p.id, v.c_str(), 31);
        } else if (k == "name") {
            MultiByteToWideChar(CP_UTF8, 0, v.c_str(), -1, p.name, 32);
            p.name[31] = 0;
        } else if (k == "sens") {
            p.sens = atoi(v.c_str());
            if (p.sens < 25) p.sens = 25;
            if (p.sens > 200) p.sens = 200;
        } else if (k == "invert") {
            p.invertY = (atoi(v.c_str()) != 0);
        } else if (k == "dead") {
            p.dead = atoi(v.c_str());
            if (p.dead < 0) p.dead = 0;
            if (p.dead > 30000) p.dead = 30000;
        } else if (k == "look_dead") {
            p.lookDead=std::clamp(atoi(v.c_str()),0,30000);
        } else if (k == "precision") {
            p.precisionPointer = v == "1";
        } else if (k == "menu") {
            p.menuNavigation = v == "1";
        } else if (k == "menu_arrow_tabs") {
            p.menuArrowTabs = v == "1";
        } else if (k == "chord") {
            // chord <hold> <press> <target> [VK]
            const auto first = v.find(' ');
            const auto second = first == v.npos ? v.npos : v.find(' ', first+1);
            if (second == v.npos) continue;
            const int mod = GhSrcFromTok(v.substr(0,first).c_str());
            const int src = GhSrcFromTok(v.substr(first+1,second-first-1).c_str());
            if (!ghcontrols::ValidPair(src,mod)) continue;
            int vk = 0;
            const int kind = GhTgtFromTok(v.c_str()+second+1, &vk);
            if (kind < GH_TGT_MOUSE_LEFT || (kind > GH_TGT_WHEEL_DOWN && kind != GH_TGT_KEY && kind != GH_TGT_GAME_JUMP) ||
                (kind == GH_TGT_KEY && (vk < 1 || vk > 255))) continue;
            p.modifiers[src] = uint8_t(mod+1);
            p.combo[src] = {kind,vk};
        } else if (k == "bind") {
            size_t sp2 = v.find(' ');
            std::string src = (sp2 == std::string::npos) ? v : v.substr(0, sp2);
            std::string rest = (sp2 == std::string::npos) ? std::string() : v.substr(sp2 + 1);
            int si = GhSrcFromTok(src.c_str());
            if (si < 0) continue;
            int vk = 0;
            int kind = GhTgtFromTok(rest.c_str(), &vk);
            p.bind[si].kind = kind;
            p.bind[si].vk = (kind == GH_TGT_KEY) ? vk : 0;
        }
    }
    return p.id[0] != 0;
}

static std::string GhInputSerialize(const GhInputProfile& p)
{
    std::string s;
    char buf[128];
    snprintf(buf, sizeof(buf), "id %s\n", p.id);
    s += buf;
    char utf[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, p.name, -1, utf, 128, nullptr, nullptr);
    s += "name "; s += utf; s += "\n";
    snprintf(buf, sizeof(buf), "sens %d\ninvert %d\ndead %d\n", p.sens, p.invertY ? 1 : 0, p.dead);
    s += buf;
    for (int i = 0; i < GH_SRC_COUNT; ++i) {
        if (p.bind[i].kind == GH_TGT_NONE) continue;
        if (p.bind[i].kind == GH_TGT_KEY) {
            snprintf(buf, sizeof(buf), "bind %s %s\n", GhSrcTok(i), ghcontrols::KeyTarget(p.bind[i].vk).c_str());
        } else {
            snprintf(buf, sizeof(buf), "bind %s %s\n", GhSrcTok(i), GhTgtTok(p.bind[i]));
        }
        s += buf;
    }
    if (p.lookDead>=0) s += "look_dead "+std::to_string(p.lookDead)+"\n";
    if (p.precisionPointer) s += "precision 1\n";
    if (p.menuNavigation) s += "menu 1\n";
    if (p.menuArrowTabs) s += "menu_arrow_tabs 1\n";
    for (int i = 0; i < GH_SRC_LS; ++i) {
        if (!p.modifiers[i]) continue;
        s += std::string("chord ") + GhSrcTok(p.modifiers[i]-1) + " " + GhSrcTok(i) + " ";
        const auto& binding = p.combo[i];
        s += binding.kind == GH_TGT_KEY ? ghcontrols::KeyTarget(binding.vk) : GhTgtTok(binding);
        s += '\n';
    }
    return s;
}

static bool GhInputLoadFile(const char* id, GhInputProfile& p)
{
    if (!id || !ghcontrols::ProfileId(id)) return false;
    if (GhInputBuiltinById(id, p)) return true;
    std::vector<uint8_t> b;
    if (!ghrepo::ReadFileAll(GhInputProfPath(id), b, 8192) || b.empty()) return false;
    std::string t((char*)b.data(), b.size());
    if (!GhInputParse(t, p)) return false;
    strncpy(p.id, id, 31);
    return true;
}

// A prior selection of the shipped Classic FPS template follows that title's
// current version. A customized profile and an explicitly selected native layout are literal.
static bool GhInputLoadForTitle(const char* id,const GhTitle* title,GhInputProfile& profile)
{
    if (id && title && !strcmp(id,"builtin-source")) {
        if (title->steamAppId==70) id="builtin-goldsrc";
        else if (title->steamAppId==4000) id="builtin-gmod";
    }
    return GhInputLoadFile(id,profile);
}

static const char* GhInputFallbackId()
{
    std::vector<uint8_t> bytes;
    const bool legacy=ghrepo::ReadFileAll(std::wstring(kLocalState)+L"gh_remap.txt",bytes,128) &&
        !bytes.empty() && (bytes[0]=='1' || bytes[0]=='t' || bytes[0]=='T');
    return legacy ? "builtin-mouse" : "builtin-off";
}

static bool GhInputSaveProfile(const GhInputProfile& p)
{
    if (GhInputIsBuiltinId(p.id)) return true;
    return GhInputWriteBytes(GhInputProfPath(p.id), GhInputSerialize(p));
}

static uint32_t GhInputHashDir(const wchar_t* dir)
{
    if (!dir || !dir[0]) return 1;
    const wchar_t* last = dir;
    for (const wchar_t* p = dir; *p; ++p)
        if (*p == L'\\' || *p == L'/') last = p + 1;
    uint32_t h = 2166136261u;
    for (const wchar_t* p = last; *p; ++p) {
        wchar_t c = *p;
        if (c == L'\\' || c == L'/') break;
        h ^= (uint32_t)towlower(c);
        h *= 16777619u;
    }
    if (h == 0) h = 1;
    return h;
}

struct GhInputScope {
    uint32_t game;
    bool steam;
    int player;
    std::wstring File(int seat) const {
        return GhInputDir()+L"seats\\" + ghcontrols::ScopeName(game,steam,seat);
    }
    std::string ProfileId() const {
        char id[32]{};
        snprintf(id,sizeof(id),"pro-%c%08x-%d", steam?'s':'l',game,player);
        return id;
    }
    int Selected() const {
        std::vector<uint8_t> b;
        return ghrepo::ReadFileAll(File(0),b,4) && b.size()==1 && b[0]=='2' ? 2 : 1;
    }
    bool Activate() const { return GhInputWriteBytes(File(0),player==2 ? "2" : "1"); }
    bool Store(const char* id, bool on) const {
        return GhInputWriteBytes(File(player),std::string(on ? "+" : "-")+id);
    }
    bool Load(char (&id)[32],int& on) const {
        std::vector<uint8_t> b;
        return ghrepo::ReadFileAll(File(player),b,32) && !b.empty() &&
            ghcontrols::ReadChoice({reinterpret_cast<const char*>(b.data()),b.size()},id,on);
    }
};
// Accessible A and B remain available when a scope's alternate bindings differ.
static ghinput::MenuBindings GhUniversalLoadMenuBindings(ghinput::ProfileScope scope)
{
    ghinput::MenuBindings result;
    const auto name = ghinput::ProfileFileName(scope);
    if (name.empty()) return result;
    const auto path = std::wstring(kLocalState) + L"gh_universal_input\\" + name;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return result;
    char bytes[ghinput::MaxProfileBytes + 1];
    DWORD read = 0;
    const BOOL ok = ReadFile(file, bytes, sizeof(bytes), &read, nullptr);
    CloseHandle(file);
    if (!ok || !ghinput::ParseMenuBindings(std::string_view(bytes, read), result))
        Diag("INPUT universal menu profile invalid");
    return result;
}

static void GhInputNewId(char* out, int cap)
{
    static volatile long seq = 0;
    unsigned n = (unsigned)InterlockedIncrement(&seq);
    snprintf(out, cap, "%08x%08x", (unsigned)GetTickCount(), n);
}

static bool GhInputReadActive(uint32_t key, char* idOut, int idCap, int* onOut)
{
    if (idOut && idCap) idOut[0] = 0;
    if (onOut) *onOut = 0;
    std::vector<uint8_t> b;
    if (!ReadWholeFile(GhInputActivePath(), b) || b.empty()) return false;
    std::string t((char*)b.data(), b.size());
    size_t i = 0;
    char found[32] = {};
    int on = 0;
    bool hit = false;
    while (i < t.size()) {
        size_t e = t.find('\n', i);
        if (e == std::string::npos) e = t.size();
        std::string line = t.substr(i, e - i);
        i = e + 1;
        unsigned long k = 0; char id[32] = {}; int en = 1;
        if (sscanf(line.c_str(), "%lu %31s %d", &k, id, &en) < 2) continue;
        if ((uint32_t)k != key) continue;
        strncpy(found, id, 31);
        on = en;
        hit = true;
    }
    if (!hit) return false;
    if (idOut) strncpy(idOut, found, idCap - 1);
    if (onOut) *onOut = on;
    return true;
}

static void GhInputApplyEnabled(bool on)
{
    g_ghProfOn = on;
    g_kmRemapOn = on;
    GhPublishInputMask();
    // During launch the guest worker owns the profile until it publishes ready.
    // Resolve persisted keys here so the very first trigger uses the right binding.
    if (on && g_inputFollowsGame && !g_guestInputReady.load() && g_classicConfig &&
        !g_classicConfig->attempted.load()) {
        try { g_classicConfig->Refresh(); } catch (...) {}
        g_classicConfig->attempted.store(true);
        g_classicConfig->nextCheck=GetTickCount64()+2000;
        g_inputLastGameKeys=GhClassicGameKeys(GetTickCount64());
    }
}

static void GhInputSyncCursor(bool on)
{
    std::lock_guard<std::mutex> lk(g_kmMutex);
    if (on) {
        g_kmCurX = (LONG)g_winW / 2;
        g_kmCurY = (LONG)g_winH / 2;
        g_kmActive = true;
    } else {
        g_kmActive = false;
    }
}

static void GhInputSetSynKey(int vk, bool down);
static void GhInputReleaseAll()
{
    g_inputChords.Reset();
    for (auto& stick:g_gameMovement) stick={};
    for (auto& pointer : g_inputPointer) pointer.Reset();
    g_inputTick = 0;
    g_inputFastAim = false;
    g_autoMenuButtons.Reset();
    g_guestMenuRouter = {};
    g_guestMenuPointer.Reset();
    const bool transient = GhGuestMenuCapture() || g_inputMenuFocus.visible || g_inputMenuFocus.active || g_inputMenuFocus.blockedButtons || g_inputPublishedCombos;
    g_inputMenuFocus = {};
    if (transient) GhPublishInputMask();
    if (g_synMouse) {
        ApplyMouseSample(0, 0, 0, 0);
        g_synMouse = 0;
    }
    GhInputSetSynKey(VK_TAB,false);
    for (int vk = 1; vk < 256; ++vk) {
        if (!g_synVk[vk]) continue;
        GhInputSetSynKey(vk,false);
    }
}

// Set-1 scan code for a virtual key. Source's inputsystem keys its button codes
// on the lParam scan code, not the VK, so a WM_KEYDOWN with scan 0 is KEY_NONE:
// Garry's Mod dropped every remapped key (W, Esc...) while the mouse half worked.
static UINT GhVkToScan(int vk, bool* extended)
{
    *extended = (vk == VK_RCONTROL || vk == VK_RMENU || vk == VK_INSERT || vk == VK_DELETE ||
                 vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT ||
                 (vk >= VK_LEFT && vk <= VK_DOWN));
    using Fn = UINT(WINAPI*)(UINT, UINT);
    static Fn real = nullptr; static bool tried = false;
    if (!tried) { tried = true; if (HMODULE u = GetModuleHandleA("user32.dll")) real = (Fn)GetProcAddress(u, "MapVirtualKeyW"); }
    if (real) { UINT sc = real((UINT)vk, 0 /*MAPVK_VK_TO_VSC*/); if (sc) return sc & 0xFF; }
    static const char kRow1[] = "QWERTYUIOP", kRow2[] = "ASDFGHJKL", kRow3[] = "ZXCVBNM";
    for (int i = 0; kRow1[i]; ++i) if (vk == kRow1[i]) return 0x10 + i;
    for (int i = 0; kRow2[i]; ++i) if (vk == kRow2[i]) return 0x1E + i;
    for (int i = 0; kRow3[i]; ++i) if (vk == kRow3[i]) return 0x2C + i;
    if (vk >= '1' && vk <= '9') return 0x02 + (vk - '1');
    switch (vk) {
        case '0':          return 0x0B;
        case VK_ESCAPE:    return 0x01;
        case VK_BACK:      return 0x0E;
        case VK_TAB:       return 0x0F;
        case VK_RETURN:    return 0x1C;
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return 0x1D;
        case VK_SHIFT:   case VK_LSHIFT:   return 0x2A;
        case VK_RSHIFT:    return 0x36;
        case VK_MENU:    case VK_LMENU:    case VK_RMENU:    return 0x38;
        case VK_SPACE:     return 0x39;
        case VK_UP:        return 0x48;
        case VK_LEFT:      return 0x4B;
        case VK_RIGHT:     return 0x4D;
        case VK_DOWN:      return 0x50;
        default:           return 0;
    }
}

static void GhInputSetSynKey(int vk, bool down)
{
    if (vk <= 0 || vk > 255 || g_synVk[vk].load(std::memory_order_relaxed) == down) return;
    bool extended = false;
    const UINT scan = GhVkToScan(vk, &extended);
    LPARAM lp = 1 | ((LPARAM)scan << 16);
    if (extended) lp |= (LPARAM)1 << 24;
    if (!down) lp |= ((LPARAM)1 << 30) | ((LPARAM)1 << 31);
    KM_DeliverKey(GhKeySource::Controller, vk, down, lp);
}

static short GhInputClampS(int v)
{
    if (v > 32767) return 32767;
    if (v < -32768) return (short)-32768;
    return (short)v;
}

static ghguestmenu::Sample GhGuestMenuSample(const XINPUT_GAMEPAD& g)
{
    return {g.wButtons,g.sThumbLX,g.sThumbLY,g.sThumbRX,g.sThumbRY,g.bLeftTrigger,g.bRightTrigger};
}

static void GhInputResumeFromGuide()
{
    if (!g_guestInputReady.load()) return;
    XINPUT_GAMEPAD g;
    { std::lock_guard<std::mutex> lock(g_padMutex); g = g_padState; }
    GhInputReleaseAll();
    g_guestMenuRouter.Resume(GhGetGuestMenuMode(),GhGuestMenuSample(g));
    GhPublishInputMask();
}

static void GhSetGuestMenuMode(ghguestmenu::Mode mode)
{
    if (!g_guestInputReady.load()) return;
    if (mode == ghguestmenu::Mode::Pointer) {
        std::lock_guard<std::mutex> lock(g_kmMutex);
        if (!g_kmActive) { g_kmCurX = LONG(g_winW)/2; g_kmCurY = LONG(g_winH)/2; }
        g_kmActive = true;
    }
    g_guestMenuChoice.store(mode);
    GhInputResumeFromGuide();
}

static void GhStripCaptured(XINPUT_GAMEPAD& g, uint32_t mask)
{
    g.wButtons &= ~WORD(mask);
    if (mask & ghguestmenu::LeftStick) g.sThumbLX = g.sThumbLY = 0;
    if (mask & ghguestmenu::RightStick) g.sThumbRX = g.sThumbRY = 0;
    if (mask & ghguestmenu::LeftTrigger) g.bLeftTrigger = 0;
    if (mask & ghguestmenu::RightTrigger) g.bRightTrigger = 0;
}

// Source can start capturing a bind or open a held-action menu on the
// direction's key-down. Keep that key in the profile through cursor changes.
// Explicit Focus / Pointer selections in the guide retain the full D-pad.
static bool GhProfileDpad(ghguestmenu::Mode choice)
{
    return choice == ghguestmenu::Mode::Gameplay && g_kmRemapOn &&
           g_classicTitleActive && g_title && g_title->steamAppId == 4000;
}

static void GhInputApplyAt(uint64_t sampleMs)
{
    if (!g_guestInputReady.load()) return;
    if (!g_guestRunning || g_overlayOpen) {
        GhInputReleaseAll();
        return;
    }
    const auto choice = GhGetGuestMenuMode();
    if (!g_kmRemapOn && choice == ghguestmenu::Mode::Gameplay && !GhGuestMenuCapture()) return;
    XINPUT_GAMEPAD g{};
    bool connected;
    {
        std::lock_guard<std::mutex> lk(g_padMutex);
        g = g_padState;
        connected = g_padConnected || g_synSticky;
    }
    if (!connected) {
        GhInputReleaseAll();
        GhPublishInputMask();
        return;
    }

    const bool chord = (g.wButtons & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)) ==
                       (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK);

    unsigned mouse = 0;
    short dx = 0, dy = 0, wheel = 0;
    bool wantMouse = false;
    bool wantKey[256] = {};

    auto down = [&](int src) -> bool {
        if (chord && (src == GH_SRC_START || src == GH_SRC_BACK)) return false;
        switch (src) {
            case GH_SRC_A:     return (g.wButtons & XINPUT_GAMEPAD_A) != 0;
            case GH_SRC_B:     return (g.wButtons & XINPUT_GAMEPAD_B) != 0;
            case GH_SRC_X:     return (g.wButtons & XINPUT_GAMEPAD_X) != 0;
            case GH_SRC_Y:     return (g.wButtons & XINPUT_GAMEPAD_Y) != 0;
            case GH_SRC_LB:    return (g.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
            case GH_SRC_RB:    return (g.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
            case GH_SRC_L3:    return (g.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
            case GH_SRC_R3:    return (g.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
            case GH_SRC_DU:    return (g.wButtons & XINPUT_GAMEPAD_DPAD_UP) != 0;
            case GH_SRC_DD:    return (g.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
            case GH_SRC_DL:    return (g.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
            case GH_SRC_DR:    return (g.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;
            case GH_SRC_START: return (g.wButtons & XINPUT_GAMEPAD_START) != 0;
            case GH_SRC_BACK:  return (g.wButtons & XINPUT_GAMEPAD_BACK) != 0;
            case GH_SRC_LT:    return g.bLeftTrigger > 40;
            case GH_SRC_RT:    return g.bRightTrigger > 40;
            default:           return false;
        }
    };

    const auto now = GetTickCount64();
    const unsigned elapsed = g_inputTick ? unsigned((std::min)(sampleMs-g_inputTick,uint64_t{45})) : 16;
    g_inputTick = sampleMs;
    auto physicalSources = [&] {
        uint16_t held = 0;
        for (int s=0; s<GH_SRC_LS; ++s) if (down(s)) held |= ghcontrols::Bit(s);
        if (chord) held |= ghcontrols::Bit(GH_SRC_START) | ghcontrols::Bit(GH_SRC_BACK);
        return held;
    };
    const auto gameKeys=g_inputFollowsGame ? GhClassicGameKeys(now) : ghclassic::DefaultKeys;
    if (gameKeys!=g_inputLastGameKeys) {
        GhInputReleaseAll();
        g_inputLastGameKeys=gameKeys;
    }
    const auto raw = g_autoMenuButtons.Poll(physicalSources(),{});
    const bool menuVisible = g_guestCursorCount.load() >= 0 && !g_guestCursorNull.load();
    const bool wasVisible = g_inputMenuFocus.visible;
    const auto blocked = g_inputMenuFocus.blockedButtons;
    const bool reported = g_guestCursorReported.load();
    // Only Half-Life needs a D-pad press to enter its initial menu before
    // ShowCursor/SetCursor. In GMod that used to latch menu mode in play.
    const bool classicStartup = g_classicTitleActive && !strcmp(g_ghProf.id,"builtin-goldsrc");
    const bool profileDpad = GhProfileDpad(choice);
    constexpr uint16_t dpadSources = ghcontrols::Bit(GH_SRC_DU) | ghcontrols::Bit(GH_SRC_DD) |
                                      ghcontrols::Bit(GH_SRC_DL) | ghcontrols::Bit(GH_SRC_DR);
    const uint16_t retained = profileDpad ? dpadSources : 0;
    // A held bind such as +menu can reveal a mouse-driven spawn menu.
    // Keep mouse look and click available when that cursor first appears.
    const bool pointerOnOpen = (raw.single & ~raw.newSingle & retained) &&
                               g_ghProf.bind[GH_SRC_RS].kind == GH_TGT_MOUSE;
    g_inputMenuFocus.Update(g_kmRemapOn && choice == ghguestmenu::Mode::Gameplay &&
                            g_ghProf.menuNavigation && menuVisible && (reported || classicStartup),reported,
                            raw.single & ~retained,raw.newSingle & ~retained,pointerOnOpen);
    const auto mode = g_inputMenuFocus.active ? ghguestmenu::Mode::Focus : choice;
    const bool changedMode = mode != g_guestMenuRouter.Current();
    const auto command = g_guestMenuRouter.Poll(mode,GhGuestMenuSample(g),DWORD(now),profileDpad);
    if (changedMode) {
        g_inputChords.Transfer(retained,physicalSources());
        for (auto& stick : g_gameMovement) stick={};
        for (auto& pointer : g_inputPointer) pointer.Reset();
        g_guestMenuPointer.Reset();
    }
    auto menuCapture = g_guestMenuRouter.Capture();
    if (g_inputMenuFocus.visible || (g_inputMenuFocus.blockedButtons & ghcontrols::Bit(GH_SRC_R3)))
        menuCapture |= XINPUT_GAMEPAD_RIGHT_THUMB;
    GhStripCaptured(g,menuCapture);
    const auto sources = g_inputChords.Poll(physicalSources(),g_ghProf.modifiers);
    if (sources.combo!=g_inputPublishedCombos || changedMode || wasVisible!=g_inputMenuFocus.visible ||
        blocked!=g_inputMenuFocus.blockedButtons || menuCapture!=GhGuestMenuCapture()) GhPublishInputMask(sources.combo);

    const bool gamePointer = GhInputGamePointer();
    const bool focus = mode == ghguestmenu::Mode::Focus;
    if (command.actions & ghinput::Back) wantKey[VK_ESCAPE]=true;
    if (focus) {
        if (command.actions & ghinput::Open) wantKey[VK_RETURN]=true;
        if (command.actions & ghinput::Up) wantKey[VK_UP]=true;
        if (command.actions & ghinput::Down) wantKey[VK_DOWN]=true;
        if (command.actions & ghinput::Left) wantKey[VK_LEFT]=true;
        if (command.actions & ghinput::Right) wantKey[VK_RIGHT]=true;
        const bool previous = command.actions & ghinput::PreviousTab;
        const bool next = command.actions & ghinput::NextTab;
        if (previous || next) {
            if (g_kmRemapOn && g_ghProf.menuArrowTabs)
                wantKey[previous ? VK_LEFT : VK_RIGHT]=true;
            else {
                wantKey[VK_CONTROL]=wantKey[VK_TAB]=true;
                if (previous) wantKey[VK_SHIFT]=true;
            }
        }
    } else if (mode == ghguestmenu::Mode::Pointer) {
        auto delta = g_guestMenuPointer.Poll(command.pointerX,command.pointerY,3000,100,elapsed,
                                             gamePointer ? unsigned(g_winW) : 1920u);
        dx = GhInputClampS(delta.x); dy = GhInputClampS(-delta.y);
        if (command.click) mouse |= 1;
        wheel = short(command.wheel * ghcontrols::WheelStep);
        wantMouse = true;
    }
    const int lookDead=g_ghProf.lookDead>=0 ? g_ghProf.lookDead : g_ghProf.dead;
    // The initial cursor count is zero even if the game never reports a menu.
    // Dedicated mouse layouts still use their original pointer response there.
    const bool pointerLayout = g_ghProf.precisionPointer && !g_ghProf.menuNavigation &&
        g_ghProf.bind[GH_SRC_LS].kind == GH_TGT_NONE;
    const bool knownMenu = menuVisible && (reported || g_inputMenuFocus.visible);
    const bool camera = mode == ghguestmenu::Mode::Gameplay && !knownMenu &&
        (!pointerLayout || (!menuVisible && g_ghProf.lookDead >= 0));
    g_inputFastAim = gamePointer || (g_kmRemapOn && camera && g_ghProf.bind[GH_SRC_RS].kind == GH_TGT_MOUSE &&
        std::hypot(double(g.sThumbRX),double(g.sThumbRY)) > lookDead);
    auto gameAction=[&](ghclassic::Action role,bool edge) {
        const auto key=gameKeys[role];
        if (key==ghclassic::WheelUp || key==ghclassic::WheelDown) {
            if (edge) wheel+=short(key==ghclassic::WheelUp ? ghcontrols::WheelStep : -ghcontrols::WheelStep);
        } else if (key==VK_LBUTTON || key==VK_RBUTTON || key==VK_MBUTTON) {
            mouse|=key==VK_LBUTTON ? 1 : key==VK_RBUTTON ? 2 : 4;
        } else if (key>0 && key<256) wantKey[key]=true;
    };
    auto applyTgt = [&](const GhBind& b, bool held, bool edge) {
        if (!held) return;
        switch (b.kind) {
            case GH_TGT_MOUSE_LEFT:   mouse |= 1; wantMouse = true; break;
            case GH_TGT_MOUSE_RIGHT:  mouse |= 2; wantMouse = true; break;
            case GH_TGT_MOUSE_MIDDLE: mouse |= 4; wantMouse = true; break;
            case GH_TGT_WHEEL_UP:     if (edge) wheel += ghcontrols::WheelStep; wantMouse = true; break;
            case GH_TGT_WHEEL_DOWN:   if (edge) wheel -= ghcontrols::WheelStep; wantMouse = true; break;
            case GH_TGT_GAME_JUMP:    gameAction(ghclassic::Jump,edge); break;
            case GH_TGT_KEY:
                if (b.vk > 0 && b.vk < 256) wantKey[b.vk] = true;
                break;
            default: break;
        }
    };

    for (int s=0; g_kmRemapOn && s<GH_SRC_LS; ++s) {
        const auto bit = ghcontrols::Bit(s);
        if (!(g_inputMenuFocus.blockedButtons & bit))
            applyTgt(g_ghProf.bind[s], sources.single & bit, sources.newSingle & bit);
        applyTgt(g_ghProf.combo[s], sources.combo & bit, sources.newCombo & bit);
    }

    auto applyStick = [&](int src, int sx, int sy) {
        const GhBind& b = g_ghProf.bind[src];
        const int dead = src==GH_SRC_RS && b.kind==GH_TGT_MOUSE ? lookDead : g_ghProf.dead;
        int ax = sx, ay = sy;
        if (ax > -dead && ax < dead) ax = 0;
        if (ay > -dead && ay < dead) ay = 0;
        if (b.kind == GH_TGT_MOUSE) {
            auto& pointer = g_inputPointer[src-GH_SRC_LS];
            ghcontrols::Delta d;
            if (gamePointer) {
                d = pointer.Poll(sx,sy,dead,g_ghProf.sens,elapsed,g_winW);
            } else if ((src==GH_SRC_RS && camera) || (menuVisible && g_ghProf.precisionPointer) ||
                (!menuVisible && g_ghProf.lookDead>=0)) {
                d = pointer.Poll(sx,sy,dead,g_ghProf.sens,elapsed);
            } else {
                pointer.Reset();
                d = {ax*28*g_ghProf.sens/100/32767, ay*28*g_ghProf.sens/100/32767};
            }
            dx = GhInputClampS(int(dx)+d.x);
            dy = GhInputClampS(int(dy)+(g_ghProf.invertY ? d.y : -d.y));
            wantMouse = true;
        } else if (b.kind==GH_TGT_GAME_MOVE || b.kind==GH_TGT_WASD || b.kind==GH_TGT_ARROWS) {
            auto& stick=g_gameMovement[src-GH_SRC_LS];
            const auto prior=stick.held;
            const auto active=stick.Poll(sx,sy,dead);
            constexpr int arrows[]{VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT};
            for (int i=0;i<4;++i) {
                if (!(active&(1u<<i))) continue;
                if (b.kind==GH_TGT_GAME_MOVE) gameAction(static_cast<ghclassic::Action>(i),!(prior&(1u<<i)));
                else wantKey[b.kind==GH_TGT_ARROWS ? arrows[i] : ghclassic::DefaultKeys[i]]=true;
            }
        } else {
            applyTgt(b, ax || ay, false); // digital-on-deflect, unused in templates
        }
    };
    if (g_kmRemapOn) {
        if (!(menuCapture & ghguestmenu::LeftStick)) applyStick(GH_SRC_LS, g.sThumbLX, g.sThumbLY);
        if (!(menuCapture & ghguestmenu::RightStick)) applyStick(GH_SRC_RS, g.sThumbRX, g.sThumbRY);
    }

    // Dispatch a complete keyboard chord in the order a physical keyboard
    // would, including a fresh Tab when opposite bumpers alternate each tick.
    if (!wantKey[VK_TAB] || g_synVk[VK_CONTROL]!=wantKey[VK_CONTROL] || g_synVk[VK_SHIFT]!=wantKey[VK_SHIFT])
        GhInputSetSynKey(VK_TAB,false);
    GhInputSetSynKey(VK_CONTROL,wantKey[VK_CONTROL]);
    GhInputSetSynKey(VK_SHIFT,wantKey[VK_SHIFT]);
    for (int vk = 1; vk < 256; ++vk) {
        if (wantKey[vk]) GhInputSetSynKey(vk, true);
        else if (g_synVk[vk]) GhInputSetSynKey(vk, false);
    }

    if (wantMouse || g_synMouse || mouse || dx || dy || wheel) {
        // Only the Half-Life menu's explicit R3 pointer wraps. Its controller
        // look, normal focus navigation and physical mouse keep their routes.
        const bool wrapMenuX = g_inputMenuFocus.visible && !focus && g_classicTitleActive &&
            g_title && g_title->steamAppId == 70;
        ApplyMouseSample(mouse, dx, dy, wheel, wrapMenuX);
    }
    g_synMouse = mouse;
}

static void GhInputApply()
{
    // GetTickCount64 quantizes adjacent samples on some systems. Integrate
    // stick velocity with the monotonic performance clock instead.
    const auto sampleMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    GhInputApplyAt(uint64_t(sampleMs));
}

static GhPadSwallow GhInputBuildSwallow(uint16_t combos)
{
    GhPadSwallow s{};
    if (!g_kmRemapOn) return s;
    auto bound = [combos](int src) {
        if (g_ghProf.bind[src].kind != GH_TGT_NONE) return true;
        return src < GH_SRC_LS && ((combos & ghcontrols::Bit(src)) ||
            std::find(g_ghProf.modifiers.begin(),g_ghProf.modifiers.end(),src+1) != g_ghProf.modifiers.end());
    };
    if (bound(GH_SRC_A))     s.buttons |= XINPUT_GAMEPAD_A;
    if (bound(GH_SRC_B))     s.buttons |= XINPUT_GAMEPAD_B;
    if (bound(GH_SRC_X))     s.buttons |= XINPUT_GAMEPAD_X;
    if (bound(GH_SRC_Y))     s.buttons |= XINPUT_GAMEPAD_Y;
    if (bound(GH_SRC_LB))    s.buttons |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (bound(GH_SRC_RB))    s.buttons |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (bound(GH_SRC_L3))    s.buttons |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (bound(GH_SRC_R3))    s.buttons |= XINPUT_GAMEPAD_RIGHT_THUMB;
    if (bound(GH_SRC_DU))    s.buttons |= XINPUT_GAMEPAD_DPAD_UP;
    if (bound(GH_SRC_DD))    s.buttons |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (bound(GH_SRC_DL))    s.buttons |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (bound(GH_SRC_DR))    s.buttons |= XINPUT_GAMEPAD_DPAD_RIGHT;
    if (bound(GH_SRC_START)) s.buttons |= XINPUT_GAMEPAD_START;
    if (bound(GH_SRC_BACK))  s.buttons |= XINPUT_GAMEPAD_BACK;
    s.lt = bound(GH_SRC_LT);
    s.rt = bound(GH_SRC_RT);
    s.ls = bound(GH_SRC_LS);
    s.rs = bound(GH_SRC_RS);
    return s;
}

static void GhPublishInputMask(uint16_t combos)
{
    auto follows=[](const GhBind& b){ return b.kind==GH_TGT_GAME_MOVE || b.kind==GH_TGT_GAME_JUMP; };
    g_inputFollowsGame=std::any_of(std::begin(g_ghProf.bind),std::end(g_ghProf.bind),follows) ||
                       std::any_of(std::begin(g_ghProf.combo),std::end(g_ghProf.combo),follows);
    g_inputPublishedCombos = combos;
    auto s = GhInputBuildSwallow(combos);
    uint32_t capture = g_guestMenuRouter.Capture();
    if (GhGetGuestMenuMode()!=ghguestmenu::Mode::Gameplay) capture |= ghguestmenu::MenuInputs;
    if (g_inputMenuFocus.visible || (g_inputMenuFocus.blockedButtons & ghcontrols::Bit(GH_SRC_R3)))
        capture |= XINPUT_GAMEPAD_RIGHT_THUMB;
    g_guestMenuCaptureMask.store(capture);
    // The same D-pad can surface as a third, semantic navigation reading
    // alongside XInput and Gamepad. Filter only the selected pad's bindings.
    // The desktop game chooses its own controller cursor if a gamepad
    // is reported at startup. In the dedicated mouse layout those same
    // controls already drive the Win32 pointer. Leave hybrid profiles and
    // the user's Off (native controller) choice alone.
    const bool mouseOnly = g_kmRemapOn && !g_customRun && g_inputIsSteam &&
        g_ghGameKey.load()==322170 && !strcmp(g_ghProf.id,"builtin-geometrydash");
    const uint32_t nav = mouseOnly ? (uint32_t(s.buttons) | ghguestmenu::LeftStick) :
        (GhProfileDpad(GhGetGuestMenuMode()) ? s.buttons & ghguestmenu::Directions : 0);
    g_guestNavigationMask.store(capture | nav);
    const bool mappedPointer = g_kmRemapOn && g_guestMenuRouter.Current()==ghguestmenu::Mode::Gameplay &&
        (g_ghProf.bind[GH_SRC_LS].kind==GH_TGT_MOUSE || g_ghProf.bind[GH_SRC_RS].kind==GH_TGT_MOUSE);
    const bool cursorOwned = GhGetGuestMenuMode()==ghguestmenu::Mode::Pointer || mappedPointer;
    const bool gamePointer = cursorOwned && g_inputIsSteam && g_ghGameKey.load()==322170;
    g_gamePointer.store(gamePointer);
    g_kmPadPointer.store(cursorOwned);
    // A mapped camera emits key, legacy mouse and raw mouse messages. Games can
    // poll these ranges separately and can also read WGI in the same frame.
    const bool filterMappedInput = g_kmRemapOn &&
        (g_classicTitleActive || gamePointer || g_ghProf.bind[GH_SRC_RS].kind == GH_TGT_MOUSE);
    g_inputSwallowMask.store(s.buttons | (unsigned(s.ls)<<16) | (unsigned(s.rs)<<17) |
                             (unsigned(s.lt)<<18) | (unsigned(s.rt)<<19) |
                             (unsigned(filterMappedInput)<<20) | (unsigned(mouseOnly)<<21));
}

static bool GhInputFilterMerged() { return (g_inputSwallowMask.load() & (1u<<20))!=0; }
static bool GhInputMouseOnly() {
    return g_guestRunning && g_guestInputReady.load() && (g_inputSwallowMask.load() & (1u<<21));
}

static GhPadSwallow GhInputSwallow(bool includeMenu)
{
    auto bits = g_inputSwallowMask.load() | (includeMenu ? GhGuestMenuCapture() : 0);
    return {WORD(bits),bool(bits&(1u<<16)),bool(bits&(1u<<17)),bool(bits&(1u<<18)),bool(bits&(1u<<19))};
}

static void GhInputMaskXInput(XINPUT_GAMEPAD* g)
{
    if (!g) return;
    GhPadSwallow s = GhInputSwallow(true);
    g->wButtons = (WORD)(g->wButtons & ~s.buttons);
    if (s.ls) { g->sThumbLX = 0; g->sThumbLY = 0; }
    if (s.rs) { g->sThumbRX = 0; g->sThumbRY = 0; }
    if (s.lt) g->bLeftTrigger = 0;
    if (s.rt) g->bRightTrigger = 0;
}

static void GhInputMaskWgi(GhWgiPadReading* out, bool includeMenu)
{
    if (!out) return;
    GhPadSwallow s = GhInputSwallow(includeMenu);
    if (s.buttons & XINPUT_GAMEPAD_START)           out->Buttons &= ~0x1u;
    if (s.buttons & XINPUT_GAMEPAD_BACK)            out->Buttons &= ~0x2u;
    if (s.buttons & XINPUT_GAMEPAD_A)               out->Buttons &= ~0x4u;
    if (s.buttons & XINPUT_GAMEPAD_B)               out->Buttons &= ~0x8u;
    if (s.buttons & XINPUT_GAMEPAD_X)               out->Buttons &= ~0x10u;
    if (s.buttons & XINPUT_GAMEPAD_Y)               out->Buttons &= ~0x20u;
    if (s.buttons & XINPUT_GAMEPAD_DPAD_UP)         out->Buttons &= ~0x40u;
    if (s.buttons & XINPUT_GAMEPAD_DPAD_DOWN)       out->Buttons &= ~0x80u;
    if (s.buttons & XINPUT_GAMEPAD_DPAD_LEFT)       out->Buttons &= ~0x100u;
    if (s.buttons & XINPUT_GAMEPAD_DPAD_RIGHT)      out->Buttons &= ~0x200u;
    if (s.buttons & XINPUT_GAMEPAD_LEFT_SHOULDER)   out->Buttons &= ~0x400u;
    if (s.buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER)  out->Buttons &= ~0x800u;
    if (s.buttons & XINPUT_GAMEPAD_LEFT_THUMB)      out->Buttons &= ~0x1000u;
    if (s.buttons & XINPUT_GAMEPAD_RIGHT_THUMB)     out->Buttons &= ~0x2000u;
    if (s.lt) out->LeftTrigger = 0;
    if (s.rt) out->RightTrigger = 0;
    if (s.ls) { out->LeftThumbstickX = 0; out->LeftThumbstickY = 0; }
    if (s.rs) { out->RightThumbstickX = 0; out->RightThumbstickY = 0; }
}

static void GhInputMaskWgi(GhWgiPadReading* out) { GhInputMaskWgi(out,true); }

static void GhInputBoot()
{
    EnsureRealDir(GhInputProfDir());
    if (g_ghProf.id[0] == 0) GhInputMakeOff(g_ghProf);
}

static void GhInputRemember()
{
    if (!g_ghGameKey) return;
    GhInputScope{g_ghGameKey.load(),g_inputIsSteam,g_inputPlayer}.Store(g_ghProf.id,g_kmRemapOn);
}

static bool GhInputSelectId(const char* id, bool persist)
{
    GhInputProfile p{};
    if (!GhInputLoadForTitle(id,g_title,p)) return false;
    GhInputReleaseAll();
    g_ghProf = p;
    bool on = (strcmp(p.id, "builtin-off") != 0);
    bool was = (bool)g_kmRemapOn;
    GhInputApplyEnabled(on);
    if (on && (!was || (!g_guestInputReady.load() && GhInputGamePointer()))) {
        GhInputSyncCursor(true);
        LONG x, y;
        { std::lock_guard<std::mutex> lk(g_kmMutex); x = g_kmCurX; y = g_kmCurY; }
        KM_Push(WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
    } else if (!on && was) {
        GhInputReleaseAll();
        GhInputSyncCursor(false);
    }
    if (persist) GhInputRemember();
    Diag(std::string("INPUT profile ") + (GhInputIsBuiltinId(p.id) ? p.id : "custom") + (on ? " on" : " off"));
    return true;
}

static void GhInputOnGuestStart(uint32_t app, const wchar_t* guestDir, const std::wstring& guest)
{
    GhInputBoot();
    g_guestMenuChoice.store(ghguestmenu::Mode::Gameplay);
    GhInputReleaseAll();
    g_guestCursorReported.store(false);
    g_guestCursorCount.store(0);
    g_guestCursorNull.store(false);
    g_inputIsSteam = app != 0;
    g_ghGameKey = app ? app : ghcontrols::LocalKey(guest);
    GhInputScope scope{g_ghGameKey.load(),g_inputIsSteam,1};
    g_inputPlayer = scope.player = scope.Selected();
    g_classicTitleActive=!g_customRun && g_title && (g_title->steamAppId==70 || g_title->steamAppId==4000);
    GhClassicStartConfig(g_title,guestDir);
    g_inputLastGameKeys=ghclassic::DefaultKeys;
    char id[32]{};
    int on=0;
    const bool scoped=scope.Load(id,on);
    const bool legacy=!scoped && scope.player==1 &&
        GhInputReadActive(app ? app : GhInputHashDir(guestDir),id,32,&on);
    const bool saved=(scoped || legacy) && strcmp(id,"title-default");
    const std::string context="INPUT active player="+std::to_string(scope.player)+
        " app="+std::to_string(app)+" ";
    if (saved && GhInputSelectId(id,false)) {
        GhInputApplyEnabled(on!=0 && strcmp(g_ghProf.id,"builtin-off"));
        if (!g_kmRemapOn) { GhInputReleaseAll(); GhInputSyncCursor(false); }
        Diag(context+(scoped ? "source=player " : "source=legacy ")+
             (GhInputIsBuiltinId(g_ghProf.id) ? g_ghProf.id : "custom")+(g_kmRemapOn ? " on" : " off"));
        return;
    }
    if (saved) GhRecordDiagnostic(ghdiag::Cause::SavedProfileUnavailable);
    if (g_title && !g_title->input.empty() && GhInputSelectId(g_title->input.c_str(),false)) {
        if (saved && !on) { GhInputApplyEnabled(false); GhInputReleaseAll(); GhInputSyncCursor(false); }
        Diag(context+(saved ? "source=missing-saved " : "source=title ")+
             (GhInputIsBuiltinId(g_ghProf.id) ? g_ghProf.id : "custom"));
        return;
    }
    GhInputSelectId(GhInputFallbackId(),false);
    if (saved && !on) { GhInputApplyEnabled(false); GhInputReleaseAll(); GhInputSyncCursor(false); }
    Diag(context+"source=fallback "+g_ghProf.id);
}

static void GhInputSetEnabled(bool on)
{
    if ((bool)g_kmRemapOn == on) return;
    if (on) {
        if (strcmp(g_ghProf.id, "builtin-off") == 0)
            GhInputSelectId("builtin-mouse", true);
        else {
            GhInputApplyEnabled(true);
            GhInputSyncCursor(true);
            LONG x, y;
            { std::lock_guard<std::mutex> lk(g_kmMutex); x = g_kmCurX; y = g_kmCurY; }
            KM_Push(WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
            GhInputRemember();
        }
    } else {
        GhInputApplyEnabled(false);
        GhInputReleaseAll();
        GhInputSyncCursor(false);
        GhInputRemember();
    }
    Diag(on ? "REMAP on" : "REMAP off");
}

static bool GhInputForkIfBuiltin()
{
    if (!GhInputIsBuiltinId(g_ghProf.id)) return false;
    if (strcmp(g_ghProf.id, "builtin-off") == 0) return false;
    char nid[32];
    GhInputNewId(nid, 32);
    strncpy(g_ghProf.id, nid, 31);
    wchar_t nm[32];
    wcsncpy(nm, g_ghProf.name, 31); nm[31] = 0;
    // keep the template name; user can rename
    (void)nm;
    GhInputSaveProfile(g_ghProf);
    GhInputRemember();
    Diag(std::string("INPUT forked ") + g_ghProf.id);
    return true;
}

static bool GhInputDuplicate()
{
    GhInputProfile p = g_ghProf;
    GhInputNewId(p.id, 32);
    wchar_t nm[32];
    swprintf(nm, 32, L"%.20s (copy)", g_ghProf.name[0] ? g_ghProf.name : L"Profile");
    wcsncpy(p.name, nm, 31); p.name[31] = 0;
    if (!GhInputSaveProfile(p)) return false;
    g_ghProf = p;
    GhInputApplyEnabled(true);
    GhInputRemember();
    Diag(std::string("INPUT dup ") + p.id);
    return true;
}

static bool GhInputNewFrom(const char* builtinId)
{
    GhInputProfile p{};
    if (!GhInputBuiltinById(builtinId, p)) GhInputMakeMouse(p);
    GhInputNewId(p.id, 32);
    if (wcscmp(p.name, L"Off") == 0) wcsncpy(p.name, L"Profile", 31);
    if (!GhInputSaveProfile(p)) return false;
    g_ghProf = p;
    GhInputApplyEnabled(true);
    GhInputRemember();
    return true;
}

static bool GhInputDeleteCurrent()
{
    if (GhInputIsBuiltinId(g_ghProf.id)) return false;
    std::wstring path = GhInputProfPath(g_ghProf.id);
    DeleteFileW(path.c_str());
    GhInputSelectId("builtin-mouse", true);
    return true;
}

static void GhInputRename(const wchar_t* name)
{
    if (!name || !name[0]) return;
    GhInputForkIfBuiltin();
    wcsncpy(g_ghProf.name, name, 31);
    g_ghProf.name[31] = 0;
    GhInputSaveProfile(g_ghProf);
}

static void GhInputSetBind(int src, int kind, int vk, int modifier = -1)
{
    if (src < 0 || src >= GH_SRC_COUNT || (modifier>=0 && !ghcontrols::ValidPair(src,modifier))) return;
    if (modifier>=0 && kind==GH_TGT_NONE && g_ghProf.modifiers[src]!=modifier+1) return;
    if (strcmp(g_ghProf.id,"builtin-off")==0) {
        if (kind==GH_TGT_NONE || !GhInputNewFrom("builtin-off")) return;
    } else {
        GhInputForkIfBuiltin();
    }
    const GhBind target{kind,kind==GH_TGT_KEY ? vk : 0};
    if (modifier<0) g_ghProf.bind[src] = target;
    else {
        g_ghProf.modifiers[src] = kind==GH_TGT_NONE ? 0 : uint8_t(modifier+1);
        g_ghProf.combo[src] = target;
    }
    GhPublishInputMask();
    GhInputSaveProfile(g_ghProf);
    GhInputRemember();
}

static void GhInputSetSens(int v)
{
    if (v < 25) v = 25;
    if (v > 200) v = 200;
    if (g_ghProf.sens == v) return;
    GhInputForkIfBuiltin();
    g_ghProf.sens = v;
    GhInputSaveProfile(g_ghProf);
}

static void GhInputSetInvert(bool on)
{
    int v = on ? 1 : 0;
    if (g_ghProf.invertY == v) return;
    GhInputForkIfBuiltin();
    g_ghProf.invertY = v;
    GhInputSaveProfile(g_ghProf);
}

static void GhInputSetDead(int v)
{
    if (v < 1000) v = 1000;
    if (v > 20000) v = 20000;
    if (g_ghProf.dead == v) return;
    GhInputForkIfBuiltin();
    g_ghProf.dead = v;
    GhInputSaveProfile(g_ghProf);
}

static int GhInputList(GhProfileInfo* out, int cap)
{
    if (!out || cap <= 0) return 0;
    int n = 0;
    auto add = [&](const char* id, const wchar_t* name, bool builtin) {
        if (n >= cap) return;
        strncpy(out[n].id, id, 31);
        wcsncpy(out[n].name, name, 31);
        out[n].name[31] = 0;
        out[n].builtin = builtin;
        ++n;
    };
    add("builtin-off",   L"Off",           true);
    add("builtin-mouse", L"Mouse",         true);
    add("builtin-wasd",  L"WASD + Mouse",  true);
    add("builtin-wasd-vgui", L"WASD + Source menus", true);
    add("builtin-source", L"Classic FPS + menus", true);
    add("builtin-goldsrc",L"Half-Life",true);
    add("builtin-gmod",L"Garry's Mod",true);
    add("builtin-geometrydash",L"Geometry Dash",true);
    add("builtin-equipment", L"Native + bumper wheel", true);
    add("builtin-native-look", L"Native + Half-Life look", true);

    const auto localProfile = GhInputScope{g_ghGameKey.load(),g_inputIsSteam,g_inputPlayer}.ProfileId();
    WIN32_FIND_DATAW fd{};
    std::wstring glob = GhInputProfDir() + L"*.txt";
    HANDLE h = FindFirstFileW(glob.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char id[32] = {};
            const wchar_t* w = fd.cFileName;
            int i = 0;
            for (; w[i] && w[i] != L'.' && i < 31; ++i) id[i] = (char)w[i];
            id[i] = 0;
            if (!id[0] || GhInputIsBuiltinId(id) || (!strncmp(id,"pro-",4) && id!=localProfile)) continue;
            GhInputProfile p{};
            if (!GhInputLoadFile(id, p)) continue;
            add(p.id, p.name[0] ? p.name : L"Profile", false);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return n;
}
