add_test_executable(visualizer_options_test     visualizer_options_test.cpp LIBS visualizer)
add_test_executable(visualizer_bar_candles_test bar_candles_test.cpp        LIBS visualizer)
add_test_executable(visualizer_layout_file_test layout_file_test.cpp        LIBS visualizer)
# Frames of the viewer drawn with no display.
add_test_executable(visualizer_viewer_test viewer_test.cpp LIBS visualizer ui_test_support TIMEOUT 60)
