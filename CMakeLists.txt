# SPDX-FileCopyrightText: 2027 SereneHub123
# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.16)

project(cutefish-camera VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)

find_package(CutefishToolkit REQUIRED)
find_package(Threads REQUIRED)

# The toolbar glyphs, built in: every icons/*.svg by its file name without
# the suffix.
file(GLOB CAMERA_ICONS CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/icons/*.svg)
set(CAMERA_EMBEDDED ${CMAKE_CURRENT_BINARY_DIR}/icons.cpp)
string(REPLACE ";" "|" CAMERA_ICON_LIST "${CAMERA_ICONS}")
add_custom_command(OUTPUT ${CAMERA_EMBEDDED}
    COMMAND ${CMAKE_COMMAND} -DOUTPUT=${CAMERA_EMBEDDED}
            -DFILES=${CAMERA_ICON_LIST} -P ${PROJECT_SOURCE_DIR}/cmake/EmbedIcons.cmake
    DEPENDS ${CAMERA_ICONS} ${PROJECT_SOURCE_DIR}/cmake/EmbedIcons.cmake
    VERBATIM)

# Everything that does not need a window: settings, image conversion, the
# AVI writer, the capture session and the capture library.
add_library(camera-core STATIC
    src/style.cpp
    src/imageops.cpp
    src/aviwriter.cpp
    src/library.cpp
    src/capture.cpp
    src/context.cpp
    src/page.cpp
)
target_include_directories(camera-core PUBLIC src)
target_include_directories(camera-core PRIVATE third_party)
target_link_libraries(camera-core PUBLIC Cutefish::Toolkit Threads::Threads)

# The viewfinder window.
add_library(camera-ui STATIC
    src/widgets.cpp
    src/headerbar.cpp
    src/camera_page.cpp
    src/settings_dialog.cpp
    src/camera_window.cpp
    src/application.cpp
    ${CAMERA_EMBEDDED}
)
target_link_libraries(camera-ui PUBLIC camera-core)

add_executable(cutefish-camera src/main.cpp)
target_compile_definitions(cutefish-camera PRIVATE CUTEFISH_CAMERA_VERSION="${PROJECT_VERSION}")
target_link_libraries(cutefish-camera PRIVATE camera-ui)

install(TARGETS cutefish-camera RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES cutefish-camera.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/cutefish-camera.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
