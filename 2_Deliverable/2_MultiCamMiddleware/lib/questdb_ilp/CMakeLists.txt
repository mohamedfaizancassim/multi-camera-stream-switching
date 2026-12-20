cmake_minimum_required(VERSION 3.16)
project(questdb_ilp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(questdb_ilp STATIC
    src/line_sender.cpp
)

target_include_directories(questdb_ilp PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# Create an alias target matching QuestDB's original target name for drop-in replacement
add_library(questdb_client ALIAS questdb_ilp)

