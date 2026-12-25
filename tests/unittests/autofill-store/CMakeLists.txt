set(TEST tst_AutofillStoreTests)
add_executable(${TEST} tst_AutofillStoreTests.cpp)
include_directories(
    ${webbrowser-common_SOURCE_DIR}
)
target_link_libraries(${TEST}
    Qt::Core
    Qt::DBus
    Qt::Gui
    Qt::Test
    webbrowser-common
)
add_test(${TEST} ${CMAKE_CURRENT_BINARY_DIR}/${TEST})
set_tests_properties(${TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal;MORPH_AUTOFILL_DISABLE_KEYRING=1")
