add_test_executable(visualizer_options_test     options/visualizer_options_test.cpp LIBS visualizer)
add_test_executable(visualizer_layout_file_test options/layout_file_test.cpp        LIBS visualizer)
add_test_executable(visualizer_bar_candles_test bars/bar_candles_test.cpp           LIBS visualizer)
add_test_executable(visualizer_background_load_test load/background_load_test.cpp   LIBS visualizer TIMEOUT 60)
# Frames of the viewer drawn with no display.
add_test_executable(visualizer_viewer_test view/viewer_test.cpp LIBS visualizer ui_test_support TIMEOUT 60)
