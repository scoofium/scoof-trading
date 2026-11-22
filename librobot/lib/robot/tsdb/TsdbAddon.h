#pragma once

#include <memory>

#include "connect/ilp/IlpEndpoint.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/io/IOContext.h"
#include "robot/setup/RobotAddon.h"
#include "robot/tsdb/TsdbWriterConfig.h"
#include "tsdb/backend/TsdbBackend.h"
#include "tsdb/sink/TsdbSinkConfig.h"

namespace scoof::robot {
    // The addon that writes the robot's market data, orders and positions to the time-series
    // database at `endpoint`, of `backend`'s kind, which the program chooses, as TsdbWriter says,
    // through a TsdbSink at home on `context`, the node's loop, which makes the tables first and
    // sends from a thread of its own. On stopping, it
    // writes the positions once more and waits a little for what is still to go.
    //
    // `context` must outlive the addons made. A client that cannot be made, as of TLS that
    // cannot be set up, makes none, and the robot does not run; a server that is not there is
    // tried until it is.
    [[nodiscard]]
    RobotAddonFactory tsdb_addon(const io::IOContext& context, std::shared_ptr<const tsdb::TsdbBackend> backend, ilp::IlpEndpoint endpoint,
                                 ilp::IlpOptions options = {}, tsdb::TsdbSinkConfig sink = {}, TsdbWriterConfig writer = {});
}
