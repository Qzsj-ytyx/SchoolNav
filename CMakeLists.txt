cmake_minimum_required(VERSION 3.16)
project(SchoolNav LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(SchoolNav
    main.cpp
    mainwindow.h
    mainwindow.cpp
    Graph.h
    Graph.cpp
)

target_link_libraries(SchoolNav PRIVATE Qt6::Widgets)
