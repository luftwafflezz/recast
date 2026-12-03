# Unit tests: pure logic, no ffmpeg needed.
qt_add_executable(tst_units tst_units.cpp)
target_link_libraries(tst_units PRIVATE recastcore Qt6::Test)
add_test(NAME units COMMAND tst_units)

# Interface tests: drive every page like a user and run the jobs with the real
# ffmpeg (skipped if ffmpeg is missing). Headless.
qt_add_executable(tst_ui tst_ui.cpp)
target_link_libraries(tst_ui PRIVATE recastui Qt6::Test)
add_test(NAME ui COMMAND tst_ui)
set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 1800)

# Engine tests against the real ffmpeg: safety promises, failure and cancel
# paths, every preset and every working hardware encoder.
qt_add_executable(tst_engine tst_engine.cpp)
target_link_libraries(tst_engine PRIVATE recastcore Qt6::Test)
add_test(NAME engine COMMAND tst_engine)
set_tests_properties(engine PROPERTIES TIMEOUT 1800)

# Widget tests: each shared widget, the queue panel and the dialogs on their own.
qt_add_executable(tst_widgets tst_widgets.cpp)
target_link_libraries(tst_widgets PRIVATE recastui Qt6::Test)
add_test(NAME widgets COMMAND tst_widgets)
set_tests_properties(widgets PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 1800)
