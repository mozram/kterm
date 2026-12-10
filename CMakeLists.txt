cmake_minimum_required(VERSION 3.20)

project(kterm VERSION 1.0.0 LANGUAGES CXX)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "$ENV{HOME}/.local" CACHE PATH "Install prefix" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network DBus)
find_package(KF6WindowSystem REQUIRED)
find_package(qtermwidget6 CONFIG REQUIRED)

add_executable(kterm
    src/main.cpp
)

target_link_libraries(kterm PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::DBus
    KF6::WindowSystem
    qtermwidget6
)
target_compile_definitions(kterm PRIVATE KTERM_VERSION="${PROJECT_VERSION}")

target_compile_options(kterm PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-O2;-Wall;-Wextra>
)

install(TARGETS kterm RUNTIME DESTINATION bin)
install(FILES data/kterm.desktop DESTINATION share/applications)
install(DIRECTORY data/kwin/kterm-positioning DESTINATION share/kwin/scripts)
