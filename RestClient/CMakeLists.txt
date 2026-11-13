FILE(GLOB SOURCES CONFIGURE_DEPENDS
    "*.h"
    "*.cpp")

add_library(RestClient)
target_sources(RestClient PRIVATE ${SOURCES})
target_precompile_headers(RestClient PRIVATE "stdafx.h")
target_include_directories(RestClient PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# OpenGW: no request leaves the machine (Execute and ExecuteAsync fail before WinHTTP).
target_compile_definitions(RestClient PRIVATE OPENGW_OFFLINE)
target_link_libraries(RestClient PUBLIC
    winhttp
    Core)
