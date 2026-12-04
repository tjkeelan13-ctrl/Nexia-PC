cmake_minimum_required(VERSION 3.21)
project(nexia_gl_routing LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Configure for x64 Windows")
endif()
enable_testing()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Never use Windows' real opengl32.dll basename in this loader experiment.
# Each directory represents a different candidate for the same guest import.
function(api_copy target folder source)
    add_library(${target} SHARED ${source})
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME nx_route_api PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${folder}/$<0:>"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${folder}/$<0:>")
endfunction()
api_copy(probe probe backend.cpp)
target_compile_definitions(probe PRIVATE NX_PROBE_ONLY)
api_copy(other other backend.cpp)
api_copy(front front front.cpp)

add_library(nx_route_backend SHARED backend.cpp)
set_target_properties(nx_route_backend PROPERTIES PREFIX "")
foreach(client IN ITEMS nx_route_first nx_route_next)
    add_library(${client} SHARED client.cpp)
    target_link_libraries(${client} PRIVATE probe)
    set_target_properties(${client} PROPERTIES PREFIX "")
endforeach()
add_executable(route_check check.cpp)
add_dependencies(route_check front other nx_route_backend nx_route_first nx_route_next)
foreach(mode IN ITEMS collision sessions)
    add_test(NAME ${mode} COMMAND route_check ${mode}
        "$<TARGET_FILE_DIR:probe>" "$<TARGET_FILE_DIR:other>" "$<TARGET_FILE_DIR:front>")
endforeach()

# A normally linked executable resolves its own imports before main. Run it
# beside the sole front door, as an application package would.
add_executable(title_check title.cpp)
target_link_libraries(title_check PRIVATE front)
set_target_properties(title_check PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/front/$<0:>")
add_test(NAME executable_imports COMMAND title_check "$<TARGET_FILE:nx_route_backend>")
