#pragma once

#include <cerrno>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <share.h>
#endif

namespace scoof::output::details {
    // Opens `path` with fopen's `mode` ("rb", "ab", ...), taking the path in the OS's own form:
    // on Windows UTF-16, which a narrow fopen would squeeze into the code page. The file stays
    // open to other readers and writers, as fopen leaves it on POSIX: a replay may be read while
    // it is still being written.
    [[nodiscard]]
    inline std::expected<std::FILE*, std::error_code> open_file(const std::filesystem::path& path, const std::string& mode) {
#ifdef _WIN32
        const std::wstring wide_mode(mode.begin(), mode.end());
        std::FILE* file = _wfsopen(path.c_str(), wide_mode.c_str(), _SH_DENYNO);
#else
        std::FILE* file = std::fopen(path.c_str(), mode.c_str());
#endif
        if (file == nullptr) {
            return std::unexpected(std::error_code(errno, std::generic_category()));
        }
        return file;
    }
}
