#pragma once

#include <cstdint>

namespace scoof::output {
    // How FileSink opens a file that exists.
    enum class FileMode: std::uint8_t {
        Append,   // keeps what the file holds
        Truncate, // starts it empty
    };
}
