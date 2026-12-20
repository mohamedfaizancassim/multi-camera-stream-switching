cmake_minimum_required(VERSION 3.16)
project(ZenohHelloWorld1 LANGUAGES CXX)

#Setting mininmum c++ version
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


find_package(PkgConfig REQUIRED)


# Find OpenCV Packages
find_package(OpenCV REQUIRED)
include_directories(${OpenCV_INCLUDE_DIRS})

# Find Zenho packages 
find_package(zenohc REQUIRED) #Find the backend first. 
find_package(zenohcxx REQUIRED)

#Find RnnNoise Packages
find_package(PkgConfig REQUIRED)
pkg_check_modules(RNNOISE REQUIRED rnnoise)

# =====================================================================
# TARGET 1: MultiCam Publisher
# ===================================================================== 
set(CMAKE_BUILD_TYPE Debug)
add_executable(av_pub src/main_pub.cpp ${CMAKE_CURRENT_SOURCE_DIR}/include/miniaudio.h ${CMAKE_CURRENT_SOURCE_DIR}/include/BandPassFilter.h)
target_link_libraries(av_pub PRIVATE zenohcxx::zenohc ${OpenCV_LIBS} ${RNNOISE_LIBRARIES})
target_include_directories(av_pub PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${RNNOISE_INCLUDE_DIRS})
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# =====================================================================
# TARGET 2: Multi Cam Middleware
# =====================================================================
set(CMAKE_BUILD_TYPE Debug)
add_executable(av_sub src/main_sub.cpp ${CMAKE_CURRENT_SOURCE_DIR}/include/miniaudio.h)
target_link_libraries(av_sub PRIVATE zenohcxx::zenohc ${OpenCV_LIBS})
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)