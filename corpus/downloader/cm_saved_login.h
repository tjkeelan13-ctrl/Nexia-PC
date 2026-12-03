#pragma once
#include <cstdint>

namespace ghdl {

// Only a credential rejection warrants replacing the saved sign-in. A missing
// CM response, maintenance or rate limit can be retried with the same account.
constexpr bool saved_login_needs_qr(std::int32_t result)
{
    return result == 5 || result == 26 || result == 27;  // InvalidPassword, Revoked, Expired
}

} // namespace ghdl
