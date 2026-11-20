#pragma once

#include <cstddef>

namespace scoof::ilp {
    // What an IlpClient has done since it was made, counted as it goes.
    struct IlpStats final {
        // Lines the server took, their bytes, and the requests that carried them.
        std::size_t rows_sent{0};
        std::size_t bytes_sent{0};
        std::size_t requests_sent{0};
        // Lines send() did not take, as too much was waiting, or left waiting at close().
        std::size_t rows_dropped{0};
        // Lines the server did not take, after any retries: each batch told to on_failure.
        std::size_t rows_failed{0};
        // Requests sent again, after a failure that might not happen again.
        std::size_t retries{0};
    };
}
