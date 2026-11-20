#include "robot/quest/QuestAddon.h"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "connect/https/HttpsClient.h"
#include "connect/ilp/IlpAuthorization.h"
#include "connect/ilp/IlpClient.h"
#include "robot/quest/IlpFailures.h"
#include "robot/quest/QuestWriter.h"
#include "robot/quest/TableSetup.h"

namespace scoof::robot {
    namespace {
        // How long stopping waits for the lines still to go: the robot is stopping either way.
        constexpr auto FINAL_FLUSH_WAIT = std::chrono::seconds(3);

        // The loop the client sends on, and the thread that runs it: the first member made and
        // the last destroyed, so that the loop outlives the client, and stops before it goes.
        class SendingLoop final {
        public:
            SendingLoop():
                _thread([this] { _context.run(); }) {}

            ~SendingLoop() {
                _context.stop();
            }

            SendingLoop(const SendingLoop&) = delete;
            SendingLoop& operator=(const SendingLoop&) = delete;

            [[nodiscard]]
            const io::IOContext& context() const noexcept {
                return _context;
            }

            // Stops the loop and waits for its thread, so that what runs on it may be destroyed.
            void stop() {
                _context.stop();
                if (_thread.joinable()) {
                    _thread.join();
                }
            }

        private:
            io::IOContext _context;
            std::jthread _thread; // after the context, which it runs
        };

        // The addon: the members in the order they must go, the writer first, the loop last.
        //
        // On the node's thread, but the client's and its loop's.
        class QuestAddon final: public RobotAddon {
        public:
            QuestAddon(std::unique_ptr<SendingLoop> loop, std::unique_ptr<IlpFailures> failures, ilp::IlpClient client, https::HttpsClient exec,
                       std::string authorization, Node& node, const io::IOContext& context, output::Reporter& reporter, QuestWriterConfig config):
                _loop(std::move(loop)),
                _failures(std::move(failures)),
                _client(std::move(client)),
                _writer(std::make_unique<QuestWriter>(node, *_client, *_failures, reporter, config)),
                _setup(std::make_unique<TableSetup>(context, std::move(exec), std::move(authorization), _writer->create_tables(), reporter, config.setup_retry,
                                                    [this] { _writer->tables_ready(); })) {}

            ~QuestAddon() override {
                _setup.reset();
                _writer->finish();
                _writer.reset();
                // What the writer handed on goes, unless QuestDB keeps it waiting too long.
                std::mutex mutex;
                std::condition_variable flushed;
                bool done = false;
                _client->flush([&] {
                    const std::scoped_lock lock(mutex);
                    done = true;
                    flushed.notify_one();
                });
                {
                    std::unique_lock lock(mutex);
                    static_cast<void>(flushed.wait_for(lock, FINAL_FLUSH_WAIT, [&] { return done; })); // given up on after the wait
                }
                _client->close();
                _loop->stop();
                _client.reset(); // with no thread running its loop
            }

            QuestAddon(const QuestAddon&) = delete;
            QuestAddon& operator=(const QuestAddon&) = delete;

        private:
            std::unique_ptr<SendingLoop> _loop;
            std::unique_ptr<IlpFailures> _failures;
            std::optional<ilp::IlpClient> _client;
            std::unique_ptr<QuestWriter> _writer;
            std::unique_ptr<TableSetup> _setup;
        };
    }

    RobotAddonFactory quest_addon(const io::IOContext& context, ilp::IlpEndpoint endpoint, ilp::IlpOptions options, QuestWriterConfig config) {
        return [&context, endpoint = std::move(endpoint), options = std::move(options), config = std::move(config)](Node& node, const RobotRun&,
                                                                                                                    output::Reporter& reporter) -> std::unique_ptr<RobotAddon> {
            auto loop = std::make_unique<SendingLoop>();
            auto failures = std::make_unique<IlpFailures>();
            ilp::IlpOptions sending = options;
            sending.on_failure = [failures = failures.get()](const ilp::IlpFailure& failure) { failures->add(failure); };
            auto client = ilp::IlpClient::create(loop->context(), endpoint, std::move(sending));
            if (!client) {
                reporter.error("error: no QuestDB client of {}:{}: {}", endpoint.host, endpoint.port, client.error().message());
                return nullptr;
            }
            auto exec = https::HttpsClient::create(context, {.host = endpoint.host, .port = endpoint.port},
                                                   {.tls = options.tls, .connect_timeout = options.connect_timeout, .request_timeout = options.request_timeout,
                                                    .ca_certificates = options.ca_certificates});
            if (!exec) {
                reporter.error("error: no QuestDB client of {}:{}: {}", endpoint.host, endpoint.port, exec.error().message());
                return nullptr;
            }
            reporter.info("writing to QuestDB at {}:{}{}", endpoint.host, endpoint.port,
                          config.table_prefix.empty() ? std::string() : ", tables named " + config.table_prefix + "...");
            return std::make_unique<QuestAddon>(std::move(loop), std::move(failures), std::move(*client), std::move(*exec), ilp::ilp_authorization(options), node,
                                                context, reporter, config);
        };
    }
}
