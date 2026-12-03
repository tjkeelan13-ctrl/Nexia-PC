// Numeric callbacks shared by the cached Steam bridge and launcher. Keep the
// original active stages stable for installed bridges from earlier releases.
#pragma once
namespace ghcachedlogin {
enum class Stage : int {
    Reading = 1, Preparing = 2, Disconnecting = 3, Connecting = 4, Confirming = 5,
    LocalRecord = 6, DisconnectTimeout = 7, ConnectTimeout = 8,
    ConfirmTimeout = 9, AccountMismatch = 10, EngineInit = 11, LocalRecordChanged = 12, StartingEngine = 13
};
}
