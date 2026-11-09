#include <gtest/gtest.h>

#include "ui/app/FramePacer.h"

namespace {
    using scoof::ui::FramePacer;

    // How many frames are drawn before it is idle, none asking for more.
    int frames_until_idle(FramePacer& pacer) {
        int frames = 0;
        while (!pacer.idle() && frames < 100) {
            pacer.drawn(false);
            ++frames;
        }
        return frames;
    }
}

TEST(FramePacerTest, TheFirstFramesAreDrawnThenNoneUntilAChange) {
    FramePacer pacer(3);
    EXPECT_EQ(frames_until_idle(pacer), 3);
    EXPECT_TRUE(pacer.idle());

    pacer.changed();
    EXPECT_EQ(frames_until_idle(pacer), 3);
}

TEST(FramePacerTest, AWaitThatTimesOutDrawsOneFrame) {
    FramePacer pacer(3);
    EXPECT_EQ(frames_until_idle(pacer), 3);

    pacer.timed_out();
    EXPECT_EQ(frames_until_idle(pacer), 1);
    // Not cutting short the settling of a change.
    pacer.changed();
    pacer.timed_out();
    EXPECT_EQ(frames_until_idle(pacer), 3);
}

TEST(FramePacerTest, AFrameAskingForTheNextKeepsThemComing) {
    FramePacer pacer(2);
    EXPECT_EQ(frames_until_idle(pacer), 2);

    pacer.changed();
    for (int frame = 0; frame < 10; ++frame) {
        pacer.drawn(true);
        EXPECT_FALSE(pacer.idle());
    }
    // Once none asks, one more is drawn, that which was asked for.
    EXPECT_EQ(frames_until_idle(pacer), 1);
}

TEST(FramePacerTest, AChangeSettlesInOneFrameAtLeast) {
    FramePacer pacer(0);
    EXPECT_EQ(frames_until_idle(pacer), 1);
    pacer.changed();
    EXPECT_EQ(frames_until_idle(pacer), 1);
}
