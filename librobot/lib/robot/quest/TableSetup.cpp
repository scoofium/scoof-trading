#include "robot/quest/TableSetup.h"

#include <array>
#include <format>
#include <string_view>
#include <utility>

#include "connect/https/HttpsConnection.h"
#include "connect/https/message/HttpsRequest.h"

namespace scoof::robot {
    namespace {
        // As much of an answer as an error tells: QuestDB's are short JSON.
        constexpr std::size_t MAX_TOLD = 300;

        [[nodiscard]]
        bool unreserved(const char c) noexcept {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        }
    }

    std::string url_encoded(const std::string_view text) {
        constexpr std::array<char, 16> HEX{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};
        std::string encoded;
        encoded.reserve(text.size() * 3);
        for (const char c: text) {
            if (unreserved(c)) {
                encoded.push_back(c);
            } else {
                const auto byte = static_cast<unsigned char>(c);
                encoded.push_back('%');
                encoded.push_back(HEX[byte >> 4]);
                encoded.push_back(HEX[byte & 0x0F]);
            }
        }
        return encoded;
    }

    TableSetup::TableSetup(const io::IOContext& context, https::HttpsClient client, std::string authorization, std::vector<std::string> statements,
                           output::Reporter& reporter, const std::chrono::milliseconds retry, std::move_only_function<void()> on_ready):
        _context(context),
        _client(std::move(client)),
        _authorization(std::move(authorization)),
        _statements(std::move(statements)),
        _reporter(reporter),
        _retry(retry),
        _on_ready(std::move(on_ready)) {
        send();
    }

    void TableSetup::send() {
        if (done()) {
            if (auto ready = std::exchange(_on_ready, nullptr)) {
                ready();
            }
            return;
        }
        https::HttpsRequest request{.target = "/exec?query=" + url_encoded(_statements[_next])};
        if (!_authorization.empty()) {
            request.headers.push_back({"Authorization", _authorization});
        }
        // The client is destroyed with the setup, calling nothing back then.
        _client.request(std::move(request), [this](const https::HttpsResult& result, https::HttpsConnection) { on_answer(result); });
    }

    void TableSetup::on_answer(const https::HttpsResult& result) {
        if (result && result->status == 200) {
            ++_next;
            if (done() && _told) {
                _reporter.info("questdb: tables made");
            }
            return send();
        }

        if (!_told) {
            _told = true;
            const auto why = result ? std::format("{} {}", result->status, std::string_view(result->body).substr(0, MAX_TOLD))
                                    : std::format("{} ({})", result.error().error.message(), result.error().cause.message());
            _reporter.error("questdb: the tables could not be made, trying again every {}: {}", _retry, why);
        }
        _timer = _context.after(_retry, [this] { send(); });
    }
}
