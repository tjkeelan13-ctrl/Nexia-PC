// Recovery for the packaged Steam provider and compatible installed providers.
// Steam's private LocalState file remains the ABI used by its game bridge.
// Only encrypted recovery data can be written to the internal development drive.
#pragma once
#include "gh_repo.h"
#include "gh_console_signin_policy.h"
#include <windows.h>
#include <aclapi.h>
#include <winrt/windows.foundation.h>
#include <winrt/windows.storage.streams.h>
#include <winrt/windows.security.cryptography.h>
#include <winrt/windows.security.cryptography.dataprotection.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef GH_RECOVERY_FIXTURE_STEP
#define GH_RECOVERY_FIXTURE_STEP(name) ((void)0)
#endif

namespace ghconsolelogin {
constexpr DWORD maxSession = 16 * 1024;
constexpr DWORD maxEnvelope = 128 * 1024;

struct Bytes : std::vector<uint8_t> {
    ~Bytes() { if (!empty()) SecureZeroMemory(data(), size()); }
};

// These optional App/UWP security APIs are resolved lazily. Older Xbox builds
// can still activate the launcher and keep using their private app data.
struct SecurityApi {
    // These are the two API sets named by the pinned WindowsApp import library.
    HMODULE base = LoadLibraryExW(L"api-ms-win-security-base-l1-1-0.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE provider = LoadLibraryExW(L"api-ms-win-security-provider-l1-1-0.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    template<class F> F resolve(const char* name) const {
        HMODULE module = std::strcmp(name, "GetSecurityInfo") == 0 ? provider : base;
        return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
    }
    decltype(&::GetTokenInformation) GetTokenInformation = resolve<decltype(&::GetTokenInformation)>("GetTokenInformation");
    decltype(&::IsValidSid) IsValidSid = resolve<decltype(&::IsValidSid)>("IsValidSid");
    decltype(&::GetLengthSid) GetLengthSid = resolve<decltype(&::GetLengthSid)>("GetLengthSid");
    decltype(&::InitializeAcl) InitializeAcl = resolve<decltype(&::InitializeAcl)>("InitializeAcl");
    decltype(&::AddAccessAllowedAceEx) AddAccessAllowedAceEx = resolve<decltype(&::AddAccessAllowedAceEx)>("AddAccessAllowedAceEx");
    decltype(&::InitializeSecurityDescriptor) InitializeSecurityDescriptor = resolve<decltype(&::InitializeSecurityDescriptor)>("InitializeSecurityDescriptor");
    decltype(&::SetSecurityDescriptorOwner) SetSecurityDescriptorOwner = resolve<decltype(&::SetSecurityDescriptorOwner)>("SetSecurityDescriptorOwner");
    decltype(&::SetSecurityDescriptorDacl) SetSecurityDescriptorDacl = resolve<decltype(&::SetSecurityDescriptorDacl)>("SetSecurityDescriptorDacl");
    decltype(&::SetSecurityDescriptorControl) SetSecurityDescriptorControl = resolve<decltype(&::SetSecurityDescriptorControl)>("SetSecurityDescriptorControl");
    decltype(&::GetSecurityInfo) GetSecurityInfo = resolve<decltype(&::GetSecurityInfo)>("GetSecurityInfo");
    decltype(&::GetSecurityDescriptorControl) GetSecurityDescriptorControl = resolve<decltype(&::GetSecurityDescriptorControl)>("GetSecurityDescriptorControl");
    decltype(&::GetAce) GetAce = resolve<decltype(&::GetAce)>("GetAce");
    bool Ready() const {
        return GetTokenInformation && IsValidSid && GetLengthSid &&
               InitializeAcl && AddAccessAllowedAceEx && InitializeSecurityDescriptor &&
               SetSecurityDescriptorOwner && SetSecurityDescriptorDacl && SetSecurityDescriptorControl &&
               GetSecurityInfo && GetSecurityDescriptorControl && GetAce;
    }
};
inline const SecurityApi& Security() { static const SecurityApi api; return api; }

inline bool SameSid(PSID a, PSID b)
{
    return a && b && Security().IsValidSid(a) && Security().IsValidSid(b) && Security().GetLengthSid(a) == Security().GetLengthSid(b) &&
           !std::memcmp(a, b, Security().GetLengthSid(a));
}

// Allow only the specific package and the owning Windows user. Do not accept
// a substituted directory, permissive inherited ACEs or a different owner.
class PrivateAccess {
    Bytes userInfo, packageInfo, acl;
    PSID user = nullptr, package = nullptr;
    SECURITY_DESCRIPTOR descriptor{};
    bool Query(TOKEN_INFORMATION_CLASS type, Bytes& data)
    {
        DWORD size = 0;
        const HANDLE token = GetCurrentProcessToken();
        Security().GetTokenInformation(token, type, nullptr, 0, &size);
        if (!size || size > 8192) return false;
        data.resize(size);
        return Security().GetTokenInformation(token, type, data.data(), size, &size) != FALSE;
    }
public:
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), &descriptor, FALSE};
    std::wstring slot;
    bool Init()
    {
        if (!Security().Ready() || !Query(TokenUser, userInfo) || !Query(TokenAppContainerSid, packageInfo)) return false;
        return Bind(reinterpret_cast<TOKEN_USER*>(userInfo.data())->User.Sid,
                    reinterpret_cast<TOKEN_APPCONTAINER_INFORMATION*>(packageInfo.data())->TokenAppContainer);
    }
    bool Bind(PSID owner, PSID app)
    {
        user = owner;
        package = app;
        if (!Security().Ready() || !user || !package || !Security().IsValidSid(user) || !Security().IsValidSid(package) || SameSid(user, package)) return false;
        Bytes identity;
        for (PSID s : {package, user}) {
            const auto* first = static_cast<const uint8_t*>(s);
            identity.insert(identity.end(), first, first + Security().GetLengthSid(s));
        }
        const auto digest = ghrepo::Sha256Hex(identity.data(), identity.size());
        if (digest.size() != 64) return false;
        slot = L"NexiaSession-" + std::wstring(digest.begin(), digest.end());
        acl.resize(sizeof(ACL) + 2 * sizeof(ACCESS_ALLOWED_ACE) + Security().GetLengthSid(user) + Security().GetLengthSid(package));
        const auto dacl = reinterpret_cast<PACL>(acl.data());
        return Security().InitializeAcl(dacl, DWORD(acl.size()), ACL_REVISION) &&
               Security().AddAccessAllowedAceEx(dacl, ACL_REVISION, 0, FILE_ALL_ACCESS, user) &&
               Security().AddAccessAllowedAceEx(dacl, ACL_REVISION, 0, FILE_ALL_ACCESS, package) &&
               Security().InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) &&
               Security().SetSecurityDescriptorOwner(&descriptor, user, FALSE) &&
               Security().SetSecurityDescriptorDacl(&descriptor, TRUE, dacl, FALSE) &&
               Security().SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED);
    }
    bool Check(HANDLE handle) const
    {
        PSID owner = nullptr;
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;
        GH_RECOVERY_FIXTURE_STEP("read_acl");
        if (Security().GetSecurityInfo(handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                            &owner, nullptr, &dacl, nullptr, &sd) != ERROR_SUCCESS) return false;
        SECURITY_DESCRIPTOR_CONTROL control{};
        DWORD revision = 0;
        bool valid = sd && SameSid(owner, user) && dacl && dacl->AceCount == 2 &&
                     Security().GetSecurityDescriptorControl(sd, &control, &revision) && (control & SE_DACL_PROTECTED);
        if (!valid) {
            if (!sd || !SameSid(owner, user)) GH_RECOVERY_FIXTURE_STEP("acl_owner");
            else if (!dacl || dacl->AceCount != 2) GH_RECOVERY_FIXTURE_STEP("acl_entry_count");
            else GH_RECOVERY_FIXTURE_STEP("acl_protection");
        }
        bool hasUser = false, hasPackage = false;
        for (DWORD i = 0; valid && i < 2; ++i) {
            void* raw = nullptr;
            if (!Security().GetAce(dacl, i, &raw)) { valid = false; break; }
            auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(raw);
            valid = ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && !ace->Header.AceFlags &&
                    ace->Mask == FILE_ALL_ACCESS;
            if (!valid) GH_RECOVERY_FIXTURE_STEP("acl_rights");
            if (valid) {
                hasUser |= SameSid(&ace->SidStart, user);
                hasPackage |= SameSid(&ace->SidStart, package);
            }
        }
        if (valid && (!hasUser || !hasPackage)) GH_RECOVERY_FIXTURE_STEP("acl_principals");
        LocalFree(sd);
        return valid && hasUser && hasPackage;
    }
};

