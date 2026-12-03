#pragma once
namespace ghconsolelogin {
enum class Result { Done, Absent, Unsupported, Unavailable };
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
