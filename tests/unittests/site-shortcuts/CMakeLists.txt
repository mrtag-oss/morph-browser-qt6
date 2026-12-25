set(TEST tst_SiteShortcutsTests)
add_executable(${TEST} tst_SiteShortcutsTests.cpp)
include_directories(
    ${webbrowser-common_SOURCE_DIR}
    ${webbrowser-app_SOURCE_DIR}
)
target_link_libraries(${TEST}
    Qt::Core
    Qt::Gui
    Qt::Test
    webbrowser-common
    morph-browser-models
)
add_test(${TEST} ${CMAKE_CURRENT_BINARY_DIR}/${TEST})
set_tests_properties(${TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal;MORPH_SHORTCUT_NO_NETWORK=1")
