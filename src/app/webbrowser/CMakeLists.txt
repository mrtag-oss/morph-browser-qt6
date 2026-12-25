project(webbrowser-app)

include_directories(
    ${CMAKE_BINARY_DIR}
    ${webbrowser-common_SOURCE_DIR}
    ${webbrowser-common_BINARY_DIR}
)

set(WEBBROWSER_APP_MODELS_SRC
    bookmarks-model.cpp
    bookmarks-folder-model.cpp
    bookmarks-folderlist-model.cpp
    history-domain-model.cpp
    history-domainlist-model.cpp
    history-lastvisitdatelist-model.cpp
    history-model.cpp
    limit-proxy-model.cpp
    site-shortcuts-model.cpp
    tabs-model.cpp
    text-search-filter-model.cpp
)

set(WEBBROWSER_APP_MODELS morph-browser-models)

set(ASSETS
    assets/private-browsing-exit.svg
    assets/stock_website.png
    assets/toolbar-dropshadow.png
    assets/tab-artwork.png
    assets/bottom_edge_hint@27.png
    assets/broken_lock@27.png
    assets/tab-error@27.png
    assets/tab-shadow-narrow@27.png
    assets/readability-readerable.js
    assets/readability.js
)

add_library(${WEBBROWSER_APP_MODELS} STATIC ${WEBBROWSER_APP_MODELS_SRC})
target_include_directories(${WEBBROWSER_APP_MODELS} PRIVATE
    ${LIBPSL_INCLUDE_DIRS}
    ${webbrowser-common_SOURCE_DIR}
)
target_link_libraries(${WEBBROWSER_APP_MODELS}
    Qt::Core
    Qt::Sql
    morph-sync-utils
    ${LIBPSL_LDFLAGS}
    ${LIBPSL_LIBRARIES}
)

set(WEBBROWSER_APP_SRC
    reparenter.cpp
    searchengine.cpp
    morph-browser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../pdf-fontconfig-fastpath.cpp
)

set(WEBBROWSER_APP morph-browser)

add_executable(${WEBBROWSER_APP} ${WEBBROWSER_APP_SRC})
target_link_options(${WEBBROWSER_APP} PRIVATE
    -Wl,--export-dynamic-symbol=setenv
    -Wl,--export-dynamic-symbol=unsetenv
    -Wl,--export-dynamic-symbol=putenv
    -Wl,--export-dynamic-symbol=FcFontSort
)
target_link_libraries(${WEBBROWSER_APP}
    Qt::Concurrent
    Qt::Core
    Qt::Qml
    Qt::Quick
    Qt::WebEngineQuick
    ${COMMONLIB}
    ${WEBBROWSER_APP_MODELS}
    ${CMAKE_DL_LIBS}
)

install(TARGETS ${WEBBROWSER_APP}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(DIRECTORY qml/ DESTINATION ${CMAKE_INSTALL_DATADIR}/morph-browser/webbrowser)

install(FILES ${ASSETS}
        DESTINATION ${CMAKE_INSTALL_DATADIR}/morph-browser/webbrowser/assets)

install(DIRECTORY searchengines
        DESTINATION ${CMAKE_INSTALL_DATADIR}/morph-browser/webbrowser
        FILES_MATCHING PATTERN *.xml)

configure_file(${DESKTOP_FILE}.in.in ${DESKTOP_FILE}.in @ONLY)
add_custom_target(${DESKTOP_FILE} ALL
    COMMENT "Merging translations into ${DESKTOP_FILE}"
    COMMAND ${GETTEXT_MSGFMT_EXECUTABLE}
            --desktop --template=${CMAKE_CURRENT_BINARY_DIR}/${DESKTOP_FILE}.in
            -o ${DESKTOP_FILE}
            -d ${CMAKE_SOURCE_DIR}/po
)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${DESKTOP_FILE}
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

set(WIDEVINE_TOOL_AVAILABLE FALSE)
set(WIDEVINE_ARCH "")
if(TARGET_ARCH MATCHES "x86_64|amd64")
    set(WIDEVINE_TOOL_AVAILABLE TRUE)
    set(WIDEVINE_ARCH "x86_64")
elseif(TARGET_ARCH MATCHES "aarch64|arm64")
    set(WIDEVINE_TOOL_AVAILABLE TRUE)
    set(WIDEVINE_ARCH "aarch64")
endif()

# Copy QML files for tests; mimic file structure once installed.
add_custom_target(src_app_webbrowser-copy_files_to_build_dir ALL
    DEPENDS qml/

    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/qml/
                ${CMAKE_CURRENT_BINARY_DIR}/

    COMMAND ${CMAKE_COMMAND} -E make_directory
                ${CMAKE_CURRENT_BINARY_DIR}/assets/

    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/assets/
                ${CMAKE_CURRENT_BINARY_DIR}/assets/

    COMMAND ${CMAKE_COMMAND} -E make_directory
                ${CMAKE_CURRENT_BINARY_DIR}/scripts/

    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/
                ${CMAKE_CURRENT_BINARY_DIR}/scripts/
)

if(WIDEVINE_TOOL_AVAILABLE)
    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/scripts/widevine_tool.sh.in
        ${CMAKE_CURRENT_BINARY_DIR}/widevine_tool.sh.in
        @ONLY
    )
    file(GENERATE
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/scripts/widevine_tool.sh
        INPUT ${CMAKE_CURRENT_BINARY_DIR}/widevine_tool.sh.in
    )

    set(WIDEVINE_TOOL_DEST ${CMAKE_INSTALL_DATADIR}/morph-browser/webbrowser/scripts)

    install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/scripts/widevine_tool.sh
            DESTINATION "${WIDEVINE_TOOL_DEST}")

    # The python script needed only for ARM64 lib.
    if(TARGET_ARCH MATCHES "aarch64|arm64")
        install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/scripts/widevine_fixup.py
                DESTINATION "${WIDEVINE_TOOL_DEST}")
    endif()
endif()
