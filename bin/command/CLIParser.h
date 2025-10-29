#pragma once

#include <boost/program_options/variables_map.hpp>
#include "Command.h"

class CLIParser final {
public:
    static std::optional<std::unique_ptr<Command>> parse(int argc, char** argv);

private:
    static std::optional<std::unique_ptr<Command>> parse_download_data(core::Credentials&& conf, const boost::program_options::variables_map& vm);
    static std::optional<std::unique_ptr<Command>> parse_backtest_opts(core::Credentials&& conf, const boost::program_options::variables_map& vm);
};
