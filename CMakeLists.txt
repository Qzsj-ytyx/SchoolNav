cmake_minimum_required(VERSION 3.16)
project(SchoolNav LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# MapWindow 含 Q_OBJECT，需要 moc 生成元对象代码；qrc 已弃用，无需自动处理。
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Core Gui)

add_executable(SchoolNav
    main.cpp
    AppContext.cpp
    TextMenu.cpp
    MainWindow.Core.cpp
    Panels.F1F2.cpp
    Panels.G2.cpp
    Panels.F4.cpp
    Panels.G3.cpp
    Panels.G4.cpp
    Graph.cpp
    DataLoader.cpp
    MapWindow.cpp
    Graph.h
    DataLoader.h
    MapWindow.h
    AppContext.h
    AppUi.h
    TextMenu.h
    MainWindow.h
)

target_link_libraries(SchoolNav PRIVATE Qt6::Widgets Qt6::Core Qt6::Gui)

# 运行时资源：程序按 exe 目录 / 当前目录顺序查找 data/campus.json 与 style.qss，
# 因此构建后把 data 目录和样式文件复制到可执行文件所在目录，保证双击即可运行。
add_custom_command(TARGET SchoolNav POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:SchoolNav>/data"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/style.qss" "$<TARGET_FILE_DIR:SchoolNav>/style.qss"
    COMMENT "Copying data/ and style.qss next to SchoolNav.exe"
)
