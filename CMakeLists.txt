cmake_minimum_required(VERSION 3.20)
project(ScribbleWebsocketServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)

pkg_check_modules(LUA REQUIRED IMPORTED_TARGET lua5.1)
pkg_check_modules(MYSQL REQUIRED IMPORTED_TARGET mysqlclient)

set(SCRIBBLE_WARNINGS
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wsign-conversion
    -Wshadow
    -Wnon-virtual-dtor
)

add_library(scribble_lib STATIC
    src/common/Logger.cpp
    src/common/SocketClass.cpp
    src/common/TCPClient.cpp
    src/common/TCPListener.cpp
    src/common/EpollPoller.cpp
    src/protocols/rfc_6455/RFC_6455.cpp
    src/protocols/rfc_6455/base64/base64.cpp
    src/protocols/rfc_6455/sha1/sha1.cpp
    src/scriptloader/ScriptLoader.cc
    src/mysql/MySQL.cpp
    src/Connection.cpp
    src/ConnectionsWaiting.cpp
    src/Channel.cc
    src/ChannelRegistry.cpp
    src/ChannelSelector.cpp
    src/Console.cpp
    src/ListenerClass.cpp
)

target_include_directories(scribble_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(scribble_lib PUBLIC Threads::Threads PkgConfig::LUA PkgConfig::MYSQL)
target_compile_options(scribble_lib PRIVATE ${SCRIBBLE_WARNINGS})

add_executable(Scribble src/main.cpp)
target_link_libraries(Scribble PRIVATE scribble_lib)
target_compile_options(Scribble PRIVATE ${SCRIBBLE_WARNINGS})

enable_testing()

add_executable(unit_protocol src/protocols/rfc_6455/unit_protocol.cpp)
target_link_libraries(unit_protocol PRIVATE scribble_lib)
target_compile_options(unit_protocol PRIVATE ${SCRIBBLE_WARNINGS})
add_test(NAME unit_protocol COMMAND unit_protocol
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/src/protocols/rfc_6455)

add_executable(unit_scriptloader src/scriptloader/unit_scriptloader.cc)
target_link_libraries(unit_scriptloader PRIVATE scribble_lib)
target_compile_options(unit_scriptloader PRIVATE ${SCRIBBLE_WARNINGS})
add_test(NAME unit_scriptloader COMMAND unit_scriptloader
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/src/scriptloader)

add_executable(unit_server src/unit_server.cpp)
target_link_libraries(unit_server PRIVATE scribble_lib)
target_compile_options(unit_server PRIVATE ${SCRIBBLE_WARNINGS})
add_test(NAME unit_server COMMAND unit_server
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(unit_console src/unit_console.cpp)
target_link_libraries(unit_console PRIVATE scribble_lib)
target_compile_options(unit_console PRIVATE ${SCRIBBLE_WARNINGS})
add_test(NAME unit_console COMMAND unit_console)

add_executable(unit_mysql src/mysql/unit_mysql.cpp)
target_link_libraries(unit_mysql PRIVATE scribble_lib)
target_compile_options(unit_mysql PRIVATE ${SCRIBBLE_WARNINGS})
