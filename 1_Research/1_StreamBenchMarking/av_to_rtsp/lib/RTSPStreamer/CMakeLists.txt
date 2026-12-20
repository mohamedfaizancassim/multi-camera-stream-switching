# Define a library named "rtsp_streamer"
add_library(rtsp_streamer STATIC 
    RTSPStreamer.cpp 
    RTSPStreamer.h
)

# Find necessary dependencies for just this library
find_package(OpenCV REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED libavcodec libavformat libavutil libswscale)

# Set include directories for the library
target_include_directories(rtsp_streamer PUBLIC 
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${FFMPEG_INCLUDE_DIRS}
)

# Link the dependencies to the library
target_link_libraries(rtsp_streamer PUBLIC 
    ${OpenCV_LIBS} 
    ${FFMPEG_LIBRARIES}
)