inline bool Regular(HANDLE h, bool directory)
{
    FILE_ATTRIBUTE_TAG_INFO attr{};
    FILE_STANDARD_INFO info{};
    return GetFileInformationByHandleEx(h, FileAttributeTagInfo, &attr, sizeof(attr)) &&
           !(attr.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           GetFileInformationByHandleEx(h, FileStandardInfo, &info, sizeof(info)) &&
           !info.DeletePending && bool(info.Directory) == directory && (directory || info.NumberOfLinks == 1);
}

inline bool Missing(DWORD error) { return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND; }
inline bool Read(HANDLE h, Bytes& out, DWORD limit)
{
    LARGE_INTEGER size{};
    if (!Regular(h, false) || !GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > limit) return false;
    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    return ReadFile(h, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size();
}
inline bool Write(HANDLE h, const Bytes& data)
{
    DWORD written = 0;
    return !data.empty() && WriteFile(h, data.data(), DWORD(data.size()), &written, nullptr) &&
           written == data.size() && FlushFileBuffers(h);
}

// LOCAL=user binds the DPAPI envelope to the local machine and Windows user.
// Run the WinRT operation in an MTA, including when called from the UI STA.
inline bool Transform(bool protect, const Bytes& input, Bytes& output)
{
    using namespace winrt::Windows::Security::Cryptography;
    bool ok = false;
    std::thread worker([&] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            struct Uninit { ~Uninit() { winrt::uninit_apartment(); } } uninit;
            using DP = DataProtection::DataProtectionProvider;
            // Keep both factory references scoped to this initialized worker.
            // Static convenience methods cache factories across apartment teardown.
            auto buffers = winrt::try_get_activation_factory<CryptographicBuffer, ICryptographicBufferStatics>();
            if (!buffers) return;
            DP provider{nullptr};
            if (protect) {
                auto factory = winrt::try_get_activation_factory<DP, DataProtection::IDataProtectionProviderFactory>();
                if (!factory) return;
                provider = factory.CreateOverloadExplicit(L"LOCAL=user");
            } else {
                auto factory = winrt::try_get_activation_factory<DP>();
                if (!factory) return;
                provider = factory.ActivateInstance<DP>();
            }
            auto source = buffers.CreateFromByteArray(winrt::array_view<const uint8_t>(input));
            // OS-owned IBuffer data may be read-only. Copy through the
            // documented WinRT API and erase only the caller-owned byte arrays.
            auto op = protect ? provider.ProtectAsync(source) : provider.UnprotectAsync(source);
            if (op.wait_for(std::chrono::seconds(5)) != winrt::Windows::Foundation::AsyncStatus::Completed) {
                op.Cancel(); return;
            }
            const auto result = op.GetResults();
            const size_t length = result.Length();
            if (!length || length > (protect ? maxEnvelope : maxSession)) return;
            struct Copy {
                winrt::com_array<uint8_t> bytes;
                ~Copy() { if (!bytes.empty()) SecureZeroMemory(bytes.data(), bytes.size()); }
            } copy;
            buffers.CopyToByteArray(result, copy.bytes);
            if (copy.bytes.size() != length) return;
            output.assign(copy.bytes.begin(), copy.bytes.end());
            ok = true;
        } catch (...) {}
    });
    worker.join();
    return ok;
}

