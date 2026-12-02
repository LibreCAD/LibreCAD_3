cmake_minimum_required(VERSION 3.28)
PROJECT (LuaCmdInterface)

set (CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

message("***** Lua command line interface *****")

# Curl
find_package(CURL REQUIRED)
include_directories(${CURL_INCLUDE_DIRS})
link_directories(${CURL_LIBRARY_DIRS})

find_package(glfw3 3.2 REQUIRED)
if(TARGET glfw AND NOT TARGET glfw3::glfw)
    add_library(glfw3::glfw ALIAS glfw)
endif()
if(NOT TARGET glfw3::glfw)
    message(FATAL_ERROR "GLFW provider exports neither glfw nor glfw3::glfw")
endif()
find_package(OpenGL REQUIRED)
find_package(GLEW REQUIRED)

# Eigen 3
find_package(Eigen3 REQUIRED)
if( CMAKE_COMPILER_IS_GNUCXX)
    include_directories( SYSTEM ${EIGEN3_INCLUDE_DIR})
else ()
    include_directories( ${EIGEN3_INCLUDE_DIR})
endif ()

# Boost
# No "system" component: Boost.System has been header-only since Boost 1.69
# and BoostConfig.cmake ships no boost_system component package, so asking
# for it REQUIRED is a hard configure error on a modern Boost -- "Could not
# find a package configuration file provided by boost_system". Everything
# that needs it gets it through the components that depend on it.
find_package(Boost COMPONENTS program_options filesystem log date_time thread log_setup REQUIRED)
FIND_PACKAGE(Threads REQUIRED)
include_directories(${Boost_INCLUDE_DIRS})
link_directories(${Boost_LIBRARY_DIRS})
message(boost_dirs="${Boost_LIBRARY_DIRS}")

#Lua
# Lua 5.3 or newer.  Was EXACT 5.3, which made the build unusable on any
# distribution shipping a newer Lua (Homebrew now defaults to 5.5).
# kaguya supports 5.4+ as of the submodule bump in this commit.
find_package(Lua 5.3 REQUIRED)
include_directories(${LUA_INCLUDE_DIR})
link_directories(${LUA_LIBRARY_DIRS})

set(SEPARATE_BUILD OFF)
if (SEPARATE_BUILD STREQUAL "ON")
    include_directories("${CMAKE_SOURCE_DIR}/../lckernel")
    include_directories("${CMAKE_SOURCE_DIR}/../third_party")
    include_directories("${CMAKE_SOURCE_DIR}/../lcviewernoqt")
    include_directories("${CMAKE_SOURCE_DIR}/../lcadluascript")
    include_directories("${CMAKE_SOURCE_DIR}/../lcadluascript")
    include_directories("${CMAKE_SOURCE_DIR}/../third_party/kaguya/include")
else()
    include_directories("${CMAKE_SOURCE_DIR}/lckernel")
    include_directories("${CMAKE_SOURCE_DIR}/third_party")
    include_directories("${CMAKE_SOURCE_DIR}/lcviewernoqt")
    include_directories("${CMAKE_SOURCE_DIR}/lcadluascript")
    include_directories("${CMAKE_SOURCE_DIR}/lcadluascript")
    include_directories("${CMAKE_SOURCE_DIR}/third_party/kaguya/include")
endif()


set(src
    main.cpp
)
set(hdrs
    curlwrite.h
    lifetime.h
    dispatch.h
    glreadback.h
    tga.h
)

# Unix CLI installed resources are resolved relative to the actual executable.
# Build-tree invocations continue to use the existing source-tree defaults.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    file(RELATIVE_PATH LC_CLI_INSTALL_DATA_RELATIVE
        "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_DATADIR}/librecad/opengl")
    set(LC_CLI_BUILD_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
    set(SHADER_PATH "${CMAKE_SOURCE_DIR}/lcviewernoqt/painters/opengl/resources/shaders/")
    set(FONT_PATH "${CMAKE_SOURCE_DIR}/lcviewernoqt/painters/opengl/resources/fonts/")
    configure_file(resourcepaths.h.in "${CMAKE_CURRENT_BINARY_DIR}/resourcepaths.h" @ONLY)
endif()

add_executable(luacmdinterface ${src} ${hdrs})
target_include_directories(luacmdinterface PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# kaguya's headers use uint8_t without including <cstdint>; see the top-level
# CMakeLists.txt. Applied here rather than project-wide so it cannot reach a C
# compilation, where forcing a C++ header is a hard error.
target_compile_options(luacmdinterface PRIVATE ${LIBDXFRW_KAGUYA_CSTDINT})
target_include_directories(luacmdinterface PRIVATE "${CMAKE_SOURCE_DIR}")
target_link_libraries(luacmdinterface
        ${CMAKE_THREAD_LIBS_INIT}
        ${Boost_LIBRARIES}
        ${CURL_LIBRARIES}
        ${APR_LIBRARIES}
        ${LUA_LIBRARIES}
        lcluascript lckernel lcluascript lcviewernoqt lcviewer_opengl ${Boost_LIBRARIES}
        glfw3::glfw OpenGL::GL GLEW::GLEW

)

# Phase 2 slice 2.1 — link + include the Python facade so `.py` inputs
# dispatch through LCPython. The WITH_PYTHONSCRIPT option lives at the
# root; lcpythonscript propagates LC_WITH_PYTHONSCRIPT through its usage
# requirements. We still need the include dir + link here. Conditional so a
# WITH_PYTHONSCRIPT=OFF build still compiles this target (the #ifdef in
# main.cpp then compiles the Python arm out entirely).
if(WITH_PYTHONSCRIPT)
    target_include_directories(luacmdinterface PRIVATE
        "${CMAKE_SOURCE_DIR}/lcadpythonscript")
    target_link_libraries(luacmdinterface lcpythonscript)
endif()

install(TARGETS luacmdinterface
    ${LC_INSTALL_RUNTIME_DEPENDENCY_SET_ARGS}
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
