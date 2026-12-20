cmake_minimum_required(VERSION 3.16)
project(ZenohHelloWorld1 LANGUAGES CXX)

#Setting mininmum c++ version
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)

# Find OpenCV Packages
find_package(OpenCV REQUIRED)

# Adding include directories 
include_directories(${OpenCV_INCLUDE_DIRS})
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

# =====================================================================
#  AV Device Enumerator
# ===================================================================== 
set(CMAKE_BUILD_TYPE Debug)
add_executable(av_device_enumerator src/main_pub.cpp)
target_link_libraries(av_device_enumerator PRIVATE ${OpenCV_LIBS})
target_include_directories(av_device_enumerator PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

