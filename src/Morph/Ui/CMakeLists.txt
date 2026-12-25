project(morph-ui-plugin)

set(MORPH_UI_IMPORTS_DIR "${QT_INSTALL_QML}/Morph/Ui")

set(PLUGIN morph-ui-plugin)

set(PLUGIN_SRC
    morph-ui-plugin.cpp
    morph-ui-plugin.h
    morph-ui-icons.h
)

add_library(${PLUGIN} MODULE ${PLUGIN_SRC})
target_link_libraries(${PLUGIN}
    Qt::Core
    Qt::Gui
    Qt::Qml
    Qt::Quick
    Qt::QuickControls2
    Qt::Svg
)

install(TARGETS ${PLUGIN} DESTINATION ${MORPH_UI_IMPORTS_DIR})
install(DIRECTORY qml/ DESTINATION ${MORPH_UI_IMPORTS_DIR})

if(NOT ${CMAKE_CURRENT_BINARY_DIR} STREQUAL ${CMAKE_CURRENT_SOURCE_DIR})
  add_custom_target(morph_ui-copy_files_to_build_dir
    DEPENDS qml/

    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/qml/
                ${CMAKE_CURRENT_BINARY_DIR}/
  )
  add_dependencies(${PLUGIN} morph_ui-copy_files_to_build_dir)
endif()
