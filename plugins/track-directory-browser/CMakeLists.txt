cmake_minimum_required(VERSION 3.19)
project(fooyin-track-directory-browser VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Fooyin REQUIRED)

create_fooyin_plugin(
    trackdirectorybrowser
    NO_INSTALL
    DEPENDS Fooyin::Core Fooyin::Gui Fooyin::Utils Qt6::Widgets
    SOURCES
        dirproxymodel.cpp
        dirproxymodel.h
        dirtree.cpp
        dirtree.h
        trackdirectorybrowser.cpp
)

target_compile_definitions(trackdirectorybrowser PRIVATE QT_NO_KEYWORDS)
create_fooyin_plugin_bundle(trackdirectorybrowser NAME fooyin-track-directory-browser FILES README.md)
