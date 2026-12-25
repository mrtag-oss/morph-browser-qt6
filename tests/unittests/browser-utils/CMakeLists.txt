set(TEST tst_BrowserUtilsTests)
add_executable(${TEST} tst_BrowserUtilsTests.cpp)
include_directories(${webbrowser-common_SOURCE_DIR})
target_link_libraries(${TEST}
    Qt::Core
    Qt::Gui
    Qt::Test
    webbrowser-common
)
add_test(${TEST} ${CMAKE_CURRENT_BINARY_DIR}/${TEST})
set_tests_properties(${TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
