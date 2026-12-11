#pragma once
namespace ghconsolelogin {
// Empty, private LocalState marker shared with the packaged Steam provider.
// An approved replacement session removes it after publishing its credential.
inline constexpr wchar_t kQrRequiredFile[] = L"NexiaSteamQr.required";
enum class Result { Done, Absent, Unsupported, Unavailable, QrRequired };
inline bool CanSignOut(Result forgotten, bool recoveryAttempted)
{
    return forgotten == Result::Done || forgotten == Result::Absent ||
           (forgotten == Result::Unsupported && !recoveryAttempted);
}
inline bool NeedsRecoveryAttention(Result probe, bool recoveryAttempted, bool hasWorkingSession)
{
    return !hasWorkingSession && (probe == Result::Unavailable ||
           (probe == Result::Unsupported && recoveryAttempted));
}
}
