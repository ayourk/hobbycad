// =====================================================================
//  src/libhobbycad/working_dir.cpp — the process's working directory
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include <hobbycad/working_dir.h>

#if defined(_WIN32)
#include <filesystem>
#include <system_error>
#else
#include <cerrno>
#include <unistd.h>
#include <vector>
#endif

namespace hobbycad {

std::string currentDirectory()
{
#if defined(_WIN32)
    std::error_code ec;
    const std::string dir = std::filesystem::current_path(ec).string();
    return ec ? std::string() : dir;
#else
    // getcwd() reports ERANGE when the buffer is too small, so start at a
    // common PATH_MAX and double; never trust pathconf() for the size.
    for (std::size_t size = 1024; size <= (1u << 20); size *= 2) {
        std::vector<char> buf(size);
        if (::getcwd(buf.data(), buf.size()))
            return std::string(buf.data());
        if (errno != ERANGE)
            return {};
    }
    return {};
#endif
}

}  // namespace hobbycad
