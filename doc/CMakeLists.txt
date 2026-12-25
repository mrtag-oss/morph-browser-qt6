project(morph-web-doc)

find_package(Qt6Tools CONFIG REQUIRED)
find_package(Qt6 COMPONENTS ToolsTools CONFIG REQUIRED)
get_target_property(QDOC_BIN Qt6::qdoc LOCATION)
if (NOT QDOC_BIN)
    message(WARNING "qdoc not found, documentation cannot be built")
else()
    add_custom_target(doc ALL
                      COMMAND ${QDOC_BIN}
                      -outputdir ${CMAKE_CURRENT_BINARY_DIR}/html
                    ${CMAKE_CURRENT_SOURCE_DIR}/morph-web.qdocconf)
    install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/html
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/morph-web)
endif()
