cmake_minimum_required(VERSION 3.24)
project(agar LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Клиент можно не собирать (нужен только SFML и окно):
#   cmake -B build -DAGAR_BUILD_CLIENT=OFF
option(AGAR_BUILD_CLIENT "Собирать клиент (SFML)" ON)

# Исходники в UTF-8. Без этого MSVC читает файл в системной кодировке,
# а SFML 3 ожидает UTF-8 в sf::Text, и русские строки превращаются в крокозябры.
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

include(FetchContent)

# Boost.Asio. Берём архив официального релиза Boost и включаем только Asio
# с его зависимостями (BOOST_INCLUDE_LIBRARIES).
set(BOOST_INCLUDE_LIBRARIES asio)
set(BOOST_ENABLE_CMAKE ON)
FetchContent_Declare(
    Boost
    URL https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-cmake.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(Boost)

# Общий код сервера и клиента: мир, сущности, протокол.
add_library(agar_common common/world.cpp)
target_include_directories(agar_common PUBLIC common)
target_link_libraries(agar_common PUBLIC Boost::asio)

add_executable(agar_server
    server/main.cpp
    server/tcp_session.cpp
    server/udp_server.cpp)
target_include_directories(agar_server PRIVATE server)
target_link_libraries(agar_server PRIVATE agar_common)

if(AGAR_BUILD_CLIENT)
    FetchContent_Declare(
        SFML
        GIT_REPOSITORY https://github.com/SFML/SFML.git
        GIT_TAG 3.0.1
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(SFML)

    add_executable(agar_client
        client/main.cpp
        client/client.cpp)
    target_include_directories(agar_client PRIVATE client)
    target_link_libraries(agar_client PRIVATE agar_common SFML::Graphics)
endif()
