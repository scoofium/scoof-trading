#include <gtest/gtest.h>

#include <filesystem>
#include <map>
#include <string>

#include "visualizer/options/LayoutFile.h"

namespace {
    using scoof::visualizer::default_layout_file;
    using scoof::visualizer::EnvLookup;

    // An environment of `variables` alone.
    EnvLookup environment(const std::map<std::string, std::string>& variables) {
        return [variables](const char* name) -> const char* {
            const auto found = variables.find(name);
            return found == variables.end() ? nullptr : found->second.c_str();
        };
    }
}

#if defined(_WIN32)
TEST(LayoutFileTest, ItIsInTheUsersApplicationData) {
    EXPECT_EQ(default_layout_file(environment({{"APPDATA", "C:\\Users\\me\\AppData\\Roaming"}})),
              std::filesystem::path("C:\\Users\\me\\AppData\\Roaming") / "scoof" / "visualizer.ini");
    EXPECT_FALSE(default_layout_file(environment({{"HOME", "C:\\Users\\me"}})));
}
#else
TEST(LayoutFileTest, ItIsInTheUsersConfiguration) {
    EXPECT_EQ(default_layout_file(environment({{"XDG_CONFIG_HOME", "/home/me/conf"}, {"HOME", "/home/me"}})), std::filesystem::path("/home/me/conf/scoof/visualizer.ini"));
    // Without XDG_CONFIG_HOME, or with it empty, its default.
    EXPECT_EQ(default_layout_file(environment({{"HOME", "/home/me"}})), std::filesystem::path("/home/me/.config/scoof/visualizer.ini"));
    EXPECT_EQ(default_layout_file(environment({{"XDG_CONFIG_HOME", ""}, {"HOME", "/home/me"}})), std::filesystem::path("/home/me/.config/scoof/visualizer.ini"));
    EXPECT_FALSE(default_layout_file(environment({})));
}
#endif
