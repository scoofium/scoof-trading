# With no display: frames drawn by ImGui's null backends.
add_test_executable(ui_context_test app/ui_context_test.cpp LIBS ui_test_support)
add_test_executable(ui_layout_test  layout/layout_test.cpp  LIBS ui_test_support)

# A real window, which needs a display and OpenGL 3.3: `ctest --preset display` runs it, and
# no other preset does, as CI's machines have neither.
add_test_executable(ui_window_test app/window_test.cpp LIBS ui LABEL display TIMEOUT 60)
