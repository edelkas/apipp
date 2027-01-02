cmake_minimum_required(VERSION 3.21)
project(apipp VERSION 0.24.0 LANGUAGES CXX)

# API++: a third-party API server for N++. One executable, `apipp`.
#
# Windows: the libraries come from vcpkg (vcpkg.json), static with the
# static CRT, so the executable stands alone (build.ps1). Linux: the
# system's OpenSSL 3, zlib, libmysqlclient, toml++, nlohmann-json and libcurl
# runtime.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(MSVC)
    # The static CRT, as the x64-windows-static(-release) triplets build with.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

find_package(OpenSSL 3 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

# toml++ (header-only): vcpkg's or the system's, else fetched (v3.4.0).
find_package(tomlplusplus CONFIG QUIET)
if(TARGET tomlplusplus::tomlplusplus)
    set(APIPP_TOML tomlplusplus::tomlplusplus)
else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(TOMLPP QUIET IMPORTED_TARGET tomlplusplus)
    endif()
    if(TOMLPP_FOUND)
        set(APIPP_TOML PkgConfig::TOMLPP)
    else()
        include(FetchContent)
        FetchContent_Declare(tomlplusplus
            URL https://github.com/marzer/tomlplusplus/archive/v3.4.0.tar.gz
            # (the archive vcpkg's port checks, with its hash)
            URL_HASH SHA512=c227fc8147c9459b29ad24002aaf6ab2c42fac22ea04c1c52b283a0172581ccd4527b33c1931e0ef0d1db6b6a53f9e9882c6d4231c7f3494cf070d0220741aa5)
        FetchContent_MakeAvailable(tomlplusplus)
        set(APIPP_TOML tomlplusplus::tomlplusplus)
    endif()
endif()

# nlohmann-json (header-only): vcpkg's or the system's, else fetched (v3.12.0).
find_package(nlohmann_json 3 CONFIG QUIET)
if(NOT TARGET nlohmann_json::nlohmann_json)
    include(FetchContent)
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/archive/v3.12.0.tar.gz
        URL_HASH SHA512=6cc1e86261f8fac21cc17a33da3b6b3c3cd5c116755651642af3c9e99bb3538fd42c1bd50397a77c8fb6821bc62d90e6b91bcdde77a78f58f2416c62fc53b97d)
    set(JSON_BuildTests OFF CACHE INTERNAL "")
    FetchContent_MakeAvailable(nlohmann_json)
endif()

# cpp-httplib (header-only), the web server, with HTTPS (OpenSSL) and gzip
# (zlib): vcpkg's, else fetched (v0.53.1, the archive and hash vcpkg's port
# checks).
find_package(httplib CONFIG QUIET)
if(NOT TARGET httplib::httplib)
    include(FetchContent)
    FetchContent_Declare(httplib
        URL https://github.com/yhirose/cpp-httplib/archive/v0.53.1.tar.gz
        URL_HASH SHA512=821f47cdbb5597aaf96663150a1aadd9b6c04ede6d5407e459b5de66b32cda56eef3e8352334ec3e4f9b753ffa538ec1bd6950b7227b2836a9fa15ccff824e94)
    set(HTTPLIB_REQUIRE_OPENSSL ON CACHE INTERNAL "")
    set(HTTPLIB_REQUIRE_ZLIB ON CACHE INTERNAL "")
    set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE INTERNAL "")
    set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE INTERNAL "")
    set(HTTPLIB_COMPILE OFF CACHE INTERNAL "")
    set(HTTPLIB_TEST OFF CACHE INTERNAL "")
    set(HTTPLIB_INSTALL OFF CACHE INTERNAL "")
    FetchContent_MakeAvailable(httplib)
endif()

# The MySQL client library: vcpkg's libmysql, else the system's.
find_package(unofficial-libmysql CONFIG QUIET)
if(TARGET unofficial::libmysql::libmysql)
    set(APIPP_MYSQL unofficial::libmysql::libmysql)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(MYSQLCLIENT REQUIRED IMPORTED_TARGET mysqlclient)
    set(APIPP_MYSQL PkgConfig::MYSQLCLIENT)