enum class Action { Restore, Save, Forget, Reject };

// App-local receipt distinguishes a previously created recovery copy from a
// console whose filesystem or OS never supported one. Record it before publish.
inline std::wstring Receipt(const std::wstring& local)
{
    return local + ((!local.empty() && local.back() == L'\\') ? L"" : L"\\") + L"NexiaSteamRecovery.active";
}
inline std::wstring QrPath(const std::wstring& local)
{
    return local + ((!local.empty() && local.back() == L'\\') ? L"" : L"\\") + kQrRequiredFile;
}
inline bool PresentOrInaccessible(const std::wstring& path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES || !Missing(GetLastError());
}
inline bool QrRequired(const std::wstring& local) { return PresentOrInaccessible(QrPath(local)); }
inline bool Mark(const std::wstring& receipt)
{
    winrt::file_handle h(CreateFileW(receipt.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    return h && Regular(h.get(), false) && FlushFileBuffers(h.get());
}
inline bool HasReceipt(const std::wstring& local)
{
    // A locked or unreadable receipt requires a confirmed clear.
    return PresentOrInaccessible(Receipt(local));
}

inline Result RunBound(Action action, std::wstring local, std::wstring root, PrivateAccess& access) noexcept
{
    try {
        if (local.empty() || root.size() < 4) return Result::Unavailable;
        // The rejection callback can run on a Steam worker. Keep restore and
        // backup publication in order with its deletion of the old envelope.
        static std::mutex serial;
        std::lock_guard lock(serial);
        const auto qrPath = QrPath(local);
        if ((action == Action::Restore || action == Action::Save) && PresentOrInaccessible(qrPath))
            return Result::QrRequired;
        if (action == Action::Reject) Mark(qrPath);
        const auto receipt = Receipt(local);
        if (local.back() != L'\\') local += L'\\';
        local += L"gh_cred.txt";
        while (root.size() > 3 && root.back() == L'\\') root.pop_back();
        const auto path = root + L"\\" + access.slot;
        const auto rejected = path + L"\\rescan.required";
        bool working = false;
        if (action == Action::Restore) {
            working = GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES;
            if (!working && !Missing(GetLastError())) return Result::Unavailable;
            // Ordinary restarts can use the existing working file while the
            // development drive is offline. A visible fence needs an ACL check
            // in case LocalState was too full to record the same rejection.
            if (working && GetFileAttributesW(rejected.c_str()) == INVALID_FILE_ATTRIBUTES)
                return Result::Done;
        }
        constexpr DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS;
        // Pin each directory against rename/deletion and reject junctions.
        winrt::file_handle dev(CreateFileW(root.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                      nullptr, OPEN_EXISTING, flags, nullptr));
        if (!dev) {
            // A missing or inaccessible drive cannot prove absence of a prior
            // account, including just after reinstall when LocalState was cleared.
            if (action == Action::Restore) Mark(receipt);
            return Result::Unavailable;
        }
        if (!Regular(dev.get(), true)) {
            if (action == Action::Restore) Mark(receipt);
            return Result::Unavailable;
        }
        GH_RECOVERY_FIXTURE_STEP("make_private_directory");
        if (action == Action::Save && !CreateDirectoryW(path.c_str(), &access.attributes) &&
            GetLastError() != ERROR_ALREADY_EXISTS) return Result::Unavailable;
        // Pin without DELETE access. Windows opens this parent during a
        // child-file rename and rejects a conflicting DELETE-access handle.
        // Never delete the directory if the filesystem ignored its ACL.
        winrt::file_handle dir(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES | READ_CONTROL,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, flags, nullptr));
        if (!dir) {
            if (Missing(GetLastError())) return Result::Absent;
            if (action == Action::Restore) Mark(receipt);
            return Result::Unavailable;
        }
        if (!Regular(dir.get(), true)) {
            if (action == Action::Restore) Mark(receipt);
            return Result::Unavailable;
        }
        const auto saved = path + L"\\session.bin", temp = path + L"\\pending.bin";
        if (!access.Check(dir.get())) {
            if (working) return Result::Done;
            // A filesystem can ignore an explicit DACL even when creating an
            // empty directory succeeds. Never open its contents. A previous
            // receipt still requires confirmed cleanup before sign-out.
            auto absent = [](const std::wstring& file) {
                return GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES && Missing(GetLastError());
            };
            if (absent(saved) && absent(temp)) return Result::Unsupported;
            if (action == Action::Restore) Mark(receipt);
            return Result::Unavailable;
        }
        auto remove = [&](const std::wstring& name) {
            winrt::file_handle h(CreateFileW(name.c_str(), DELETE | READ_CONTROL | FILE_READ_ATTRIBUTES, 0, nullptr,
                                        OPEN_EXISTING, flags, nullptr));
            if (!h) return Missing(GetLastError());
            if (!Regular(h.get(), false) || !access.Check(h.get())) return false;
            FILE_DISPOSITION_INFO disp{TRUE};
            return !!SetFileInformationByHandle(h.get(), FileDispositionInfo, &disp, sizeof(disp));
        };
        if (action == Action::Reject) {
            // Record revocation before touching the old envelope. A locked file
            // can survive app removal, when LocalState and its marker are lost.
            winrt::file_handle marker(CreateFileW(rejected.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES | READ_CONTROL,
                FILE_SHARE_READ, &access.attributes, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            const bool fenced = marker && Regular(marker.get(), false) && access.Check(marker.get()) && FlushFileBuffers(marker.get());
            const bool noTemp = remove(temp);
            const bool noSaved = remove(saved);
            return fenced || (noTemp && noSaved) ? Result::Done : Result::Unavailable;
        }
        if (action == Action::Forget)
            return remove(temp) && remove(saved) && remove(rejected) ? Result::Done : Result::Unavailable;
        if (action == Action::Restore) {
            if (PresentOrInaccessible(rejected)) {
                Mark(qrPath);
                return Result::QrRequired;
            }
            if (working) return Result::Done;
        }
        Bytes plain, encrypted;
        if (action == Action::Save) {
            GH_RECOVERY_FIXTURE_STEP("read_working_session");
            winrt::file_handle cred(CreateFileW(local.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                           OPEN_EXISTING, flags, nullptr));
            if (!cred || !Read(cred.get(), plain, maxSession)) return Result::Unavailable;
            GH_RECOVERY_FIXTURE_STEP("protect_session");
            if (!Transform(true, plain, encrypted)) return Result::Unavailable;
            GH_RECOVERY_FIXTURE_STEP("remove_prior_temporary");
            if (!remove(temp)) return Result::Unavailable;
            {
                GH_RECOVERY_FIXTURE_STEP("check_existing_backup");
                winrt::file_handle existing(CreateFileW(saved.c_str(), READ_CONTROL | FILE_READ_ATTRIBUTES,
                             FILE_SHARE_READ, nullptr, OPEN_EXISTING, flags, nullptr));
                if (existing ? (!Regular(existing.get(), false) || !access.Check(existing.get()))
                             : !Missing(GetLastError())) return Result::Unavailable;
            }
            GH_RECOVERY_FIXTURE_STEP("open_temporary");
            winrt::file_handle target(CreateFileW(temp.c_str(), GENERIC_WRITE | READ_CONTROL | FILE_READ_ATTRIBUTES, 0,
                                             &access.attributes, CREATE_NEW, flags, nullptr));
            if (!target || !Regular(target.get(), false) || !access.Check(target.get())) return Result::Unavailable;
            GH_RECOVERY_FIXTURE_STEP("write_temporary");
            const bool written = Write(target.get(), encrypted);
            target.close();
            const bool receiptReady = written && Mark(receipt);
            if (receiptReady && MoveFileExW(temp.c_str(), saved.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                // Only a fully committed replacement can re-enable recovery.
                return remove(rejected) ? Result::Done : Result::Unavailable;
            }
            remove(temp);
            GH_RECOVERY_FIXTURE_STEP(!written ? "write_temporary" : !receiptReady ? "record_receipt" : "publish_backup");
            return Result::Unavailable;
        }
        winrt::file_handle backup(CreateFileW(saved.c_str(), GENERIC_READ | READ_CONTROL, FILE_SHARE_READ, nullptr,
                                         OPEN_EXISTING, flags, nullptr));
        if (!backup) {
            if (Missing(GetLastError())) return Result::Absent;
            Mark(receipt);
            return Result::Unavailable;
        }
        if (!Mark(receipt) || !access.Check(backup.get()) || !Read(backup.get(), encrypted, maxEnvelope) ||
            !Transform(false, encrypted, plain)) return Result::Unavailable;
        // CREATE_NEW never overwrites a current account. Remove a failed write
        // through its handle so an unrelated file is never deleted by path.
        winrt::file_handle cred(CreateFileW(local.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                       FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!cred || !Write(cred.get(), plain)) {
            if (cred) { FILE_DISPOSITION_INFO disp{TRUE}; SetFileInformationByHandle(cred.get(), FileDispositionInfo, &disp, sizeof(disp)); }
            return Result::Unavailable;
        }
        return Result::Done;
    } catch (...) { return Result::Unavailable; }
}

inline Result Run(Action action, const wchar_t* local, const wchar_t* root) noexcept
{
    try {
        if (!local || !*local || !root) return Result::Unavailable;
        if ((action == Action::Restore || action == Action::Save) && QrRequired(local)) return Result::QrRequired;
        PrivateAccess access;
        if (access.Init()) return RunBound(action, local, root, access);
        if (action == Action::Reject) Mark(QrPath(local));
        return Result::Unsupported;
    } catch (...) {}
    return Result::Unavailable;
}
inline Result RejectRecovery(const wchar_t* local, const wchar_t* root) noexcept
{
    return Run(Action::Reject, local, root);
}

}
