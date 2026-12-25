set(TEST tst_SearchEngineTests)
set(SOURCES
    ${webbrowser-app_SOURCE_DIR}/searchengine.cpp
    tst_SearchEngineTests.cpp
)
add_executable(${TEST} ${SOURCES})
include_directories(${webbrowser-app_SOURCE_DIR})
target_link_libraries(${TEST}
    Qt::Core
    Qt::Network
    Qt::Test
    morph-sync-utils
)
add_test(${TEST} ${CMAKE_CURRENT_BINARY_DIR}/${TEST})
