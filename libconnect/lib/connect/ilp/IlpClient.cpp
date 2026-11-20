#include "connect/ilp/IlpClient.h"

#include <utility>

#include "connect/https/HttpsClient.h"
#include "connect/ilp/details/Sender.h"
#include "connect/io/details/ContextImpl.h"

namespace scoof::ilp {
    namespace {
        // QuestDB's answers are short: an error's JSON, or its settings.
        constexpr std::size_t MAX_ANSWER_SIZE = 1024 * 1024;
    }

    IlpClient::IlpClient(std::shared_ptr<detail::Sender> sender, const IlpVersion version) noexcept:
        _sender(std::move(sender)),
        _version(version) {}

    IlpClient::~IlpClient() = default;
    IlpClient::IlpClient(IlpClient&&) noexcept = default;
    IlpClient& IlpClient::operator=(IlpClient&&) noexcept = default;

    std::expected<IlpClient, std::error_code> IlpClient::create(const io::IOContext& context, IlpEndpoint endpoint, IlpOptions options) {
        auto http = https::HttpsClient::create(context, {.host = std::move(endpoint.host), .port = std::move(endpoint.port)},
                                               {
                                                   .tls = options.tls,
                                                   .connect_timeout = options.connect_timeout,
                                                   .request_timeout = options.request_timeout,
                                                   .max_response_size = MAX_ANSWER_SIZE,
                                                   .user_agent = "scoof",
                                                   .ca_certificates = options.ca_certificates,
                                               });
        if (!http) {
            return std::unexpected(http.error());
        }
        const auto version = options.version;
        auto& impl = io::detail::impl_of(context);
        return IlpClient(std::make_shared<detail::Sender>(impl, std::move(*http), std::move(options)), version);
    }

    IlpBuffer IlpClient::buffer() const {
        return IlpBuffer(_version);
    }

    std::expected<void, std::error_code> IlpClient::send(IlpBuffer buffer) const {
        return _sender->send(std::move(buffer));
    }

    void IlpClient::flush(std::move_only_function<void()> done) const {
        _sender->flush(std::move(done));
    }

    void IlpClient::close() const {
        _sender->close();
    }

    IlpStats IlpClient::stats() const noexcept {
        return _sender->stats();
    }
}
