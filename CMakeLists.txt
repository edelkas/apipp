cmake_minimum_required(VERSION 3.16)
project(apipp VERSION 0.1.0 LANGUAGES CXX)

# API++: a third-party API server for N++ (Linux). Work in progress: the
# Steam client (src/steam) and the game's own request code (npp/, synced
# from the reconstruction; src/gameside sets it up).

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(OpenSSL 3 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
# The system's libcurl (the game's request code calls it); its headers are the
# game's (npp/third_party/curl/include), so no curl development package is needed.
find_library(APIPP_CURL_LIBRARY NAMES curl libcurl.so.4 REQUIRED)

# Steam: logon, ownership tickets, session auth tickets.
add_library(steamclient STATIC
    src/steam/cm.cpp
    src/steam/keeper.cpp
    src/steam/session.cpp
    src/steam/transport.cpp)
target_include_directories(steamclient PUBLIC src)
target_link_libraries(steamclient PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
target_compile_options(steamclient PRIVATE -Wall -Wextra)

# The game's code, unchanged (npp/SYNC.md). tinyxml_impl.cpp includes the
# other TinyXML sources.
file(GLOB_RECURSE NPP_SOURCES CONFIGURE_DEPENDS npp/*.cpp)
list(FILTER NPP_SOURCES EXCLUDE REGEX "/third_party/tinyxml/(tinyxml|tinyxmlparser|tinyxmlerror|tinystr)\\.cpp$")
add_library(npp STATIC ${NPP_SOURCES}
    src/gameside/platform.cpp
    src/gameside/steam_api.cpp)
target_include_directories(npp PUBLIC npp npp/third_party/curl/include src)
target_compile_definitions(npp PUBLIC NPP_GAME_VERSION=2026)
target_link_libraries(npp PUBLIC ${APIPP_CURL_LIBRARY} Threads::Threads ${CMAKE_DL_LIBS})
# The reconstruction is warning-clean on MSVC, not under GCC's -Wall.
set_source_files_properties(${NPP_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
# Our side includes the game headers: their layout asserts use offsetof on
# classes GCC calls non-standard-layout.
set_source_files_properties(src/gameside/platform.cpp src/gameside/steam_api.cpp PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra;-Wno-invalid-offsetof;-Wno-unused-parameter")

add_executable(apipp src/main.cpp)
target_link_libraries(apipp PRIVATE steamclient npp)
target_compile_options(apipp PRIVATE -Wall -Wextra)
target_compile_definitions(apipp PRIVATE APIPP_VERSION="${PROJECT_VERSION}")
