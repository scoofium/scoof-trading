#include <gtest/gtest.h>

#include "ui/app/Wake.h"

TEST(WakeTest, WithNoWindowOpenItDoesNothing) {
    // No GLFW to post to: what a wake would be told, as GLFW's own error, is not reached.
    scoof::ui::wake();
    scoof::ui::wake();
    SUCCEED();
}
