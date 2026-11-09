# With no display: frames drawn by ImGui's null backends. They test libui against ImGui and
# ImPlot themselves, so link them, which libui keeps to itself.
add_test_executable(ui_context_test app/ui_context_test.cpp LIBS ui_test_support imgui::imgui implot::implot)
add_test_executable(ui_layout_test  layout/layout_test.cpp  LIBS ui_test_support imgui::imgui implot::implot)
add_test_executable(ui_frame_pacer_test app/frame_pacer_test.cpp LIBS ui)
add_test_executable(ui_wake_test        app/wake_test.cpp        LIBS ui)

# A real window, which needs a display and OpenGL 3.3: `ctest --preset display` runs it, and
# no other preset does, as CI's machines have neither.
add_test_executable(ui_window_test app/window_test.cpp LIBS ui LABEL display TIMEOUT 60)

add_test_executable(ui_candle_columns_test plot/candle/candle_columns_test.cpp LIBS ui)
add_test_executable(ui_candle_levels_test  plot/candle/candle_levels_test.cpp  LIBS ui)
add_test_executable(ui_candle_chart_test   plot/candle/candle_chart_test.cpp   LIBS ui_test_support imgui::imgui implot::implot)
add_test_executable(ui_candle_limits_test  plot/candle/candle_limits_test.cpp  LIBS ui)
add_test_executable(ui_time_ticks_test     plot/time/time_ticks_test.cpp     LIBS ui)
add_test_executable(ui_time_axis_test      plot/time/time_axis_test.cpp      LIBS ui_test_support imgui::imgui implot::implot)
add_test_executable(ui_text_filter_test    widget/text_filter_test.cpp       LIBS ui)
add_test_executable(ui_widgets_test        widget/widgets_test.cpp           LIBS ui_test_support imgui::imgui implot::implot)
