# CMakeList.txt: проект CMake для CMakeProject1; включите исходный код и определения,
# укажите здесь логику для конкретного проекта.
#
cmake_minimum_required(VERSION 3.10)

# Задаем имя проекта (как в инструкции)
project(HelloWorld)

# Ищем библиотеку fmt, установленную через vcpkg
find_package(fmt CONFIG REQUIRED)

# Создаем исполняемый файл. 
# ВАЖНО: здесь мы указываем ВАШ файл CMakeProject1.cpp, а не helloworld.cpp
add_executable(HelloWorld CMakeProject1.cpp "client/client.h")

# Подключаем библиотеку fmt к вашему проекту
target_link_libraries(HelloWorld PRIVATE fmt::fmt)
