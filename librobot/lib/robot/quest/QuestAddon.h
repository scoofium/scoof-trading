#pragma once

#include "connect/ilp/IlpEndpoint.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/io/IOContext.h"
#include "robot/quest/QuestWriterConfig.h"
#include "robot/setup/RobotAddon.h"

namespace scoof::robot {
    // The addon that writes the robot's market data, orders and positions to the QuestDB at
    // `endpoint`, as QuestWriter says: it makes the tables first, through /exec, over a client on
    // `context`, the node's loop; then sends the lines through an IlpClient on a loop and a
    // thread of its own, so that the trading loop never waits for them. On stopping, it writes
    // the positions once more and waits a little for what is still to go.
    //
    // `context` must outlive the addons made. A client that cannot be made, as of TLS that
    // cannot be set up, makes none, and the robot does not run; a server that is not there is
    // tried until it is.
    [[nodiscard]]
    RobotAddonFactory quest_addon(const io::IOContext& context, ilp::IlpEndpoint endpoint, ilp::IlpOptions options = {}, QuestWriterConfig config = {});
}
