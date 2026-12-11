// Uses only synthetic bytes in two private temporary directories. The desktop
// token supplies the owner and a synthetic SID stands in for the package SID.
static const char* fixtureStep = "initialization";
#define GH_RECOVERY_FIXTURE_STEP(name) (fixtureStep = name)
#include "gh_console_signin.h"
#include <cassert>
#include <filesystem>
#include <fstream>

int wmain(int argc, wchar_t** argv)
{
    // The worker can also be the only active WinRT apartment in its process.
    // The second call must acquire fresh factories after the first worker exits.
    {
        ghconsolelogin::Bytes plain, envelope, roundtrip;
        plain.assign({42, 3, 77});
        assert(ghconsolelogin::Transform(true, plain, envelope));
        assert(ghconsolelogin::Transform(false, envelope, roundtrip) && plain == roundtrip);
    }
    // CoreApplication keeps WinRT initialized for the launcher lifetime. Give
    // the standalone Windows integration fixture the same apartment lifetime.
    winrt::init_apartment();
    struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
    using namespace ghconsolelogin;
    namespace fs = std::filesystem;
    assert(argc == 2);
    const fs::path base = argv[1], local = base / L"app", dev = base / L"dev";
    assert(fs::create_directories(local) && fs::create_directories(dev));
    assert(Run(Action::Restore, local.c_str(), dev.c_str()) == Result::Unsupported); // unpackaged desktop
    assert(CanSignOut(Result::Unsupported, false) && !CanSignOut(Result::Unsupported, true));
    assert(!CanSignOut(Result::Unavailable, false) && !CanSignOut(Result::Unavailable, true));
    assert(CanSignOut(Result::Absent, true) && CanSignOut(Result::Done, true));
    DWORD size = 0;
    GetTokenInformation(GetCurrentProcessToken(), TokenUser, nullptr, 0, &size);
    Bytes user;
    user.resize(size);
    assert(GetTokenInformation(GetCurrentProcessToken(), TokenUser, user.data(), size, &size));
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_APP_PACKAGE_AUTHORITY;
    PSID sid;
    assert(AllocateAndInitializeSid(&authority, 2, SECURITY_APP_PACKAGE_BASE_RID, 8451, 0, 0, 0, 0, 0, 0, &sid));
    PrivateAccess access;
    assert(access.Bind(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid, sid));
    const auto perform = [&](Action a) {
        fixtureStep = "begin";
        const Result r = RunBound(a, local.wstring(), dev.wstring(), access);
        if (r == Result::Unavailable) std::fprintf(stderr, "Synthetic session action %d stopped at %s\n", int(a), fixtureStep);
        return r;
    };
    const fs::path working = local / L"gh_cred.txt", slot = dev / access.slot / L"session.bin";
    assert(perform(Action::Restore) == Result::Absent && !HasReceipt(local.wstring()));
    assert(RunBound(Action::Restore, local.wstring(), (base / L"unmounted").wstring(), access) == Result::Unavailable);
    assert(HasReceipt(local.wstring()) && !CanSignOut(Result::Unavailable, true));
    assert(Mark(Receipt(local.wstring())));
    fs::remove(Receipt(local.wstring()));
    const std::string synthetic = "offline-fixture\n42\ndummy-value-for-local-storage-test\n";
    auto read = [](const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    std::ofstream(working, std::ios::binary) << synthetic;
    assert(perform(Action::Save) == Result::Done && HasReceipt(local.wstring()));
    assert(read(slot).size() > 0 && read(slot).find("dummy-value") == std::string::npos);
    const std::string replacement = "new-fixture\n43\nsecond-synthetic-value\n";
    std::ofstream(working, std::ios::binary) << replacement;
    assert(perform(Action::Save) == Result::Done); // atomic replacement in an existing private directory
    assert(fs::remove_all(local) >= 2 && fs::create_directory(local)); // simulate clear/uninstall
    assert(perform(Action::Restore) == Result::Done && read(working) == replacement && HasReceipt(local.wstring()));
    std::ofstream(working, std::ios::binary) << "current";
    assert(perform(Action::Restore) == Result::Done && read(working) == "current");

    // Steam's refusal fences a backup immediately, including if another
    // handle prevents its deletion. B or a restart cannot revive those bytes.
    const auto marker = slot.parent_path() / L"rescan.required";
    winrt::file_handle locked(CreateFileW(slot.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    assert(locked && perform(Action::Reject) == Result::Done);
    assert(QrRequired(local.wstring()) && fs::exists(marker));
    assert(perform(Action::Save) == Result::QrRequired && perform(Action::Restore) == Result::QrRequired);
    assert(Run(Action::Restore, local.c_str(), dev.c_str()) == Result::QrRequired); // even without package APIs
    assert(fs::remove(QrPath(local.wstring()))); // failed local marker with an undeletable working credential
    assert(perform(Action::Restore) == Result::QrRequired && QrRequired(local.wstring()));
    assert(fs::remove_all(local) >= 2 && fs::create_directory(local)); // reinstall loses the local marker
    assert(perform(Action::Restore) == Result::QrRequired && !fs::exists(working));
    locked.close();
    assert(perform(Action::Restore) == Result::QrRequired && !fs::exists(working));

    // Model a completed QR approval: commit a new working session, clear the
    // local marker, then re-enable reinstall recovery with a replacement backup.
    std::ofstream(working, std::ios::binary) << replacement;
    assert(fs::remove(QrPath(local.wstring())));
    assert(perform(Action::Save) == Result::Done && !fs::exists(marker));
    assert(fs::remove_all(local) >= 2 && fs::create_directory(local));
    assert(perform(Action::Restore) == Result::Done && read(working) == replacement);
    assert(!QrRequired(local.wstring()));

    winrt::file_handle busy(CreateFileW(slot.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    assert(fs::remove_all(local) >= 2 && fs::create_directory(local));
    assert(busy && perform(Action::Restore) == Result::Unavailable && HasReceipt(local.wstring()));
    assert(perform(Action::Forget) == Result::Unavailable && !CanSignOut(Result::Unavailable, true));
    busy.close();
    assert(perform(Action::Forget) == Result::Done && !fs::exists(slot));
    assert(!fs::exists(working) && perform(Action::Restore) == Result::Absent);

    // Files inheriting unrelated permissions, grafted under the private
    // directory, are never decrypted, deleted or replaced by the launcher.
    auto other = dev / L"untrusted.bin";
    std::ofstream(other, std::ios::binary) << "fixture";
    assert(MoveFileExW(other.c_str(), slot.c_str(), MOVEFILE_WRITE_THROUGH));
    assert(perform(Action::Restore) == Result::Unavailable && !fs::exists(working));
    std::ofstream(working, std::ios::binary) << synthetic;
    assert(perform(Action::Save) == Result::Unavailable && perform(Action::Forget) == Result::Unavailable);
    assert(read(slot) == "fixture");
    assert(fs::remove(slot) && fs::remove(slot.parent_path()));
    assert(fs::create_directory(slot.parent_path())); // inherited, untrusted directory
    assert(fs::remove(working) && fs::remove(Receipt(local.wstring())));
    assert(perform(Action::Restore) == Result::Unsupported && !HasReceipt(local.wstring()));
    assert(CanSignOut(perform(Action::Forget), false) && fs::is_directory(slot.parent_path()));
    std::ofstream(slot, std::ios::binary) << "opaque-fixture";
    assert(perform(Action::Restore) == Result::Unavailable && HasReceipt(local.wstring()));
    assert(!CanSignOut(perform(Action::Forget), true) && read(slot) == "opaque-fixture");
    FreeSid(sid);
    std::puts("Console-local sign-in, revocation, reinstall recovery and ACL checks passed");
}
