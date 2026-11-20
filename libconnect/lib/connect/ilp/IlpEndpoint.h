#pragma once

#include <string>

namespace scoof::ilp {
    // The QuestDB server an IlpClient writes to, at its HTTP port.
    struct IlpEndpoint final {
        std::string host = "localhost";
        std::string port = "9000";
    };
}
