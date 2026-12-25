set(TEST tst_SharedLocalStorageSyncTests)
add_executable(${TEST} tst_SharedLocalStorageSyncTests.cpp)
include_directories(${webbrowser-common_SOURCE_DIR})
target_link_libraries(${TEST}
    Qt::Core
    Qt::Gui
    Qt::Network
    Qt::Qml
    Qt::Test
    Qt::WebChannel
    Qt::WebEngineCore
    Qt::WebEngineQuick
    webbrowser-common
)
add_test(${TEST} ${CMAKE_CURRENT_BINARY_DIR}/${TEST})
set_tests_properties(${TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QTWEBENGINE_DISABLE_SANDBOX=1")
