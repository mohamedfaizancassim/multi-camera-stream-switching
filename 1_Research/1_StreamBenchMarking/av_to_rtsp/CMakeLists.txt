cmake_minimum_required(VERSION 3.10)
project(cam_to_rtsp)

#Setting the C++ Standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#Setting Build Type
set(CMAKE_BUILD_TYPE Debug)

#Enable PkgConfig
find_package(PkgConfig REQUIRED)

#Adding libraries
find_package(OpenCV REQUIRED)


#Adding Grteamer
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED gstreamer-1.0 glib-2.0)
pkg_check_modules(FFMPEG REQUIRED 
    libavcodec 
    libavformat 
    libavutil 
    libswscale
)

# Add the libraries sub dir
add_subdirectory(lib/RTSPStreamer)

# Adding publisher executable
add_executable(cam_to_rtsp_pub src/main_pub.cpp)
target_include_directories(cam_to_rtsp_pub PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(cam_to_rtsp_pub PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_libraries(cam_to_rtsp_pub PRIVATE ${OpenCV_LIBS} ${GST_LIBRARIES} ${FFMPEG_LIBRARIES} rtsp_streamer)

# Adding subscriber executable
add_executable(cam_to_rtsp_sub src/main_sub.cpp)
target_include_directories(cam_to_rtsp_sub PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(cam_to_rtsp_sub PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_libraries(cam_to_rtsp_sub PRIVATE ${OpenCV_LIBS} ${GST_LIBRARIES} ${FFMPEG_LIBRARIES})

#Export compile commands for VS Code IntelliSense
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)