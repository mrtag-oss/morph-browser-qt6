cmake_minimum_required(VERSION 3.26)

set(MALIIT_PLUGIN_SOURCES
    maliitplugin.h
    maliitplugin.cpp
    maliitinputcontext.h
    maliitinputcontext.cpp
)

add_library(maliitplatforminputcontextplugin MODULE ${MALIIT_PLUGIN_SOURCES})

get_target_property(_qt6_gui_inc Qt6::Gui INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(_qt6_core_inc Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
set(_qt6_private_incs)
foreach(_dir IN LISTS _qt6_gui_inc)
    if(EXISTS "${_dir}/${Qt6Gui_VERSION}/QtGui")
        list(APPEND _qt6_private_incs "${_dir}/${Qt6Gui_VERSION}" "${_dir}/${Qt6Gui_VERSION}/QtGui")
    endif()
endforeach()
foreach(_dir IN LISTS _qt6_core_inc)
    if(EXISTS "${_dir}/${Qt6Core_VERSION}/QtCore")
        list(APPEND _qt6_private_incs "${_dir}/${Qt6Core_VERSION}" "${_dir}/${Qt6Core_VERSION}/QtCore")
    endif()
endforeach()

target_include_directories(maliitplatforminputcontextplugin PRIVATE
    ${_qt6_private_incs}
)

target_link_libraries(maliitplatforminputcontextplugin PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
)

set_target_properties(maliitplatforminputcontextplugin PROPERTIES
    PREFIX "lib"
    OUTPUT_NAME "maliitplatforminputcontextplugin"
)

install(TARGETS maliitplatforminputcontextplugin
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/qt6/plugins/platforminputcontexts)
