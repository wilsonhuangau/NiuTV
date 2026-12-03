cmake_minimum_required(VERSION 3.10)

set(BOREALIS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/library/borealis)
set(BOREALIS_LIBRARY ${BOREALIS_DIR}/library)

include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)

option(USE_SHARED_LIB "Whether to use shared libs provided by system" OFF)
cmake_dependent_option(USE_SYSTEM_FMT "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TINYXML2 "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TWEENY "" OFF "NOT USE_SHARED_LIB" ON)

if (APPLE AND PLATFORM_DESKTOP)
    # Homebrew libmpv is single-arch; build for the host only.
    set(CMAKE_OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif ()

include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(NiuTV)
set(VERSION_MAJOR "0")
set(VERSION_MINOR "2")
set(VERSION_ALTER "0")
set(VERSION_BUILD "0")
set(PACKAGE_NAME "com.nxzoo.niutv")
set(PROJECT_AUTHOR "NX Zoo")
set(PROJECT_TITLE "牛影")
set(PROJECT_TITLEID "0x05a7d10000000001")
set(VITA_TITLEID "NXZO00003")  # PS Vita: 4 letters + 5 digits (VidFox 1, Comicat 2, NiuTV 3)
set(PROJECT_ICON ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon/niutv.jpg)
set(PROJECT_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)

# borealis' CMake expects to be added from its own root.
add_subdirectory(${BOREALIS_LIBRARY} borealis)

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED mpv)
if (PLATFORM_PSV)
    include(psv/nxzoo_psv.cmake)
    set(CURL_STATIC_LDFLAGS ${NXZOO_PSV_CURL_LIBS})
else ()
    pkg_check_modules(CURL REQUIRED libcurl)
endif ()
pkg_check_modules(WEBP REQUIRED libwebp)

file(GLOB_RECURSE MAIN_SRC CONFIGURE_DEPENDS src/*.cpp)
if (PLATFORM_SWITCH)
    list(APPEND MAIN_SRC ${BOREALIS_LIBRARY}/lib/platforms/switch/switch_wrapper.c)
endif ()

program_target(${PROJECT_NAME} "${MAIN_SRC}")
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
# Version shown in the UI; version.cpp is touched on every build so its build time is fresh.
target_compile_definitions(${PROJECT_NAME} PRIVATE FN_VERSION="${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}")
add_custom_target(fn_build_stamp COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_SOURCE_DIR}/src/app/version.cpp)
add_dependencies(${PROJECT_NAME} fn_build_stamp)
target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${BOREALIS_LIBRARY}/include/borealis/extern  # nlohmann/json.hpp, glad
        ${MPV_INCLUDE_DIRS} ${CURL_INCLUDE_DIRS} ${WEBP_INCLUDE_DIRS})

if (PLATFORM_PSV)
    nxzoo_psv_strip_pthread(MPV_STATIC_LDFLAGS WEBP_STATIC_LDFLAGS)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${MPV_STATIC_LDFLAGS} ${CURL_STATIC_LDFLAGS} ${WEBP_STATIC_LDFLAGS}
            ${NXZOO_PSV_SYSTEM_LIBS})
elseif (PLATFORM_SWITCH)
    # Static link: use the full dependency lists from pkg-config --static.
    # library/ffmpeg-switch is ffmpeg with https/crypto protocols (devkitPro portlibs has neither); see README.
    # The toolchain puts -L portlibs first, so swap -lav*/-lsw* for full paths to our copies.
    set(FFMPEG_SWITCH_LIB ${CMAKE_CURRENT_SOURCE_DIR}/library/ffmpeg-switch/lib)
    if (EXISTS ${FFMPEG_SWITCH_LIB}/libavformat.a)
        set(_mpv_flags "")
        foreach (flag ${MPV_STATIC_LDFLAGS})
            if (flag MATCHES "^-l(avformat|avcodec|avfilter|avutil|swscale|swresample)$")
                list(APPEND _mpv_flags ${FFMPEG_SWITCH_LIB}/lib${CMAKE_MATCH_1}.a)
            else ()
                list(APPEND _mpv_flags ${flag})
            endif ()
        endforeach ()
        set(MPV_STATIC_LDFLAGS ${_mpv_flags})
    else ()
        message(WARNING "library/ffmpeg-switch missing (see README): https video will not play")
    endif ()
    target_link_libraries(${PROJECT_NAME} PRIVATE ${MPV_STATIC_LDFLAGS} ${CURL_STATIC_LDFLAGS} ${WEBP_STATIC_LDFLAGS})
else ()
    target_link_directories(${PROJECT_NAME} PRIVATE ${MPV_LIBRARY_DIRS} ${CURL_LIBRARY_DIRS} ${WEBP_LIBRARY_DIRS})
    target_link_libraries(${PROJECT_NAME} PRIVATE ${MPV_LIBRARIES} ${CURL_LIBRARIES} ${WEBP_LIBRARIES})
endif ()
target_include_directories(${PROJECT_NAME} PRIVATE ${APP_PLATFORM_INCLUDE})
target_compile_options(${PROJECT_NAME} PRIVATE -ffunction-sections -fdata-sections ${APP_PLATFORM_OPTION})
target_link_libraries(${PROJECT_NAME} PRIVATE borealis ${APP_PLATFORM_LIB} ${CMAKE_THREAD_LIBS_INIT})
if (PLATFORM_SWITCH)
    # src/app/heap_pool.cpp: large aligned (GPU) blocks come from their own pool.
    target_link_options(${PROJECT_NAME} PRIVATE
            -Wl,--wrap=memalign -Wl,--wrap=aligned_alloc -Wl,--wrap=free -Wl,--wrap=realloc)
endif ()

if (PLATFORM_DESKTOP)
    add_custom_target(${PROJECT_NAME}.data
            COMMAND "${CMAKE_COMMAND}" -E copy_directory ${PROJECT_RESOURCES} ${CMAKE_CURRENT_BINARY_DIR}/resources
            # The desktop build uses the Switch system fonts that borealis ships (not kept in this repo).
            COMMAND "${CMAKE_COMMAND}" -E copy_directory ${BOREALIS_DIR}/resources/font ${CMAKE_CURRENT_BINARY_DIR}/resources/font)
    add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}.data)
elseif (PLATFORM_SWITCH)
    add_custom_target(${PROJECT_NAME}.nro DEPENDS ${PROJECT_NAME}
            COMMAND ${NX_NACPTOOL_EXE} --create "${PROJECT_TITLE}" "${PROJECT_AUTHOR}"
                "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}" ${PROJECT_NAME}.nacp --titleid=${PROJECT_TITLEID}
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_RESOURCES} ${CMAKE_BINARY_DIR}/resources
            # The Switch has these two as system shared fonts; font/font.ttf (Noto Sans SC) stays.
            COMMAND ${CMAKE_COMMAND} -E remove -f ${CMAKE_BINARY_DIR}/resources/font/switch_font.ttf
                ${CMAKE_BINARY_DIR}/resources/font/switch_icons.ttf
            COMMAND ${NX_ELF2NRO_EXE} ${PROJECT_NAME}.elf ${PROJECT_NAME}.nro --icon=${PROJECT_ICON}
                --nacp=${PROJECT_NAME}.nacp --romfsdir=${CMAKE_BINARY_DIR}/resources
            ALL)
elseif (PLATFORM_PSV)
    nxzoo_psv_package(${PROJECT_NAME})
endif ()
