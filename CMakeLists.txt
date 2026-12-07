cmake_minimum_required(VERSION 3.22...3.28)

project(rsmb-obs VERSION 1.0.1 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Locate libobs (set CMAKE_PREFIX_PATH to your obs-studio build/SDK directory if not in default paths)
find_package(libobs REQUIRED)

add_library(${PROJECT_NAME} MODULE
    src/plugin-main.c
    src/rsmb-filter.c
    src/rsmb-filter.h
)

target_link_libraries(${PROJECT_NAME} PRIVATE OBS::libobs)

# OBS plugins must not have a "lib" prefix on Unix-like platforms
set_target_properties(${PROJECT_NAME} PROPERTIES
    PREFIX ""
    FOLDER "plugins"
)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W4
        /WX-
        /MP
        /utf-8
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _CRT_SECURE_NO_WARNINGS
        UNICODE
        _UNICODE
    )
else()
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    if(MINGW)
        target_link_options(${PROJECT_NAME} PRIVATE
            -Wl,--export-all-symbols
        )
    endif()
endif()

# Copy data/ alongside the compiled binary for convenient local testing
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/data"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/data"
    COMMENT "Copying plugin data/effects and locale files to build output"
)

# Install rules compatible with OBS Studio plugin package layout
if(WIN32)
    install(TARGETS ${PROJECT_NAME}
        RUNTIME DESTINATION "obs-plugins/64bit"
        LIBRARY DESTINATION "obs-plugins/64bit"
    )
    if(MSVC)
        install(FILES $<TARGET_PDB_FILE:${PROJECT_NAME}>
            DESTINATION "obs-plugins/64bit"
            OPTIONAL
        )
    endif()
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/data/"
        DESTINATION "data/obs-plugins/${PROJECT_NAME}"
    )
else()
    include(GNUInstallDirs)
    install(TARGETS ${PROJECT_NAME}
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/obs-plugins"
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/data/"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/obs/obs-plugins/${PROJECT_NAME}"
    )
endif()
