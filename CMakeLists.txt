cmake_minimum_required(VERSION 3.21)
project(bb10mt-gui VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(BB10MTGUI_FUSION "Always use Qt's Fusion style (for the self-contained AppImage)" OFF)
set(BB10MT_BINARY "" CACHE FILEPATH "bb10mt executable to bundle next to the GUI")

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Network)

# bbinstaller's .bar manifests are deflated: use the system zlib, else the copy Qt itself is built with
find_package(ZLIB QUIET)
if(ZLIB_FOUND)
    set(BB_ZLIB ZLIB::ZLIB)
else()
    find_package(Qt6 REQUIRED COMPONENTS ZlibPrivate)
    set(BB_ZLIB Qt6::ZlibPrivate)
endif()

set(BBINSTALLER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/bbinstaller/src)
add_library(bbcore STATIC ${BBINSTALLER_SRC}/bb.cpp ${BBINSTALLER_SRC}/bb.h)
target_include_directories(bbcore PUBLIC ${BBINSTALLER_SRC})
target_link_libraries(bbcore PUBLIC Qt6::Network PRIVATE ${BB_ZLIB})
if(NOT ZLIB_FOUND)
    target_compile_definitions(bbcore PRIVATE BB_QT_ZLIB)
endif()

add_library(patchfile STATIC src/patchfile.cpp src/patchfile.h)
target_include_directories(patchfile PUBLIC src)
target_link_libraries(patchfile PUBLIC Qt6::Core)

qt_add_executable(bb10mt-gui WIN32 MACOSX_BUNDLE
    src/main.cpp
    src/hubwindow.cpp
    src/hubwindow.h
    src/patcheditor.cpp
    src/patcheditor.h
    src/runner.cpp
    src/runner.h
    ${BBINSTALLER_SRC}/mainwindow.cpp
    ${BBINSTALLER_SRC}/mainwindow.h
)
target_compile_definitions(bb10mt-gui PRIVATE BB10MTGUI_VERSION="${PROJECT_VERSION}")
target_link_libraries(bb10mt-gui PRIVATE bbcore patchfile Qt6::Widgets)
if(BB10MTGUI_FUSION)
    target_compile_definitions(bb10mt-gui PRIVATE BB10MTGUI_FUSION)
endif()
set_target_properties(bb10mt-gui PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.bb10mtgui
    MACOSX_BUNDLE_ICON_FILE bb10mt-gui.icns
    MACOSX_BUNDLE_BUNDLE_NAME "BB10MT GUI"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
)

# Warnings for our own sources only, not bbinstaller's
if(MSVC)
    set(OWN_WARNINGS /W4)
else()
    set(OWN_WARNINGS -Wall -Wextra)
endif()
target_compile_options(patchfile PRIVATE ${OWN_WARNINGS})
set_source_files_properties(src/main.cpp src/hubwindow.cpp src/patcheditor.cpp src/runner.cpp
    PROPERTIES COMPILE_OPTIONS "${OWN_WARNINGS}")

if(APPLE AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10mt-gui.icns)
    set_source_files_properties(packaging/bb10mt-gui.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(bb10mt-gui PRIVATE packaging/bb10mt-gui.icns)
elseif(WIN32 AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10mt-gui.rc)
    target_sources(bb10mt-gui PRIVATE packaging/bb10mt-gui.rc)
endif()

if(BB10MT_BINARY)
    add_custom_command(TARGET bb10mt-gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy ${BB10MT_BINARY}
                $<TARGET_FILE_DIR:bb10mt-gui>/bb10mt${CMAKE_EXECUTABLE_SUFFIX})
    if(NOT APPLE)
        install(PROGRAMS ${BB10MT_BINARY} DESTINATION bin RENAME bb10mt${CMAKE_EXECUTABLE_SUFFIX})
    endif()
endif()

install(TARGETS bb10mt-gui BUNDLE DESTINATION . RUNTIME DESTINATION bin)
if(UNIX AND NOT APPLE)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10mt-gui.desktop)
        install(FILES packaging/bb10mt-gui.desktop DESTINATION share/applications)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10mt-gui.png)
        install(FILES packaging/bb10mt-gui.png DESTINATION share/icons/hicolor/256x256/apps)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(tst_patchfile tests/tst_patchfile.cpp)
    target_compile_options(tst_patchfile PRIVATE ${OWN_WARNINGS})
    target_link_libraries(tst_patchfile PRIVATE patchfile Qt6::Test)
    add_test(NAME tst_patchfile COMMAND tst_patchfile)
endif()
