project(morph-content-plugin)

set(CONTENT_IMPORTS_DIR "${QT_INSTALL_QML}/Morph/Content")
set(PLUGIN morph-content-plugin)

set(PLUGIN_SRC
    contenthandler.cpp
    contenthub.cpp
    contenthubplugin.cpp
    contenticonprovider.cpp
    contentitem.cpp
    contentpeer.cpp
    contentpeermodel.cpp
    contentscope.cpp
    contentstore.cpp
    contenttransfer.cpp
    contenttype.cpp
    peerregistry.cpp
)

set(QML_FILES
    ContentPeerPicker.qml
    ContentTransferHint.qml
    ResponsiveGridView.qml
    qmldir
)

add_library(${PLUGIN} MODULE ${PLUGIN_SRC})
target_link_libraries(${PLUGIN}
    Qt::Core
    Qt::Gui
    Qt::Qml
    Qt::Quick
    Qt::Svg
    Qt::Widgets
)

install(TARGETS ${PLUGIN} DESTINATION ${CONTENT_IMPORTS_DIR})
install(FILES ${QML_FILES} DESTINATION ${CONTENT_IMPORTS_DIR})

if(NOT ${CMAKE_CURRENT_BINARY_DIR} STREQUAL ${CMAKE_CURRENT_SOURCE_DIR})
    add_custom_target(morph_content-copy_files_to_build_dir
        DEPENDS ${QML_FILES}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/ContentPeerPicker.qml
            ${CMAKE_CURRENT_BINARY_DIR}/ContentPeerPicker.qml
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/ContentTransferHint.qml
            ${CMAKE_CURRENT_BINARY_DIR}/ContentTransferHint.qml
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/ResponsiveGridView.qml
            ${CMAKE_CURRENT_BINARY_DIR}/ResponsiveGridView.qml
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/qmldir
            ${CMAKE_CURRENT_BINARY_DIR}/qmldir
    )
    add_dependencies(${PLUGIN} morph_content-copy_files_to_build_dir)
endif()
