#include "robot/tsdb/TsdbAddon.h"

#include <memory>
#include <string>
#include <utility>

#include "robot/tsdb/TsdbWriter.h"
#include "tsdb/sink/TsdbSink.h"

namespace scoof::robot {
    namespace {
        // The sink, then the writer, which writes to it, so that the writer goes first.
        //
        // On the node's thread.
        class TsdbAddon final: public RobotAddon {
        public:
            TsdbAddon(std::unique_ptr<tsdb::TsdbSink> sink, Node& node, const TsdbWriterConfig& config):
                _sink(std::move(sink)),
                _writer(std::make_unique<TsdbWriter>(node, *_sink, config)) {}

            ~TsdbAddon() override {
                _writer->finish();
                _writer.reset();
                _sink->close();
            }

            TsdbAddon(const TsdbAddon&) = delete;
            TsdbAddon& operator=(const TsdbAddon&) = delete;

        private:
            std::unique_ptr<tsdb::TsdbSink> _sink;
            std::unique_ptr<TsdbWriter> _writer;
        };
    }

    RobotAddonFactory tsdb_addon(const io::IOContext& context, std::shared_ptr<const tsdb::TsdbBackend> backend, ilp::IlpEndpoint endpoint, ilp::IlpOptions options,
                                 tsdb::TsdbSinkConfig sink, TsdbWriterConfig writer) {
        return [&context, backend = std::move(backend), endpoint = std::move(endpoint), options = std::move(options), sink = std::move(sink),
                writer](Node& node, const RobotRun&, output::Reporter& reporter) -> std::unique_ptr<RobotAddon> {
            auto made = tsdb::TsdbSink::create(context, *backend, endpoint, options, reporter, sink);
            if (!made) {
                reporter.error("error: no tsdb client of {}:{}: {}", endpoint.host, endpoint.port, made.error().message());
                return nullptr;
            }
            reporter.info("writing to the tsdb at {}:{}{}", endpoint.host, endpoint.port, sink.table_prefix.empty() ? std::string() : ", tables named " + sink.table_prefix + "...");
            return std::make_unique<TsdbAddon>(std::move(*made), node, writer);
        };
    }
}
