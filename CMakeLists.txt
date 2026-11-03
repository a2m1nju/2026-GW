cmake_minimum_required(VERSION 3.20)
project(Nereid LANGUAGES C CXX)
if(NOT WIN32)
    message(FATAL_ERROR "Nereid currently requires Windows (GDI Unicode fonts, GDI+ textures and WinHTTP).")
endif()
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_LIBRARY_TYPE STATIC)
add_subdirectory(third_party/glfw)
add_library(glew STATIC third_party/glew/src/glew.c)
target_include_directories(glew PUBLIC third_party/glew/include)
target_compile_definitions(glew PUBLIC GLEW_STATIC)
target_link_libraries(glew PUBLIC opengl32)
add_executable(SimpleGame
    SimpleGame/Actor.cpp SimpleGame/CallbackActor.cpp SimpleGame/Game.cpp
    SimpleGame/SurvivalWorld.cpp SimpleGame/SurvivalGame.cpp
    SimpleGame/PerformanceProfiler.cpp SimpleGame/Renderer.cpp
    SimpleGame/SceneGraph.cpp SimpleGame/SimpleGame.cpp SimpleGame/stdafx.cpp
    SimpleGame/GlfwRuntime.cpp SimpleGame/PrimitiveMeshes.cpp SimpleGame/BitmapText.cpp)
target_compile_definitions(SimpleGame PRIVATE NOMINMAX UNICODE _UNICODE)
target_link_libraries(SimpleGame PRIVATE glfw glew gdiplus winhttp)
if(MSVC)
    set_source_files_properties(SimpleGame/SurvivalWorld.cpp SimpleGame/SurvivalGame.cpp
        SimpleGame/GlfwRuntime.cpp SimpleGame/PrimitiveMeshes.cpp SimpleGame/BitmapText.cpp
        SimpleGame/Game.cpp PROPERTIES COMPILE_OPTIONS /utf-8)
    target_compile_options(glfw PRIVATE /utf-8)
endif()
option(NEREID_NO_SYMBOLS "Work around an incompatible local MSVC PDB server" OFF)
if(MSVC AND NEREID_NO_SYMBOLS)
    foreach(config DEBUG RELEASE RELWITHDEBINFO)
        string(REGEX REPLACE "/Z[iI7]" "" CMAKE_C_FLAGS_${config} "${CMAKE_C_FLAGS_${config}}")
        string(REGEX REPLACE "/Z[iI7]" "" CMAKE_CXX_FLAGS_${config} "${CMAKE_CXX_FLAGS_${config}}")
        string(REGEX REPLACE "/DEBUG" "" CMAKE_EXE_LINKER_FLAGS_${config} "${CMAKE_EXE_LINKER_FLAGS_${config}}")
    endforeach()
endif()
add_custom_target(runtime_resources ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/SimpleGame/Assets" "$<TARGET_FILE_DIR:SimpleGame>/Assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/SimpleGame/Shaders" "$<TARGET_FILE_DIR:SimpleGame>/Shaders")
add_dependencies(SimpleGame runtime_resources)
set_property(TARGET SimpleGame PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:SimpleGame>")
enable_testing()
add_test(NAME survival COMMAND SimpleGame --smoke-test)
add_test(NAME equipment COMMAND SimpleGame --equipment-ui-test)
