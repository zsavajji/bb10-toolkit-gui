cmake_minimum_required(VERSION 3.21)
project(bb10-toolkit VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(BB10TOOLKIT_FUSION "Always use Qt's Fusion style (for the self-contained AppImage)" OFF)
set(BUNDLE_TOOLS "" CACHE STRING "More executables to bundle next to the GUI (;-separated), e.g. bb-link, bb-tunnel, or another bb10mt")

find_package(Qt6 6.10 REQUIRED COMPONENTS Widgets Network)

# .bar manifests are deflated: use the system zlib, else the copy Qt itself is built with
find_package(ZLIB QUIET)
if(ZLIB_FOUND)
    set(BB_ZLIB ZLIB::ZLIB)
else()
    find_package(Qt6 REQUIRED COMPONENTS ZlibPrivate)
    set(BB_ZLIB Qt6::ZlibPrivate)
endif()

# The phone's install protocol (QtCore and QtNetwork only, so its test links it without Widgets)
add_library(bbcore STATIC src/bb.cpp src/bb.h)
target_include_directories(bbcore PUBLIC src)
target_link_libraries(bbcore PUBLIC Qt6::Network PRIVATE ${BB_ZLIB})
if(NOT ZLIB_FOUND)
    target_compile_definitions(bbcore PRIVATE BB_QT_ZLIB)
endif()

# QtCore only, so the tests can link it without Widgets
add_library(hubcore STATIC
    src/fusedaemon.cpp
    src/fusedaemon.h
    src/patchfile.cpp
    src/patchfile.h
    src/runner.cpp
    src/runner.h
)
target_include_directories(hubcore PUBLIC src)
target_link_libraries(hubcore PUBLIC Qt6::Core)

qt_add_executable(bb10-toolkit WIN32 MACOSX_BUNDLE
    src/main.cpp
    src/blendtab.cpp
    src/blendtab.h
    src/devicepanel.h
    src/hubwindow.cpp
    src/hubwindow.h
    src/installtab.cpp
    src/installtab.h
    src/patcheditor.cpp
    src/patcheditor.h
)
target_compile_definitions(bb10-toolkit PRIVATE BB10TOOLKIT_VERSION="${PROJECT_VERSION}")
# The device panel's phone pictures
set(DEVICE_PICTURES classic.png leap.png p9982.png p9983.png passport.png passport-se.png q10.png q5.png z3.png z10.png z30.png)
list(TRANSFORM DEVICE_PICTURES PREPEND resources/devices/)
qt_add_resources(bb10-toolkit devices PREFIX /devices BASE resources/devices FILES ${DEVICE_PICTURES})
target_link_libraries(bb10-toolkit PRIVATE bbcore hubcore Qt6::Widgets)
if(APPLE)
    # The translucent sidebar
    enable_language(OBJCXX)
    target_sources(bb10-toolkit PRIVATE src/macwindow.mm src/macwindow.h)
    target_link_libraries(bb10-toolkit PRIVATE "-framework AppKit")
endif()
if(BB10TOOLKIT_FUSION)
    target_compile_definitions(bb10-toolkit PRIVATE BB10TOOLKIT_FUSION)
endif()
set_target_properties(bb10-toolkit PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.bb10toolkit
    MACOSX_BUNDLE_ICON_FILE bb10-toolkit.icns
    MACOSX_BUNDLE_BUNDLE_NAME "BB10 Toolkit"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
)

# Warnings
if(MSVC)
    set(OWN_WARNINGS /W4)
else()
    set(OWN_WARNINGS -Wall -Wextra)
endif()
target_compile_options(hubcore PRIVATE ${OWN_WARNINGS})
target_compile_options(bbcore PRIVATE ${OWN_WARNINGS})
set_source_files_properties(src/main.cpp src/blendtab.cpp src/hubwindow.cpp src/installtab.cpp src/patcheditor.cpp src/macwindow.mm
    PROPERTIES COMPILE_OPTIONS "${OWN_WARNINGS}")

if(APPLE AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10-toolkit.icns)
    set_source_files_properties(packaging/bb10-toolkit.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(bb10-toolkit PRIVATE packaging/bb10-toolkit.icns)
elseif(WIN32 AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10-toolkit.rc)
    target_sources(bb10-toolkit PRIVATE packaging/bb10-toolkit.rc)
endif()

# bb-fuse's LaunchDaemon scripts for the Blend tab's tunnel service (macOS only)
set(TUNNEL_SCRIPTS third_party/bb-fuse/scripts/install-tunneld.sh third_party/bb-fuse/scripts/uninstall-tunneld.sh)
if(APPLE AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/bb-fuse/scripts/install-tunneld.sh)
    set_source_files_properties(${TUNNEL_SCRIPTS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(bb10-toolkit PRIVATE ${TUNNEL_SCRIPTS})
endif()

# bb10mt comes prebuilt, and isn't in the repo: configuring downloads its archive from BB10MT_URL, pinned by
# hash, or takes -DFETCHCONTENT_SOURCE_DIR_BB10MT=<unpacked folder>. The build takes the one for its
# platform, with the data files it reads from its own folder. A platform without one gets none rather than
# the wrong one. A bb10mt in BUNDLE_TOOLS replaces it.
set(BB10MT_URL "$ENV{BB10MT_URL}" CACHE STRING "Where to download the prebuilt bb10mt archive")
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
FetchContent_Declare(bb10mt
    URL "${BB10MT_URL}"
    DOWNLOAD_NAME bb10mt.tar.gz # whatever the link looks like
    URL_HASH SHA256=775ac63eb19efbfba38e1714325162ca1c3c11014359a48d5c3abe51a88d7a36
)
set(BB10MT_ARCH "${CMAKE_OSX_ARCHITECTURES}")
if(NOT BB10MT_ARCH)
    set(BB10MT_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(BB10MT_BIN "")
if(APPLE AND BB10MT_ARCH STREQUAL "arm64")
    set(BB10MT_BIN mac-arm64/bb10mt)
    set(LZO_BUILD osx-arm64/lzo-2.10-h74c22ad_1003)
    set(LZO_HASH 95d5f16bfa62ff50980a5e0329920bb2b5ec66d0e0d6c87954603713c3519ece)
elseif(APPLE AND BB10MT_ARCH STREQUAL "x86_64")
    set(BB10MT_BIN mac-x64/bb10mt)
    set(LZO_BUILD osx-64/lzo-2.10-had63097_1003)
    set(LZO_HASH 211f4a5bb4e3a6a3dde9b71e52b658d235a02c3e536c159503fa4c77873c384c)
elseif(WIN32) # x64, which Windows on ARM runs too
    set(BB10MT_BIN win-x64/bb10mt.exe)
    set(LZO_BUILD win-64/lzo-2.10-h6a83c73_1003)
    set(LZO_HASH e26c855c4b5d797ba5a9e96a6392d58676981660849b99fdb939aee3164e8323)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND BB10MT_ARCH STREQUAL "x86_64")
    set(BB10MT_BIN linux-x86_64/bb10mt)
    set(LZO_BUILD linux-64/lzo-2.10-hebe6cf0_1003)
    set(LZO_HASH a0a1400198e5302d8367f2ed53437ee3cc41dbc463cb481921ce765578780b7a)
endif()
set(BUNDLED_TOOLS ${BUNDLE_TOOLS})
set(BUNDLED_DATA "")
if(BB10MT_BIN AND (BB10MT_URL OR FETCHCONTENT_SOURCE_DIR_BB10MT))
    FetchContent_MakeAvailable(bb10mt) # a failed download stops here: no package without bb10mt
    set(BB10MT_DIR ${bb10mt_SOURCE_DIR})
    list(PREPEND BUNDLED_TOOLS ${BB10MT_DIR}/${BB10MT_BIN})
    set(BUNDLED_DATA ${BB10MT_DIR}/bb10mt.ini ${BB10MT_DIR}/loaders.dat ${BB10MT_DIR}/loaders.ini)

    # libusb, which bb10mt loads when it starts: next to it, under the name it asks for (Runner points
    # the loader at that folder; Windows looks there by itself). -DLIBUSB=<file> picks one: it has to
    # match bb10mt's architecture.
    if(WIN32)
        set(LIBUSB_NAME libusb-1.0.dll)
        find_file(LIBUSB ${LIBUSB_NAME})
    else()
        set(LIBUSB_NAME libusb-1.0${CMAKE_SHARED_LIBRARY_SUFFIX})
        find_library(LIBUSB usb-1.0)
    endif()
    if(LIBUSB AND NOT LIBUSB MATCHES "\\.a$")
        file(REAL_PATH "${LIBUSB}" LIBUSB_FILE) # the file itself, not the libusb-1.0.so -> .so.0 links
        set(BUNDLE_LIBUSB COMMAND ${CMAKE_COMMAND} -E copy ${LIBUSB_FILE} $<TARGET_FILE_DIR:bb10-toolkit>/${LIBUSB_NAME})
    else()
        message(WARNING "No libusb 1.0 shared library found (-DLIBUSB=<file>): bb10mt will need the system's")
    endif()

    # LZO, the same way: bb10mt won't start without it. conda-forge's build (a zip around a .tar.zst), since
    # Homebrew's only runs on the macOS it was made for and there is no official Windows one
    FetchContent_Declare(lzo
        URL https://conda.anaconda.org/conda-forge/${LZO_BUILD}.conda
        URL_HASH SHA256=${LZO_HASH}
        DOWNLOAD_NAME lzo.zip
    )
    FetchContent_MakeAvailable(lzo)
    get_filename_component(LZO_PKG ${LZO_BUILD} NAME)
    set(LZO_DIR ${CMAKE_CURRENT_BINARY_DIR}/lzo)
    file(ARCHIVE_EXTRACT INPUT ${lzo_SOURCE_DIR}/pkg-${LZO_PKG}.tar.zst DESTINATION ${LZO_DIR})
    if(WIN32)
        set(LZO_NAME lzo2.dll)
        set(LZO_FILE ${LZO_DIR}/Library/bin/${LZO_NAME})
    else()
        set(LZO_NAME liblzo2${CMAKE_SHARED_LIBRARY_SUFFIX})
        file(REAL_PATH ${LZO_DIR}/lib/${LZO_NAME} LZO_FILE)
    endif()
    set(BUNDLE_LZO COMMAND ${CMAKE_COMMAND} -E copy ${LZO_FILE} $<TARGET_FILE_DIR:bb10-toolkit>/${LZO_NAME})
else()
    message(WARNING "No BB10MT_URL, or no prebuilt bb10mt for ${CMAKE_SYSTEM_NAME} ${BB10MT_ARCH}: building without it")
endif()

if(BUNDLED_TOOLS)
    add_custom_command(TARGET bb10-toolkit POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy ${BUNDLED_TOOLS} ${BUNDLED_DATA} $<TARGET_FILE_DIR:bb10-toolkit>/
        ${BUNDLE_LIBUSB}
        ${BUNDLE_LZO}
        VERBATIM)
    if(NOT APPLE)
        install(PROGRAMS ${BUNDLED_TOOLS} DESTINATION bin)
        if(BUNDLED_DATA)
            install(FILES ${BUNDLED_DATA} DESTINATION bin)
        endif()
        if(LIBUSB_FILE)
            install(FILES ${LIBUSB_FILE} DESTINATION bin RENAME ${LIBUSB_NAME})
        endif()
        if(LZO_FILE)
            install(FILES ${LZO_FILE} DESTINATION bin RENAME ${LZO_NAME})
        endif()
    endif()
endif()

install(TARGETS bb10-toolkit BUNDLE DESTINATION . RUNTIME DESTINATION bin)
if(UNIX AND NOT APPLE)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10-toolkit.desktop)
        install(FILES packaging/bb10-toolkit.desktop DESTINATION share/applications)
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/bb10-toolkit.png)
        install(FILES packaging/bb10-toolkit.png DESTINATION share/icons/hicolor/256x256/apps)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(tst_patchfile tests/tst_patchfile.cpp)
    target_compile_options(tst_patchfile PRIVATE ${OWN_WARNINGS})
    target_link_libraries(tst_patchfile PRIVATE hubcore Qt6::Test)
    add_test(NAME tst_patchfile COMMAND tst_patchfile)

    # The password prompt, against a shell script
    if(UNIX)
        qt_add_executable(tst_runner tests/tst_runner.cpp)
        target_compile_options(tst_runner PRIVATE ${OWN_WARNINGS})
        target_link_libraries(tst_runner PRIVATE hubcore Qt6::Test)
        add_test(NAME tst_runner COMMAND tst_runner)
    endif()

    qt_add_executable(tst_fusedaemon tests/tst_fusedaemon.cpp)
    target_compile_options(tst_fusedaemon PRIVATE ${OWN_WARNINGS})
    target_compile_definitions(tst_fusedaemon PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    target_link_libraries(tst_fusedaemon PRIVATE hubcore Qt6::Test)
    add_test(NAME tst_fusedaemon COMMAND tst_fusedaemon)

    # The Patches page against the real widget; offscreen, so it opens no window
    qt_add_executable(tst_patcheditor tests/tst_patcheditor.cpp src/patcheditor.cpp src/patcheditor.h)
    target_compile_options(tst_patcheditor PRIVATE ${OWN_WARNINGS})
    target_link_libraries(tst_patcheditor PRIVATE hubcore Qt6::Widgets Qt6::Test)
    add_test(NAME tst_patcheditor COMMAND tst_patcheditor)
    set_tests_properties(tst_patcheditor PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

    # The install protocol: password hash, .bar manifests
    qt_add_executable(tst_bb tests/tst_bb.cpp)
    target_compile_options(tst_bb PRIVATE ${OWN_WARNINGS})
    target_link_libraries(tst_bb PRIVATE bbcore Qt6::Test)
    add_test(NAME tst_bb COMMAND tst_bb)

    # The device panel's model table against the pictures in the resources
    qt_add_executable(tst_devicepanel tests/tst_devicepanel.cpp src/devicepanel.h)
    qt_add_resources(tst_devicepanel devices_test PREFIX /devices BASE resources/devices FILES ${DEVICE_PICTURES})
    target_compile_options(tst_devicepanel PRIVATE ${OWN_WARNINGS})
    target_link_libraries(tst_devicepanel PRIVATE bbcore Qt6::Widgets Qt6::Test)
    add_test(NAME tst_devicepanel COMMAND tst_devicepanel)
    set_tests_properties(tst_devicepanel PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endif()
