#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <system_error>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpEndpoint.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/ilp/IlpStats.h"
#include "connect/io/IOContext.h"
#include "connect/io/details/SessionHandle.h"

namespace scoof::ilp {
    namespace detail {
        class Sender;
    }

    // Writes lines of InfluxDB Line Protocol over HTTP, to IlpOptions::write_target (QuestDB's
    // /write by default), never making whoever sends wait: what a program records must not slow
    // its trading.
    //
    // The client runs on the IOContext it was made on, which it may share with other clients,
    // though a program that trades gives it a context and a thread of its own, so that neither
    // the batches' bytes nor the server's answers take the trading loop's time. send(), flush(),
    // close() and stats() may be called from any thread; on_failure is called on the loop's.
    //
    // Destroying the client drops what waits, calling nothing back. Destroy it on the context's
    // thread, or while no thread runs the context.
    //
    // Buffers go in the order sent, a request at a time: those that wait while one is on its
    // way go together in the next, up to IlpOptions::max_request_bytes, so that the more there
    // is to send, the fewer requests carry it. Before the first, the client asks the server
    // which protocol versions it takes (IlpOptions::settings_target, unless that is empty), and
    // loses every batch if it does not take the client's.
    //
    // A batch the server could not be reached for, or failed with as it does when busy, is sent
    // again until IlpOptions::retry_timeout; one it refused, or still failed with, is lost,
    // counted, and told to on_failure. A request carrying lines of one table is all taken or
    // none; one of several tables may be taken in part, as QuestDB, for one, commits a table at
    // a time.
    class IlpClient final {
    public:
        ~IlpClient();

        IlpClient(const IlpClient&) = delete;
        IlpClient& operator=(const IlpClient&) = delete;
        IlpClient(IlpClient&&) noexcept;
        IlpClient& operator=(IlpClient&&) noexcept;

        // Sets up TLS if asked for, loading the CA store on the calling thread. Connects on the
        // first batch.
        //
        // Returns an https::errc when TLS cannot be set up, as HttpsClient::create() does.
        [[nodiscard]]
        static std::expected<IlpClient, std::error_code> create(const io::IOContext& context, IlpEndpoint endpoint, IlpOptions options = {});

        // An empty buffer of the client's protocol version.
        [[nodiscard]]
        IlpBuffer buffer() const;

        // Takes `buffer`'s whole lines to send, leaving out a line begun and not ended. Refuses
        // it with errc::queue_full while IlpOptions::max_pending_bytes wait to be sent or
        // answered, counting its lines as dropped; with errc::wrong_version if it is not of the
        // client's version; with errc::closed after close(). An empty buffer is taken, and
        // nothing sent.
        [[nodiscard]]
        std::expected<void, std::error_code> send(IlpBuffer buffer) const;

        // Calls `done` on the loop's thread once every buffer sent before has been taken by
        // the server, lost or dropped: what a program waits for before it closes.
        void flush(std::move_only_function<void()> done) const;

        // Drops what waits, counting it, aborts the batch on its way, calls the flushes waiting,
        // and takes no more, for good.
        void close() const;

        [[nodiscard]]
        IlpStats stats() const noexcept;

    private:
        explicit IlpClient(std::shared_ptr<detail::Sender> sender, IlpVersion version) noexcept;

        io::detail::SessionHandle<detail::Sender> _sender;
        IlpVersion _version;
    };
}
