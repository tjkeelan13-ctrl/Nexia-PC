cmake_minimum_required(VERSION 3.18)
project(nexia_wgl_drawable_probe LANGUAGES C CXX)
if(NOT WIN32)
    message(FATAL_ERROR "The legacy GDI/WGL test must target Windows.")
endif()

include(FetchContent)
FetchContent_Declare(glfw312 URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.1.2
    SOURCE_SUBDIR include
    URL_HASH SHA256=6ac642087682aaf7f8397761a41a99042b2c656498217a1c63ba9706d1eef122)
FetchContent_MakeAvailable(glfw312)

set(glfw_src "${glfw312_SOURCE_DIR}/src")
set(glfw_files context.c init.c input.c monitor.c window.c win32_init.c win32_monitor.c
    win32_time.c win32_tls.c win32_window.c winmm_joystick.c)
list(TRANSFORM glfw_files PREPEND "${glfw_src}/")
function(add_glfw_client target fixture)
    add_executable(${target} ${fixture} probe_glfw.c ${glfw_files})
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_compile_definitions(${target} PRIVATE _GLFW_USE_OPENGL _GLFW_WIN32 _GLFW_WGL UNICODE _UNICODE)
    target_include_directories(${target} PRIVATE "${glfw_src}" "${glfw312_SOURCE_DIR}/include")
    target_link_libraries(${target} PRIVATE gdi32 user32 winmm)
endfunction()

enable_testing()
add_glfw_client(wgl_drawable_probe probe.cpp)
target_link_libraries(wgl_drawable_probe PRIVATE opengl32)
add_test(NAME real_and_unavailable_drawables COMMAND wgl_drawable_probe)

set(NEXIA_MESA_PROVIDER "" CACHE FILEPATH "Windows path to the source-built Nexia OpenGL provider DLL")
add_glfw_client(mesa_glfw_client mesa_glfw.cpp)
target_compile_definitions(mesa_glfw_client PRIVATE NEXIA_MESA_CLIENT)
if(NEXIA_MESA_PROVIDER)
    add_test(NAME glfw_uses_nexia_mesa COMMAND mesa_glfw_client "${NEXIA_MESA_PROVIDER}")
endif()
