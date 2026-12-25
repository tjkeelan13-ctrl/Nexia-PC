// steam_addon.cpp -- Steam as a Greenhouse add-on (gh_addon_abi.h, docs/steam/README.md).
//
// Everything the Launcher used to carry for Steam, outside the loader:
//   - sign-in: QR device auth over our OWN CM client (ghdl::CmClient: WSS or anonymous TCP,
//     BeginAuthSessionViaQR, PollAuthSessionStatus with challenge rotation). No
//     steamclient engine and no Valve binary is involved. The host draws the code;
//     the module matrix comes from qrcodegen here.
//   - the owned library: Player.GetOwnedGames over the same client, cached by
//     account in LocalState\gh_owned_library.cache. The runtime also gets gh_owned.txt.
//   - downloads, resume and verify: ghdl::DownloadApp into host->installDir.
//
// The credential stays where the Steam engine expects it: LocalState\gh_cred.txt,
// three lines (account / SteamID / refresh token), the shim's format
// (corpus/shims/steam_api64.cpp), so the engine that runs Steam games logs in
// from it with no scan of its own. The refresh token is a SECRET: it is written
// to that file and nowhere else, scrubbed from memory after use, and never
// logged. The sign-in diagnostics also omit the account name and SteamID.
//
// The engine itself (steamclient64 + the shim) is not here: the add-on declares
// the "steam-runtime" service, and the Launcher brings the engine up only when a
// source provides it, after signIn() has returned (so the library fetch above is
// the account's only session while it runs).
//
// Build: toolchain/build-addon.sh --steam corpus/addons/steam/steam_addon.cpp OUT.dll
#include "../../../src/loader/gh_product_name.h"
#include "cm_downloader.h"               // namespace ghdl (WinHTTP + Winsock + BCrypt + zlib)
#include "cm_transfer_metrics.h"
#include "../../../src/loader/gh_workshop_loadouts.h"
#include "cm_workshop.h"                 // ghdl::Workshop* (PublishedFile.* over the same CM session)
extern "C" {
#include "qrcodegen.h"
}
#include "../../../src/loader/gh_addon_abi.h"
#include "../../../src/loader/gh_console_signin_policy.h"
#include "../../downloader/cm_owned_library.h"
#include <map>
#include <mutex>

static const GhHostApi* g_host = nullptr;
static std::wstring g_ls;                       // LocalState\ (trailing backslash)

static void Log(const std::string& s) { if (g_host && g_host->log) g_host->log(("ADDON steam: " + s).c_str()); }

static std::wstring W(const std::string& s)
{
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static void Scrub(std::string& s) { if (!s.empty()) SecureZeroMemory(&s[0], s.size()); s.clear(); }

static bool ReadHandleBytes(HANDLE file, std::string& out, DWORD limit)
{
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > limit) return false;
    const auto bytes = static_cast<DWORD>(size.QuadPart);
    out.assign(bytes, 0);
    DWORD read = 0;
    return !bytes || (ReadFile(file, out.data(), bytes, &read, nullptr) && read == bytes);
}

static bool ReadFileBytes(const std::wstring& p, std::string& out, DWORD limit = 16u << 20)
{
    HANDLE file = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool read = ReadHandleBytes(file, out, limit);
    CloseHandle(file);
    if (!read) out.clear();
    return read;
}

static bool WriteFileBytes(const std::wstring& p, const std::string& data)
{
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr);
    CloseHandle(h);
    return ok && wr == data.size();
}

// ---- credential (gh_cred.txt) ----------------------------------------------------
struct Cred { std::string account, token; uint64_t sid = 0; };

static std::mutex g_credentialMutex;
// A storage failure still requires QR for this process. A successful marker
// normally gates every provider instance, including across process restarts.
static bool g_unrecordedRejection = false;

static bool QrRequired()
{
    const auto path = g_ls + ghconsolelogin::kQrRequiredFile;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    const DWORD error = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
    return g_unrecordedRejection || (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND);
}

