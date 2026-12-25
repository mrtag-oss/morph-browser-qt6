project(morph-tab-host)

find_package(Qt6 COMPONENTS OpenGL REQUIRED)

set(TABHOST morph-tab-host)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../webbrowser
    ${CMAKE_CURRENT_BINARY_DIR}/..
)

set(TABHOST_SRC
    main.cpp
    tabhost-server.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../pdf-fontconfig-fastpath.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../webbrowser/reparenter.cpp
)

add_executable(${TABHOST} ${TABHOST_SRC})
target_link_options(${TABHOST} PRIVATE
    -Wl,--export-dynamic-symbol=FcFontSort
)

target_link_libraries(${TABHOST}
    webbrowser-common
    Qt::Core
    Qt::Gui
    Qt::Network
    Qt::OpenGL
    Qt::Qml
    Qt::Quick
    Qt::Widgets
    Qt::WebEngineCore
    Qt::WebEngineQuick
    ${CMAKE_DL_LIBS}
)

install(TARGETS ${TABHOST}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY qml/ DESTINATION ${CMAKE_INSTALL_DATADIR}/morph-browser/tabhost)

# Copy QML files for tests/running directly from build directory.
add_custom_target(src_app_tabhost-copy_files_to_build_dir ALL
    DEPENDS qml/

    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/qml/
                ${CMAKE_CURRENT_BINARY_DIR}/
)
