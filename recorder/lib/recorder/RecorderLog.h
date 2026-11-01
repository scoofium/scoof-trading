#pragma once

#include <functional>
#include <string_view>

namespace scoof::recorder {
    // Where the recording says what it does, on the loop's thread: the program decides where
    // that goes, a test keeps it. Either may be empty, for lines no one reads.
    struct RecorderLog final {
        std::function<void(std::string_view line)> info{};
        std::function<void(std::string_view line)> error{};
    };
}
