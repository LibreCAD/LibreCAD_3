cmake_minimum_required(VERSION 3.28)
project(LCAGENTD)

message("***** LibreCAD lcagentd *****")

if(NOT WITH_PYTHONSCRIPT)
    return()
endif()

# Kernel headers include Eigen; sibling targets fetch this the same way.
find_package(Eigen3 REQUIRED)
if(CMAKE_COMPILER_IS_GNUCXX)
    include_directories(SYSTEM ${EIGEN3_INCLUDE_DIR})
else()
    include_directories(${EIGEN3_INCLUDE_DIR})
endif()

find_package(Boost REQUIRED COMPONENTS log)
include_directories(${Boost_INCLUDE_DIRS})

include_directories("${CMAKE_SOURCE_DIR}/lckernel")
include_directories("${CMAKE_SOURCE_DIR}/lcadpythonscript")
include_directories("${CMAKE_SOURCE_DIR}")

add_executable(lcagentd main.cpp)
target_compile_features(lcagentd PRIVATE cxx_std_17)
target_link_libraries(lcagentd lckernel lcscripting lcpythonscript pybind11::embed ${Boost_LIBRARIES})
if(WITH_PERSISTENCE)
    target_link_libraries(lcagentd persistence)
endif()
add_dependencies(lcagentd lcagent_build_tree)

install(TARGETS lcagentd
    ${LC_INSTALL_RUNTIME_DEPENDENCY_SET_ARGS}
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
