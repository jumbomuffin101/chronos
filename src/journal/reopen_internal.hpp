#pragma once

#include "chronos/journal/posix_storage.hpp"

namespace chronos::journal::posix_storage::detail {
// Caller retains exclusive or shared directory flock throughout the call.
[[nodiscard]] ReopenResult verify_locked(int directory, const std::filesystem::path &path,
                                         const Identity *expected);
} // namespace chronos::journal::posix_storage::detail