endif()

# libcurl, which the game's request code calls (with the game's own curl
# headers, npp/third_party/curl/include). Windows: vcpkg's static library
# (Schannel). Linux: the system's runtime, no development package needed.
if(WIN32)
    find_package(CURL CONFIG REQUIRED)
    set(APIPP_CURL CURL::libcurl)
else()
    find_library(APIPP_CURL NAMES curl libcurl.so.4 REQUIRED)
endif()

if(MSVC)
    add_compile_options(/utf-8 /EHsc /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    set(APIPP_WARNINGS /W4)
    set(APIPP_GAME_WARNINGS /W3 /wd4996)
else()
    set(APIPP_WARNINGS -Wall -Wextra)
    set(APIPP_GAME_WARNINGS -Wall -Wextra -Wno-invalid-offsetof -Wno-unused-parameter)
endif()

# Steam: logon, ownership tickets, session auth tickets.
add_library(steamclient STATIC
    src/steam/cm.cpp
    src/steam/keeper.cpp
    src/steam/session.cpp
    src/steam/transport.cpp
    src/util/files.cpp)
target_include_directories(steamclient PUBLIC src)
target_link_libraries(steamclient PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
if(WIN32)
    target_link_libraries(steamclient PUBLIC ws2_32 crypt32)
endif()
target_compile_options(steamclient PRIVATE ${APIPP_WARNINGS})

# The game's code, unchanged (npp/SYNC.md). tinyxml_impl.cpp includes the
# other TinyXML sources.
file(GLOB_RECURSE NPP_SOURCES CONFIGURE_DEPENDS npp/*.cpp)
list(FILTER NPP_SOURCES EXCLUDE REGEX "/third_party/tinyxml/(tinyxml|tinyxmlparser|tinyxmlerror|tinystr)\\.cpp$")
add_library(npp STATIC ${NPP_SOURCES}
    src/gameside/platform.cpp
    src/gameside/board.cpp
    src/gameside/steam_api.cpp
    src/gameside/traffic.cpp
    src/gameside/game_log.cpp)
# The game's log functions are ours (src/gameside/game_log.h: held during a
# request, a solved JSON error printed as a warning): its own, the source
# unchanged, renamed for ours to print with.
set_property(SOURCE npp/rsblsb/Log.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    __RSBLSB_LOG_NORMAL=npp_game_log_normal __RSBLSB_LOG_WARNING=npp_game_log_warning
    __RSBLSB_LOG_ERROR=npp_game_log_error)
# The requests counted (src/gameside/traffic.h): the game's one call of
# curl_easy_perform goes to our wrapper, the source unchanged.
set_property(SOURCE npp/net/SteamHTMLInterface.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    curl_easy_perform=apipp_curl_easy_perform)
# The game's headers first: its curl headers before any other curl's.
target_include_directories(npp BEFORE PUBLIC npp npp/third_party/curl/include)
target_include_directories(npp PUBLIC src)
target_compile_definitions(npp PUBLIC NPP_GAME_VERSION=2026 CURL_STATICLIB)
target_link_libraries(npp PUBLIC ${APIPP_CURL} Threads::Threads ${CMAKE_DL_LIBS})
target_link_libraries(npp PRIVATE nlohmann_json::nlohmann_json) # (board.cpp)
# The reconstruction is warning-clean on MSVC x86, not under every compiler.
if(MSVC)
    set_source_files_properties(${NPP_SOURCES} PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(${NPP_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
endif()
# Our side includes the game headers (their layout asserts use offsetof on
# classes GCC calls non-standard-layout).
set_source_files_properties(src/gameside/platform.cpp src/gameside/steam_api.cpp PROPERTIES
    COMPILE_OPTIONS "${APIPP_GAME_WARNINGS}")
set_source_files_properties(src/gameside/traffic.cpp src/gameside/board.cpp PROPERTIES COMPILE_OPTIONS "${APIPP_WARNINGS}")

# The levels fixture (data/levels.bin, `apipp fixture build`), built in.
set(APIPP_FIXTURE ${CMAKE_CURRENT_SOURCE_DIR}/data/levels.bin)
set(APIPP_FIXTURE_CPP ${CMAKE_CURRENT_BINARY_DIR}/levels_fixture.cpp)
if(EXISTS ${APIPP_FIXTURE})
    set(APIPP_FIXTURE_DEPENDS ${APIPP_FIXTURE})
endif()
add_custom_command(OUTPUT ${APIPP_FIXTURE_CPP}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${APIPP_FIXTURE} -DOUTPUT=${APIPP_FIXTURE_CPP} -DNAME=apipp_levels_fixture
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${APIPP_FIXTURE_DEPENDS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Building the levels fixture in")

# The web pages' stylesheet (web/style.css), built in.
set(APIPP_WEB_STYLE ${CMAKE_CURRENT_SOURCE_DIR}/web/style.css)
set(APIPP_WEB_STYLE_CPP ${CMAKE_CURRENT_BINARY_DIR}/web_style.cpp)
add_custom_command(OUTPUT ${APIPP_WEB_STYLE_CPP}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${APIPP_WEB_STYLE} -DOUTPUT=${APIPP_WEB_STYLE_CPP} -DNAME=apipp_web_style
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${APIPP_WEB_STYLE} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Building the stylesheet in")
# ... and its script (web/site.js).
set(APIPP_WEB_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/web/site.js)
set(APIPP_WEB_SCRIPT_CPP ${CMAKE_CURRENT_BINARY_DIR}/web_script.cpp)
add_custom_command(OUTPUT ${APIPP_WEB_SCRIPT_CPP}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${APIPP_WEB_SCRIPT} -DOUTPUT=${APIPP_WEB_SCRIPT_CPP} -DNAME=apipp_web_script
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${APIPP_WEB_SCRIPT} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Building the script in")

# ... its sprites (web/sprites.svg: the decor's, web/decor.h) ...
set(APIPP_WEB_SPRITES ${CMAKE_CURRENT_SOURCE_DIR}/web/sprites.svg)
set(APIPP_WEB_SPRITES_CPP ${CMAKE_CURRENT_BINARY_DIR}/web_sprites.cpp)
add_custom_command(OUTPUT ${APIPP_WEB_SPRITES_CPP}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${APIPP_WEB_SPRITES} -DOUTPUT=${APIPP_WEB_SPRITES_CPP} -DNAME=apipp_web_sprites
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${APIPP_WEB_SPRITES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Building the sprites in")

# ... and its icon (web/favicon.ico).
set(APIPP_WEB_ICON ${CMAKE_CURRENT_SOURCE_DIR}/web/favicon.ico)
set(APIPP_WEB_ICON_CPP ${CMAKE_CURRENT_BINARY_DIR}/web_icon.cpp)
add_custom_command(OUTPUT ${APIPP_WEB_ICON_CPP}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${APIPP_WEB_ICON} -DOUTPUT=${APIPP_WEB_ICON_CPP} -DNAME=apipp_web_icon
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${APIPP_WEB_ICON} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Building the icon in")

# The build's time, written at every build.
set(APIPP_BUILD_TIME_CPP ${CMAKE_CURRENT_BINARY_DIR}/build_time.cpp)
add_custom_target(apipp_build_time
    COMMAND ${CMAKE_COMMAND} -DOUTPUT=${APIPP_BUILD_TIME_CPP} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_time.cmake
    BYPRODUCTS ${APIPP_BUILD_TIME_CPP})

# The reconstruction commit the game's code comes from.
file(STRINGS npp/SYNC.md APIPP_SYNC_LINE REGEX "^Source commit: ")
string(REGEX REPLACE "^Source commit: *" "" APIPP_NPP_COMMIT "${APIPP_SYNC_LINE}")

# Everything but main(), shared by apipp and its tests.
add_library(apipp_core STATIC
    src/app/archive_commands.cpp
    src/app/commands.cpp
    src/app/dump_commands.cpp
    src/app/score_commands.cpp
    src/app/start_command.cpp
    src/app/config.cpp
    src/app/settings.cpp
    src/app/toml_edit.cpp
    src/app/log.cpp
    src/app/network_report.cpp
    src/app/steam_account.cpp
    src/db/connection.cpp
    src/db/gold.cpp
    src/db/player_stats.cpp
    src/db/players.cpp
    src/db/schema.cpp
    src/db/traffic.cpp
    src/db/userlevels.cpp
    src/dump/dump.cpp
    src/fixtures/fixtures.cpp
    src/levels/fixture.cpp
    src/levels/fixture_build.cpp
    src/levels/level_list.cpp
    src/levels/map.cpp
    src/levels/replay.cpp
    src/pipeline/pipeline.cpp
    src/pipeline/fresh.cpp
    src/pipeline/scheduler.cpp
    src/scores/answers.cpp
    src/scores/ngine.cpp
    src/scores/runs.cpp
    src/util/bytes.cpp
    src/util/daemon.cpp
    src/util/process.cpp
    src/util/progress.cpp
    src/util/terminal.cpp
    src/util/utf8.cpp
    src/web/boards.cpp
    src/web/campaign.cpp
    src/web/spreads.cpp
    src/web/data.cpp
    src/web/decor.cpp
    src/web/palettes.cpp
    src/web/players.cpp
    src/web/playerlist.cpp
    src/web/lists.cpp
    src/web/maxes.cpp
    src/web/userlevellist.cpp
    src/web/rankings.cpp
    src/web/score.cpp
    src/web/scorelist.cpp
    src/web/pool.cpp
    src/web/search.cpp
    src/web/server.cpp
    src/web/site.cpp
    ${APIPP_WEB_STYLE_CPP}
    ${APIPP_WEB_SCRIPT_CPP}
    ${APIPP_WEB_ICON_CPP}
    ${APIPP_WEB_SPRITES_CPP}
    ${APIPP_FIXTURE_CPP}
    ${APIPP_BUILD_TIME_CPP})
add_dependencies(apipp_core apipp_build_time)
target_link_libraries(apipp_core PUBLIC steamclient npp ${APIPP_MYSQL} ${APIPP_TOML} nlohmann_json::nlohmann_json ZLIB::ZLIB OpenSSL::Crypto
    httplib::httplib)
target_compile_options(apipp_core PRIVATE ${APIPP_WARNINGS})
target_compile_definitions(apipp_core PUBLIC APIPP_VERSION="${PROJECT_VERSION}" APIPP_NPP_COMMIT="${APIPP_NPP_COMMIT}")

add_executable(apipp src/main.cpp)
target_link_libraries(apipp PRIVATE apipp_core)
target_compile_options(apipp PRIVATE ${APIPP_WARNINGS})

# Unit tests (no network, no database): build/Release/apipp_tests.
add_executable(apipp_tests tests/apipp_tests.cpp)
target_link_libraries(apipp_tests PRIVATE apipp_core)
target_compile_options(apipp_tests PRIVATE ${APIPP_WARNINGS})

# Windows: UTF-8 as the process code page (cmake/utf8.manifest).
if(WIN32)
    target_sources(apipp PRIVATE cmake/utf8.manifest)
    target_sources(apipp_tests PRIVATE cmake/utf8.manifest)
endif()

# The game headers' layout asserts, as above.
set_source_files_properties(src/levels/fixture_build.cpp PROPERTIES COMPILE_OPTIONS "${APIPP_GAME_WARNINGS}")
# The game's baked palettes header (generated code).
set_source_files_properties(src/web/palettes.cpp PROPERTIES COMPILE_OPTIONS "${APIPP_GAME_WARNINGS}")
