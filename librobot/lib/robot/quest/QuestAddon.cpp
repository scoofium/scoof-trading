#include "robot/quest/QuestAddon.h"

#include <memory>
#include <string>
#include <utility>

#include "quest/sink/QuestSink.h"
#include "robot/quest/QuestWriter.h"

namespace scoof::robot {
    namespace {
        // The sink, then the writer, which writes to it, so that the writer goes first.
        //
        // On the node's thread.
        class QuestAddon final: public RobotAddon {
        public:
            QuestAddon(std::unique_ptr<quest::QuestSink> sink, Node& node, const QuestWriterConfig& config):
                _sink(std::move(sink)),
                _writer(std::make_unique<QuestWriter>(node, *_sink, config)) {}

            ~QuestAddon() override {
                _writer->finish();
                _writer.reset();
                _sink->close();
            }

            QuestAddon(const QuestAddon&) = delete;
            QuestAddon& operator=(const QuestAddon&) = delete;

        private:
            std::unique_ptr<quest::QuestSink> _sink;
            std::unique_ptr<QuestWriter> _writer;
        };
    }

    RobotAddonFactory quest_addon(const io::IOContext& context, ilp::IlpEndpoint endpoint, ilp::IlpOptions options, quest::QuestSinkConfig sink, QuestWriterConfig writer) {
        return [&context, endpoint = std::move(endpoint), options = std::move(options), sink = std::move(sink), writer](Node& node, const RobotRun&,
                                                                                                                      output::Reporter& reporter) -> std::unique_ptr<RobotAddon> {
            auto made = quest::QuestSink::create(context, endpoint, options, reporter, sink);
            if (!made) {
                reporter.error("error: no QuestDB client of {}:{}: {}", endpoint.host, endpoint.port, made.error().message());
                return nullptr;
            }
            reporter.info("writing to QuestDB at {}:{}{}", endpoint.host, endpoint.port, sink.table_prefix.empty() ? std::string() : ", tables named " + sink.table_prefix + "...");
            return std::make_unique<QuestAddon>(std::move(*made), node, writer);
        };
    }
}