// Keep the OS handle through publication. Its share mode excludes writes and
// replacement even from an installed provider with a different in-process mutex.
struct SessionFile {
    HANDLE handle;
    explicit SessionFile(bool forDeletion = false) {
        const auto path = g_ls + L"gh_cred.txt";
        handle = CreateFileW(path.c_str(), GENERIC_READ | (forDeletion ? DELETE : 0), FILE_SHARE_READ,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (forDeletion && handle == INVALID_HANDLE_VALUE)
            handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    ~SessionFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    SessionFile(const SessionFile&) = delete;
    SessionFile& operator=(const SessionFile&) = delete;
};

static bool ReadSession(const SessionFile& file, Cred& c)
{
    std::string s;
    if (file.handle == INVALID_HANDLE_VALUE || !ReadHandleBytes(file.handle, s, 16u << 20)) {
        Scrub(s);
        return false;
    }
    size_t l1 = s.find('\n'), l2 = l1 == std::string::npos ? l1 : s.find('\n', l1 + 1);
    if (l2 != std::string::npos) {
        c.account = s.substr(0, l1);
        while (!c.account.empty() && (c.account.back() == '\r' || c.account.back() == ' ')) c.account.pop_back();
        c.sid = _strtoui64(s.substr(l1 + 1, l2 - l1 - 1).c_str(), nullptr, 10);
        c.token = s.substr(l2 + 1);
        while (!c.token.empty() && strchr("\r\n \t", c.token.back())) c.token.pop_back();
    }
    Scrub(s);
    if (c.sid && !c.token.empty() && !c.account.empty()) return true;
    Scrub(c.token);
    return false;
}

static bool CredRead(Cred& c)
{
    std::lock_guard lock(g_credentialMutex);
    return !QrRequired() && ReadSession(SessionFile{},c);
}

static bool MatchesSession(const SessionFile& file, uint64_t sid, const std::string& token,
                           const std::string& account)
{
    Cred current;
    bool same = ReadSession(file,current) && current.sid == sid && current.account == account &&
                current.token == token;
    Scrub(current.token);
    return same;
}

static bool WritePrivateFileAtomic(const std::wstring& path, const std::string& data);

static bool CredWrite(const Cred& c)
{
    std::lock_guard lock(g_credentialMutex);
    std::string s = c.account + "\n" + std::to_string((unsigned long long)c.sid) + "\n" + c.token + "\n";
    bool ok = WritePrivateFileAtomic(g_ls + L"gh_cred.txt", s);
    Scrub(s);
    if (!ok) return false;
    const auto marker = g_ls + ghconsolelogin::kQrRequiredFile;
    if (!DeleteFileW(marker.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    g_unrecordedRejection = false;
    return true;
}

// The SteamID a refresh token was issued to: its JWT payload's "sub". The poll
// response carries the account name and the token but no SteamID, and gh_cred.txt
// needs all three. Only the decoded digits leave this function.
static uint64_t JwtSubject(const std::string& jwt)
{
    size_t a = jwt.find('.'), b = a == std::string::npos ? a : jwt.find('.', a + 1);
    if (b == std::string::npos) return 0;
    std::string pay;
    uint32_t acc = 0; int bits = 0;
    for (size_t i = a + 1; i < b; ++i) {
        char ch = jwt[i]; int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '-' || ch == '+') v = 62;
        else if (ch == '_' || ch == '/') v = 63;
        else continue;
        acc = (acc << 6) | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; pay.push_back((char)((acc >> bits) & 0xFF)); }
    }
    uint64_t sid = 0;
    size_t k = pay.find("\"sub\"");
    if (k != std::string::npos) {
        k = pay.find_first_of("0123456789", k + 5);
        if (k != std::string::npos) sid = _strtoui64(pay.c_str() + k, nullptr, 10);
    }
    Scrub(pay);
    return sid;
}

// The runtime and older providers consume gh_owned.txt. Only the launcher cache
// is account-scoped; both use the same five TSV columns for game rows.
struct Owned {
    uint32_t     app = 0;
    std::wstring name;
    uint32_t     playForever = 0;
    uint32_t     play2Weeks  = 0;
    uint32_t     lastPlayed  = 0;
};
static std::vector<Owned> g_owned;
static std::mutex g_ownedLk;

static void OwnedReplace(std::string_view s)
{
    std::vector<Owned> v;
    size_t p = 0;
    while (p < s.size()) {
        size_t e = s.find_first_of("\r\n", p);
        std::string line(s.substr(p, e == std::string_view::npos ? std::string_view::npos : e - p));
        p = e == std::string::npos ? s.size() : e + 1;
        // Split on tabs: col 0 appid, col 1 name, cols 2-4 the play figures.
        std::string col[5];
        int nc = 0;
        for (size_t i = 0, start = 0; nc < 5; ++i) {
            if (i == line.size() || line[i] == '\t') {
                col[nc++] = line.substr(start, i - start);
                start = i + 1;
                if (i == line.size()) break;
            }
        }
        if (nc < 2) continue;
        Owned o;
        o.app = (uint32_t)strtoul(col[0].c_str(), nullptr, 10);
        while (!col[1].empty() && col[1].back() == ' ') col[1].pop_back();
        o.name = W(col[1]);
        o.playForever = (uint32_t)strtoul(col[2].c_str(), nullptr, 10);
        o.play2Weeks  = (uint32_t)strtoul(col[3].c_str(), nullptr, 10);
        o.lastPlayed  = (uint32_t)strtoul(col[4].c_str(), nullptr, 10);
        if (o.app && !o.name.empty()) v.push_back(o);
    }
    std::sort(v.begin(), v.end(), [](const Owned& a, const Owned& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
    std::lock_guard<std::mutex> lk(g_ownedLk);
    g_owned.swap(v);
}

static bool WritePrivateFileAtomic(const std::wstring& path, const std::string& data)
{
    const auto temporary = path + L".tmp." + std::to_wstring(GetCurrentProcessId()) +
                           L"." + std::to_wstring(GetCurrentThreadId());
    if (WriteFileBytes(temporary, data) &&
        MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temporary.c_str());
    return false;
}

// An unchanged index can serve offline pages even if its volume is read-only.
static bool PublishLibraryFile(const std::wstring& path, const std::string& data)
{
    std::string existing;
    return (ReadFileBytes(path, existing) && existing == data) || WritePrivateFileAtomic(path, data);
}

// Legacy game bridges consume this unscoped projection. Replace it from
// the current account's snapshot before a game can start during a refresh.
static bool OwnedLoad(uint64_t accountId, bool publishRuntime = false)
{
    std::string cache;
    ReadFileBytes(g_ls + L"gh_owned_library.cache", cache);
    const auto rows = ghdl::cached_library_rows(accountId, cache);
    if (publishRuntime) {
        const auto path = g_ls + L"gh_owned.txt";
        if (!PublishLibraryFile(path, std::string(rows)) &&
            !DeleteFileW(path.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) {
            OwnedReplace({});
            return false;
        }
    }
    OwnedReplace(rows);
    return true;
}

static bool RejectCurrentSession(uint64_t sid, const std::string& token, const std::string& account)
{
    std::lock_guard lock(g_credentialMutex);
    SessionFile file(true);
    if (QrRequired() || !MatchesSession(file,sid,token,account)) return false;

    const auto path = g_ls + ghconsolelogin::kQrRequiredFile;
    HANDLE marker = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_unrecordedRejection = marker == INVALID_HANDLE_VALUE || !FlushFileBuffers(marker);
    if (marker != INVALID_HANDLE_VALUE) CloseHandle(marker);
    if (GH_HOST_HAS(g_host, steamSessionRejected)) g_host->steamSessionRejected();
    OwnedReplace({});
    DeleteFileW((g_ls + L"gh_owned_library.cache").c_str());
    DeleteFileW((g_ls + L"gh_owned.txt").c_str());
    FILE_DISPOSITION_INFO remove{TRUE};
    // Mark the verified object, never delete a path that could have changed.
    SetFileInformationByHandle(file.handle, FileDispositionInfo, &remove, sizeof(remove));
    Log("Steam rejected the current saved sign-in; mobile approval required");
    return true;
}

static int FetchLibrary(const Cred& c)
{
    std::vector<ghdl::OwnedGame> games;
    int rc = ghdl::ListOwnedGames(c.sid, c.token, c.account, games);
    Log("ListOwnedGames rc=" + std::to_string(rc) + " games=" + std::to_string(games.size()));
    // Do not publish rows obtained for a login that changed while on the
    // network. Sign-out and interactive sign-in also serialize on the host.
    // The CM logon callback already invalidated exactly this credential.
    if (rc == -2) return -2;
    std::lock_guard lock(g_credentialMutex);
    SessionFile file;
    if (QrRequired() || !MatchesSession(file,c.sid,c.token,c.account)) return -3;
    if (rc != 0) return ghdl::library_refresh_result(rc);
    std::string out;
    int played = 0;
    for (auto& g : games) {
        out += std::to_string(g.app) + "\t";
        for (char ch : g.name) out.push_back((ch == '\t' || ch == '\r' || ch == '\n') ? ' ' : ch);
        out += "\t" + std::to_string(g.playForever) +
               "\t" + std::to_string(g.play2Weeks) +
               "\t" + std::to_string(g.lastPlayed) + "\n";
        if (g.playForever) ++played;
    }
    Log("owned games with a play record: " + std::to_string(played) + " of " +
        std::to_string(games.size()));
    // An authoritative empty reply also replaces every old row. The live
    // library comes from the reply even when the local cache cannot be saved.
    OwnedReplace(out);
    const auto scoped = g_ls + L"gh_owned_library.cache";
    if (!PublishLibraryFile(scoped, ghdl::owned_library_header(c.sid) + out)) {
        std::unordered_set<uint32_t> currentIds;
        for (const auto& game : games) currentIds.insert(game.app);
        std::string previous;
        if (!ReadFileBytes(scoped, previous) || !ghdl::can_keep_library_snapshot(c.sid, previous, currentIds))
            DeleteFileW(scoped.c_str());
    }
    if (PublishLibraryFile(g_ls + L"gh_owned.txt", out))
        Log("updated runtime owned list (" + std::to_string(games.size()) + " games)");
    return 0;
}

// ---- sign-in -----------------------------------------------------------------------
static bool QrMatrix(const std::string& url, std::vector<uint8_t>& m, int& size)
{
    static uint8_t qr[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
    if (!qrcodegen_encodeText(url.c_str(), tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) return false;
    size = qrcodegen_getSize(qr);
    m.assign((size_t)size * size, 0);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) m[(size_t)y * size + x] = qrcodegen_getModule(qr, x, y) ? 1 : 0;
    return true;
}

static int Screen(const std::vector<uint8_t>* m, int size, const wchar_t* status, const wchar_t* hint)
{
    if (!GH_HOST_HAS(g_host, signInScreen)) return 0;
    return g_host->signInScreen(L"Sign in to Steam", m && !m->empty() ? m->data() : nullptr, size, status, hint);
}

// Hold a screen for ms while still honouring B.
static bool ScreenFor(DWORD ms, const std::vector<uint8_t>* m, int size, const wchar_t* status, const wchar_t* hint)
{
    for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < ms; Sleep(30))
        if (Screen(m, size, status, hint)) return true;
    return false;
}

// CM connection and WebSocket waits run on the sign-in thread. Keep B live
// while waiting, and never publish a reply after the player backs out.
struct QrScreen {
    inline static thread_local QrScreen* current = nullptr;
    ghdl::CancelFn previous = ghdl::g_cancelFn;
    const std::vector<uint8_t>* modules = nullptr;
    int size = 0;
    const wchar_t* status = L"Connecting to Steam…";
    DWORD lastDraw = 0;
    bool skipped = false;
    QrScreen() {
        current = this;
        ghdl::g_cancelFn = []() -> int { return current->draw(false); };
    }
    ~QrScreen() { ghdl::g_cancelFn = previous; current = nullptr; }
    bool draw(bool force = true) {
        if (!skipped && (force || GetTickCount() - lastDraw >= 40)) {
            lastDraw = GetTickCount();
            skipped = Screen(modules, size, status, modules ?
                L"Scan with the Steam mobile app   ·   B to skip" : L"B to skip") != 0;
        }
        return skipped;
    }
};

// A cancelled renewal has an empty label. Every failure has an actionable,
// credential-free label, including when recovery is available on reinstall.
static bool QrSignIn(Cred& out, wchar_t* label, uint32_t cap, bool renewing = false)
{
    const auto fail = [&](const wchar_t* message) {
        if (label && cap) wcsncpy_s(label, cap, message, _TRUNCATE);
        return false;
    };
    if (label && cap) wcsncpy_s(label, cap, renewing ? L"" : L"Steam sign-in skipped", _TRUNCATE);
    const DWORD start = GetTickCount();
    constexpr DWORD timeout = 600000;
    constexpr int sessions = 5;
    const wchar_t* error = L"Steam connection failed";
    QrScreen ui;
    for (int attempt = 0; attempt < sessions; ++attempt) {
        if (GetTickCount() - start >= timeout) return fail(L"Steam QR sign-in timed out");
        ui.modules = nullptr;
        ui.size = 0;
        ui.status = attempt ? L"Trying another Steam server…" : L"Connecting to Steam…";
        if (ui.draw()) return false;
        ghdl::CmClient c;
        ghdl::CmConnectionCleanup connection{c};
        const auto retry = [&](const wchar_t* message, int code) {
            connection.close();
            if (ui.skipped) return false;
            error = message;
            Log("sign-in: " + std::string(message, message + wcslen(message)) +
                " result=" + std::to_string(code) + " attempt=" + std::to_string(attempt+1));
            if (code == 84) error = L"Steam sign-in rate limit reached. Try again later.";
            const bool again = code != 84 && attempt + 1 < sessions;
            ui.skipped = ScreenFor(again ? 1300 : 3000, nullptr, 0, error,
                                   again ? L"Retrying…   ·   B to skip" : L"B to skip");
            return again && !ui.skipped;
        };
        if (!c.connect_and_secure(true, attempt)) {
            if (retry(c.directoryUnavailable ? L"Steam server list and backup unavailable"
                                             : L"Could not connect to a Steam server", 0)) continue;
            break;
        }
        if (!c.directQr) {
            ui.status = L"Opening a Steam session…";
            if (ui.draw()) return false;
            if (!ghdl::CmClient::socket_timeouts(c.s, 8000) || !c.login_anon()) {
                if (retry(L"Steam could not open a sign-in session", c.logonResult)) continue;
                break;
            }
        }
        ui.status = L"Requesting your Steam QR code…";
        if (ui.draw()) return false;
        ghdl::CmClient::QrSession qs;
        int32_t er = c.qr_begin(GH_PRODUCT_DEVICE, qs);
        std::vector<uint8_t> matrix;
        if (er != 1 || !QrMatrix(qs.url, matrix, ui.size)) {
            if (retry(er != 1 ? L"Steam QR request failed" : L"Could not draw the Steam QR code", er)) continue;
            break;
        }
        Log(c.directQr ? "sign-in: QR ready over secure WebSocket" : "sign-in: QR ready over TCP");
        ui.modules = &matrix;
        bool remoteSeen = false;
        const DWORD pollMs = static_cast<DWORD>(qs.interval * 1000);
        DWORD nextPoll = GetTickCount() + pollMs;
        for (;;) {
            ui.status = remoteSeen ? L"Approve the sign-in on your phone…" : L"Waiting for you to scan…";
            if (ui.draw()) return false;
            if (GetTickCount() - start >= timeout) return fail(L"Steam QR sign-in timed out");
            if ((int)(GetTickCount() - nextPoll) < 0) { Sleep(30); continue; }
            bool remote = false, rotated = false;
            std::string tok, acct;
            er = c.qr_poll(qs, remote, rotated, tok, acct);
            nextPoll = GetTickCount() + pollMs;
            if (ui.skipped || er != 1 || GetTickCount() - start >= timeout) {
                Scrub(tok);
                if (ui.skipped) return false;
                if (GetTickCount() - start >= timeout) return fail(L"Steam QR sign-in timed out");
                break;
            }
            remoteSeen = remoteSeen || remote;
            if (!tok.empty()) {
                if (ui.draw()) { Scrub(tok); return false; }
                out.sid = JwtSubject(tok);
                out.account = acct;
                out.token.swap(tok);
                Scrub(tok);
                if (!out.sid || out.account.empty()) {
                    Scrub(out.token);
                    return fail(L"Steam returned an incomplete sign-in. Try a new QR code.");
                }
                if (!CredWrite(out)) {
                    Scrub(out.token);
                    return fail(L"Could not save Steam sign-in. Check available storage.");
                }
                Log("sign-in approved and saved");
                ScreenFor(900, nullptr, 0, L"Signed in ✓", L"");
                return true;
            }
            if (rotated && !QrMatrix(qs.url, matrix, ui.size)) { er = -2; break; }
        }
        if (!retry(L"Steam QR session expired or disconnected", er)) break;
    }
    return ui.skipped ? false : fail(error);
}

static int UseLocalLibrary(Cred& c, wchar_t* label, uint32_t cap)
{
    std::lock_guard lock(g_credentialMutex);
    SessionFile file;
    const bool ready = !QrRequired() && MatchesSession(file,c.sid,c.token,c.account) && OwnedLoad(c.sid, true);
    Scrub(c.token);
    if (!ready) {
        if (label && cap) wcsncpy_s(label, cap, L"Steam library cache is unavailable", _TRUNCATE);
        return 0;
    }
    if (label && cap) wcsncpy_s(label, cap, (L"signed in · " + W(c.account)).c_str(), _TRUNCATE);
    return 1;
}

static int BeginLibrarySession(wchar_t* label, uint32_t cap, int renew)
{
    OwnedReplace({});
    Cred c;
    if (renew || !CredRead(c)) {
        if (!QrSignIn(c, label, cap)) return 0;
    }
    return UseLocalLibrary(c, label, cap);
}

// Opening a QR is not a sign-out. Only an approved replacement changes the
// account, the published owned list or the launcher's recovery copy.
static int RenewLibrarySession(wchar_t* label, uint32_t cap)
{
    Cred c;
    if (!QrSignIn(c, label, cap, true)) return 0;
    return UseLocalLibrary(c, label, cap) ? 1 : -1;
}

static int RefreshLibrary()
{
    Cred c;
    if (!CredRead(c)) return -3;
    const int result = FetchLibrary(c);
    Scrub(c.token);
    return result;
}

static int SignIn(wchar_t* label, uint32_t cap)
{
    auto setLabel = [&](const std::wstring& s) { if (label && cap) { wcsncpy_s(label, cap, s.c_str(), _TRUNCATE); } };
    OwnedReplace({});
    Cred c;
    const bool usedSavedLogin = CredRead(c);
    if (!usedSavedLogin) {
        Log("no saved sign-in: QR");
        if (!QrSignIn(c, label, cap)) return 0;
    } else {
        Log("using saved sign-in");
    }
    OwnedLoad(c.sid);
    if (GH_HOST_HAS(g_host, status)) g_host->status(L"Loading your Steam library…");
    int rc = FetchLibrary(c);
    if (rc == -2 && usedSavedLogin) {
        Log("saved sign-in refused by Steam: QR");
        Scrub(c.token);
        Cred fresh;
        if (!QrSignIn(fresh, label, cap)) return 0;
        c = fresh;
        Scrub(fresh.token);
        OwnedLoad(c.sid);
        if (GH_HOST_HAS(g_host, status)) g_host->status(L"Loading your Steam library…");
        rc = FetchLibrary(c);
    }
    Scrub(c.token);
    if (rc == -2 || rc == -3) {
        setLabel(L"not signed in · sign-in changed");
        return 0;
    }
    setLabel(L"signed in · " + W(c.account) + (rc == -1 ? L" · offline" : L""));
    return 1;
}

// ---- library source ------------------------------------------------------------------
static void Enumerate(void* ctx, void (*emit)(void*, const GhAddonRow*))
{
    std::vector<Owned> v;
    { std::lock_guard<std::mutex> lk(g_ownedLk); v = g_owned; }
    for (const Owned& o : v) {
        GhAddonRow r = {};
        r.size = sizeof r;
        r.kind = GH_ROW_ACQUIRE;
        r.app = o.app;
        r.display = o.name.c_str();
        r.sub = L"owned";
        r.playForever = o.playForever;
        r.play2Weeks  = o.play2Weeks;
        r.lastPlayed  = o.lastPlayed;
        emit(ctx, &r);
    }
    Log("enumerate -> " + std::to_string(v.size()) + " owned");
}

static uint32_t NameFor(uint32_t app, wchar_t* buf, uint32_t cap)
{
    std::lock_guard<std::mutex> lk(g_ownedLk);
    for (const Owned& o : g_owned)
        if (o.app == app) {
            if (!buf || !cap) return 0;
            wcsncpy_s(buf, cap, o.name.c_str(), _TRUNCATE);
            return (uint32_t)wcslen(buf);
        }
    return 0;
}

static void DlProgress(void* ctx, const char* phase, int percent, int fdone, int ftot, unsigned long long bytes)
{
    if (ctx) {
        const auto totals = static_cast<const ghdl::TransferMetrics*>(ctx)->Read(GetTickCount64());
        if (GH_HOST_HAS(g_host, downloadIoMetrics))
            g_host->downloadIoMetrics(totals.networkBytes, totals.diskReadBytes, totals.installedBytes, totals.elapsedMs);
        else if (GH_HOST_HAS(g_host, downloadMetrics))
            g_host->downloadMetrics(totals.networkBytes, totals.installedBytes, totals.elapsedMs);
    }
    if (GH_HOST_HAS(g_host, progressFiles)) g_host->progressFiles(W(phase).c_str(), percent, fdone, ftot, bytes);
    else if (GH_HOST_HAS(g_host, progress)) g_host->progress(W(phase).c_str(), (uint64_t)percent, 100);
}

static int HostCancelled() { return GH_HOST_HAS(g_host, cancelRequested) ? g_host->cancelRequested() : 0; }

static int Acquire(const GhAddonRow* row, int mode)
{
    if (!row || !row->app || HostCancelled()) return 0;
    ghdl::g_logBudget = 256;
    Cred c;
    if (!CredRead(c)) {
        Log("acquire app=" + std::to_string(row->app) + ": not signed in");
        if (GH_HOST_HAS(g_host, status)) { g_host->status(L"Sign in to Steam first to download."); Sleep(2000); }
        return 0;
    }
    if (HostCancelled()) { Scrub(c.token); return 0; }
    wchar_t dir[MAX_PATH] = {};
    if (!GH_HOST_HAS(g_host, installDir) || !g_host->installDir(row->app, dir, MAX_PATH)) {
        Log("acquire app=" + std::to_string(row->app) + ": host gave no install folder");
        Scrub(c.token); return 0;
    }
    const bool verify = mode == GH_ACQ_VERIFY;
    ghdl::TransferMetrics transfer(GetTickCount64());
    auto* metrics = (GH_HOST_HAS(g_host, downloadIoMetrics) || GH_HOST_HAS(g_host, downloadMetrics)) ? &transfer : nullptr;
    DlProgress(metrics, "starting", 0, 0, 0, 0);
    char br[72] = {};
    std::string branch = "public";
    if (GH_HOST_HAS(g_host, steamBranch) && g_host->steamBranch(row->app, br, sizeof br)) branch = br;
    if (branch != "public") Log("acquire app=" + std::to_string(row->app) + " branch=" + branch);
    ghdl::g_dlSkipDepots.clear();
    if (GH_HOST_HAS(g_host, steamSkipDepots)) {
        uint32_t skip[32] = {};
        const uint32_t n = g_host->steamSkipDepots(row->app, skip, 32);
        ghdl::g_dlSkipDepots.assign(skip, skip + (n > 32 ? 32 : n));
        if (n) Log("acquire app=" + std::to_string(row->app) + " skips " + std::to_string(n) + " depot(s)");
    }
    // Cancel (B on the TV, or a paired phone, §66) stops at the next file; the tree stays
    // marked incomplete, so Resume picks it up later.
    ghdl::g_cancelFn = HostCancelled;
    const bool reuseCdnConnection = GH_HOST_HAS(g_host, steamFastDownloads) && g_host->steamFastDownloads();
    if (reuseCdnConnection) Log("reusing the CDN connection for game chunks");
    int rc = ghdl::DownloadApp(row->app, dir, branch, c.token, c.sid, c.account, DlProgress, metrics,
                               verify, reuseCdnConnection, metrics,
                               GH_HOST_HAS(g_host, steamMetadataFinished) ? g_host->steamMetadataFinished : nullptr,
                               GH_HOST_HAS(g_host, downloadPayloadPlan) ? g_host->downloadPayloadPlan : nullptr,
                               GH_HOST_HAS(g_host, downloadSpaceShortfall) ? g_host->downloadSpaceShortfall : nullptr);
    ghdl::g_cancelFn = nullptr;
    Scrub(c.token);
    if (rc != 0 && HostCancelled()) {
        Log(std::string(verify ? "verify" : "download") + " cancelled app=" + std::to_string(row->app));
        return 0;                                  // no error frame to hold: the user asked
    }
    Log(std::string(verify ? "verify" : "download") + " rc=" + std::to_string(rc) + " app=" + std::to_string(row->app));
    if (rc == 0) return 1;
    Sleep(3000);                                   // the host keeps the last progress frame (the error phase) up
    return 0;
}

// Verify re-checks an installed tree against Steam's manifests: only rows the
// console already has (the host also requires a Greenhouse-managed folder).
static int CanVerify(const GhAddonRow* row) { return row && row->app && row->kind == GH_ROW_LAUNCH; }

// Any row carrying a Steam app id (an installed or incomplete game) resumes and
// verifies through Steam.
static int Claims(const GhAddonRow* row) { return row && row->app; }

// The Packages page's Sign out (the user chose it and confirmed). Forgets the
// saved sign-in and the owned-library cache; the next start shows the QR screen.
static uint32_t Account(wchar_t* buf, uint32_t cap)
{
    if (!buf || !cap) return 0;
    Cred c;
    if (!CredRead(c)) return 0;
    Scrub(c.token);
    int n = MultiByteToWideChar(CP_UTF8, 0, c.account.c_str(), (int)c.account.size(), buf, (int)cap - 1);
    if (n < 0) n = 0;
    buf[n] = 0;
    return (uint32_t)n;
}

static int SignOut()
{
    std::lock_guard lock(g_credentialMutex);
    const bool cred = DeleteFileW((g_ls + L"gh_cred.txt").c_str()) != 0;
    const DWORD ce = cred ? 0 : GetLastError();
    DeleteFileW((g_ls + L"gh_owned_library.cache").c_str());
    const bool owned = DeleteFileW((g_ls + L"gh_owned.txt").c_str()) != 0;
    { std::lock_guard<std::mutex> lk(g_ownedLk); g_owned.clear(); }
    Log(std::string("sign-out (user): gh_cred.txt ") + (cred ? "deleted" : "not deleted err=" + std::to_string(ce)) +
        ", gh_owned.txt " + (owned ? "deleted" : "absent"));
    return cred || ce == ERROR_FILE_NOT_FOUND;
}

// ---- Steam Workshop --------------------------------------------------------
// Content lives on DevelopmentFiles (no quota); the per-app state file in
// LocalState is the contract with the steam_api64 shim, which answers the
// game's ISteamUGC subscribed/installed queries from it.
static std::wstring WsContentRoot(uint32_t app)
{
    std::wstring root = g_host->devRoot ? g_host->devRoot : g_ls.c_str();
    if (!root.empty() && root.back() != L'\\') root += L'\\';
    return root + L"gh_games\\workshop\\content\\" + std::to_wstring(app);
}
static std::wstring WsStatePath(uint32_t app) { return g_ls + L"gh_workshop_" + std::to_wstring(app) + L".txt"; }

static int WorkshopSync(uint32_t app)
{
    if (!app) return -1;
    Cred c;
    if (!CredRead(c)) { Log("workshop sync app=" + std::to_string(app) + ": not signed in"); return -10; }
    DlProgress(nullptr, "workshop: checking subscriptions", 0, 0, 0, 0);
    ghdl::WsSyncResult r;
    if (ghdl::g_logBudget < 1200) ghdl::g_logBudget = 1200;   // two lines per item
    {   // gh_ws_reserve_mb.txt: free MB to leave on the drive (default 4096, floor 512)
        std::string v; uint64_t mb = 4096;
        if (ReadFileBytes(g_ls + L"gh_ws_reserve_mb.txt", v) && atoi(v.c_str()) > 0) mb = (uint64_t)atoi(v.c_str());
        if (mb < 512) mb = 512;
        ghdl::g_wsReserve = mb << 20;
        if (mb != 4096) Log("workshop reserve " + std::to_string(mb) + " MB");
    }
    ghws::Policy policy;
    const auto local = g_ls + L"NexiaWorkshop_" + std::to_wstring(app) + L".cfg";
    ghws::Loadouts sets;
    if (!ghws::ReadLoadouts(g_ls,app,sets)) { Scrub(c.token); return -4; }
    if (!sets.Apply(policy) && GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::string data;
        if (!ReadFileBytes(local,data,128*1024) || !ghws::ParsePolicy(data,policy)) { Scrub(c.token); return -4; }
    }
    ghdl::g_cancelFn = HostCancelled; // B during sync plays with the current local cache.
    int rc = ghdl::WorkshopSync(app, c.sid, c.token, c.account, WsContentRoot(app), WsStatePath(app), DlProgress, nullptr, &r,policy);
    ghdl::g_cancelFn = nullptr;
    Scrub(c.token);
    Log("workshop sync app=" + std::to_string(app) + " rc=" + std::to_string(rc) + " subscribed=" + std::to_string(r.subscribed) +
        " installed=" + std::to_string(r.installed) + " fetched=" + std::to_string(r.fetched) + " removed=" + std::to_string(r.removed) +
        (r.cancelled ? " cancelled" : ""));
    return rc==0 && r.cancelled ? -6 : rc;
}

static int WorkshopQuery(uint32_t app, uint32_t sort, uint32_t page, const wchar_t* search,
                         void* ctx, void (*emit)(void*, const GhWorkshopItem*), uint32_t* total)
{
    if (!app || !emit) return -1;
    Cred c;
    if (!CredRead(c)) return -10;
    std::string q;
    if (search && *search) {
        int n = WideCharToMultiByte(CP_UTF8, 0, search, -1, nullptr, 0, nullptr, nullptr);
        if (n > 1) { q.resize(n); WideCharToMultiByte(CP_UTF8, 0, search, -1, q.data(), n, nullptr, nullptr); q.pop_back(); }
    }
    std::vector<ghdl::WsItem> items, membership;
    uint32_t tot = 0;
    int rc = -1;
    ghdl::CmClient cm;
    ghdl::CmConnectionCleanup connection{cm};
    if (cm.connect_and_secure() && cm.login_token(c.sid,c.token,c.account)) {
        if (sort == GH_WS_SORT_SUBSCRIBED) {
            rc = ghdl::ws_user_page(cm,c.sid,app,page ? page : 1,20,false,true,items,tot) ? 0 : -3;
        } else {
            if (ghdl::ws_query(cm,app,sort,page ? page : 1,20,q,items,&tot)) {
                if (ghdl::ws_membership(cm,app,items,membership)) rc=0;
                else {
                    membership.clear();
                    rc=ghdl::ws_subscribed(cm,c.sid,app,membership,true)?0:-3;
                }
            }
        }
    }
    connection.close();
    Scrub(c.token);
    if (rc) { Log("workshop query app=" + std::to_string(app) + " sort=" + std::to_string(sort) + " rc=" + std::to_string(rc)); return rc; }
    const auto st = ghdl::ws_state_read(WsStatePath(app));
    std::set<uint64_t> subscribed;
    for (const auto& entry : membership) subscribed.insert(entry.id);
    for (const auto& it : items) {
        const std::wstring title = W(it.title), desc = W(it.desc);
        GhWorkshopItem w = {};
        w.size = (uint32_t)sizeof w;
        w.flags = (sort == GH_WS_SORT_SUBSCRIBED || subscribed.count(it.id) ? GH_WS_SUBSCRIBED : 0) | (st.count(it.id) ? GH_WS_INSTALLED : 0);
        w.id = it.id; w.bytes = it.size; w.updated = it.updated; w.subscriptions = it.subs;
        w.title = title.c_str(); w.desc = desc.empty() ? nullptr : desc.c_str();
        std::vector<std::string> urls;
        ghws::AddPicture(urls,it.preview_url);
        for (const auto& u : it.pictures) ghws::AddPicture(urls,u);
        std::vector<const char*> pointers;
        for (const auto& u : urls) pointers.push_back(u.c_str());
        w.pictures = pointers.data();
        w.pictureCount = uint32_t(pointers.size());
        emit(ctx, &w);
    }
    if (total) *total = tot;
    return 0;
}

static int WorkshopSubscribe(uint32_t app, uint64_t id, int subscribe)
{
    if (!app || !id) return -1;
    Cred c;
    if (!CredRead(c)) return -10;
    int rc = ghdl::WorkshopSubscribe(app, c.sid, c.token, c.account, id, subscribe != 0);
    Scrub(c.token);
    Log(std::string("workshop ") + (subscribe ? "subscribe" : "unsubscribe") + " app=" + std::to_string(app) + " id=" +
        std::to_string((unsigned long long)id) + " rc=" + std::to_string(rc));
    return rc;
}

static int WorkshopSubscriptions(uint32_t app, void* ctx, void (*emit)(void*,uint64_t))
{
    if (!app || !emit) return -1;
    Cred cred;
    if (!CredRead(cred)) return -10;
    ghdl::CmClient cm;
    ghdl::CmConnectionCleanup connection{cm};
    std::vector<ghdl::WsItem> items;
    const bool ok = cm.connect_and_secure() && cm.login_token(cred.sid,cred.token,cred.account) &&
                    ghdl::ws_subscribed(cm,cred.sid,app,items,true);
    Scrub(cred.token);
    connection.close();
    if (!ok) return -3;
    for (const auto& it : items) emit(ctx,it.id);
    return 0;
}

static int WorkshopBatch(uint32_t app, const uint64_t* ids, uint32_t count, int subscribe,
                         void* ctx, int (*stop)(void*), void (*result)(void*,uint64_t,int))
{
    if (!app || !ids || !count || count > ghws::MaxItems || !result) return -1;
    Cred cred;
    if (!CredRead(cred)) return -10;
    ghdl::CmClient cm;
    ghdl::CmConnectionCleanup connection{cm};
    const bool ok = cm.connect_and_secure() && cm.login_token(cred.sid,cred.token,cred.account);
    Scrub(cred.token);
    int rc = ok ? 0 : -3;
    for (uint32_t n=0; ok && n<count && !(stop && stop(ctx)); ++n) {
        const int er = ghdl::ws_subscribe(cm,app,ids[n],subscribe != 0);
        result(ctx,ids[n], er == 1 ? 0 : -3);
        if (!er) { rc=-3; break; } // connection lost; leave remaining subscriptions untouched
    }
    connection.close();
    return rc;
}

static void Shutdown() {}

extern "C" __declspec(dllexport) int GhAddonInit(const GhHostApi* host, uint32_t hostAbi, GhAddonApi* out)
{
    if (!host || !out || hostAbi != GH_ADDON_ABI || out->size < offsetof(GhAddonApi, signIn)) return 1;
    if (host->size < offsetof(GhHostApi, progress) || !host->localState) return 1;
    g_host = host;
    g_ls = host->localState;
    if (!g_ls.empty() && g_ls.back() != L'\\') g_ls += L'\\';
    ghdl::g_logFn = [](const char* m) { if (g_host && g_host->log) g_host->log(m); };
    ghdl::g_logBudget = 256;
    ghdl::g_tempDir = g_ls;
    ghdl::g_rejectSavedLogin = RejectCurrentSession;
    const uint32_t mine = (uint32_t)sizeof(GhAddonApi);
    out->size = out->size < mine ? out->size : mine;
    out->abi = GH_ADDON_ABI;
    out->id = "steam";
    out->service = "steam-runtime";
    out->enumerate = Enumerate;
    out->nameFor = NameFor;
    out->acquire = Acquire;
    out->canVerify = CanVerify;
    out->shutdown = Shutdown;
    if (out->size >= offsetof(GhAddonApi, claims) + sizeof(out->claims)) {
        out->signIn = SignIn;
        out->claims = Claims;
    }
    if (out->size >= offsetof(GhAddonApi, signOut) + sizeof(out->signOut)) {
        out->account = Account;
        out->signOut = SignOut;
    }
    if (out->size >= offsetof(GhAddonApi, workshopSubscribe) + sizeof(out->workshopSubscribe)) {
        out->workshopSync = WorkshopSync;
        out->workshopQuery = WorkshopQuery;
        out->workshopSubscribe = WorkshopSubscribe;
    }
    if (out->size >= offsetof(GhAddonApi, acquireCancels) + sizeof(out->acquireCancels))
        out->acquireCancels = 1;
    if (out->size >= offsetof(GhAddonApi, parallelGameDownloads) + sizeof(out->parallelGameDownloads))
        out->parallelGameDownloads = 1;
    if (out->size >= offsetof(GhAddonApi, reportsDownloadIo) + sizeof(out->reportsDownloadIo))
        out->reportsDownloadIo = 1;
    if (out->size >= offsetof(GhAddonApi, backgroundGameDownloads) + sizeof(out->backgroundGameDownloads))
        out->backgroundGameDownloads = 1;
    if (out->size >= offsetof(GhAddonApi, simultaneousGameDownloads) + sizeof(out->simultaneousGameDownloads))
        out->simultaneousGameDownloads = 1;
    if (out->size >= offsetof(GhAddonApi, refreshLibrary) + sizeof(out->refreshLibrary)) {
        out->beginLibrarySession = BeginLibrarySession;
        out->refreshLibrary = RefreshLibrary;
    }
    if (out->size >= offsetof(GhAddonApi, renewLibrarySession) + sizeof(out->renewLibrarySession))
        out->renewLibrarySession = RenewLibrarySession;
    if (out->size >= offsetof(GhAddonApi, reportsSteamSessionRejection) + sizeof(out->reportsSteamSessionRejection))
        out->reportsSteamSessionRejection = 1;
    Log(std::string("GhAddonInit ok (host ") + (GH_HOST_HAS(host, signInScreen) ? "has" : "LACKS") + " signInScreen)");
    if (out->size >= offsetof(GhAddonApi, workshopBatch) + sizeof(out->workshopBatch)) {
        out->workshopSubscriptions = WorkshopSubscriptions;
        out->workshopBatch = WorkshopBatch;
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
