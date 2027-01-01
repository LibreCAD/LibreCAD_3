cmake_minimum_required(VERSION 3.28)

message("***** LibreCAD Python agent package *****")

if(WITH_PYTHONSCRIPT)
    # Mirror the package into the build output so executables resolve it
    # relative to their own directory. Isolated interpreters ignore PYTHONPATH.
    add_custom_target(lcagent_build_tree ALL
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${CMAKE_SOURCE_DIR}/lcagent"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/lcagent"
        COMMENT "Copying lcagent into the build runtime directory"
        VERBATIM)

    install(DIRECTORY "${CMAKE_SOURCE_DIR}/lcagent"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/librecad"
            PATTERN "CMakeLists.txt" EXCLUDE
            PATTERN "__pycache__" EXCLUDE)
endif()
