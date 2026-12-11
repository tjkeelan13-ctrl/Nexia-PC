#pragma once
#include <cstdint>

namespace ghdl {

// Only a credential rejection warrants replacing the saved sign-in. A missing
// CM response, maintenance or rate limit can be retried with the same account.
constexpr bool saved_login_needs_qr(std::int32_t result)
{
    switch (result) {
    case 5:   // InvalidPassword
    case 26:  // Revoked
    case 27:  // Expired
    case 77:  // RequirePasswordReEntry
    case 126: // CachedCredentialInvalid
        return true;
    default:
        return false;
    }
}

} // namespace ghdl
