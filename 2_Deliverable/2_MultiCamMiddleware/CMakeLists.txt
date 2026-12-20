cmake_minimum_required(VERSION 3.16)
project(ZenohHelloWorld1 LANGUAGES CXX)

#Setting mininmum c++ version
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)

find_package(PkgConfig REQUIRED)

# Find Zenho packages 
find_package(zenohc REQUIRED) #Find the backend first. 
find_package(zenohcxx REQUIRED)

#Finding Rigtop SPSC Queue
FetchContent_Declare(
  SPSCQueue
  GIT_REPOSITORY https://github.com/rigtorp/SPSCQueue.git
  GIT_TAG        master  # Or lock it to a specific git commit hash for stability
)

FetchContent_MakeAvailable(SPSCQueue)

#The following snippet is added because SPSCQueue is a header-only library. 
if(NOT TARGET rigtorp::SPSCQueue)
    add_library(rigtorp::SPSCQueue INTERFACE IMPORTED)
    target_include_directories(rigtorp::SPSCQueue INTERFACE "${spscqueue_SOURCE_DIR}/include")
endif()
#End

message(STATUS "***************************************************************************************************************************")
message(STATUS "[Important] Due to QuestDB Client relying on A Rust/Cargo based build process, this can take some time [approx. 5-11 mins]")
message(STATUS "***************************************************************************************************************************")

#Importing QuestDB Client libary
# FetchContent_Declare(
#     c_questdb_client_proj
#     GIT_REPOSITORY https://github.com/questdb/c-questdb-client.git
#     GIT_TAG        7.0.0
# )

# FetchContent_MakeAvailable(c_questdb_client_proj)
add_subdirectory(lib/questdb_ilp)

# =====================================================================
# TARGET 2: Multi Cam Middleware
# =====================================================================
set(CMAKE_BUILD_TYPE Debug)
add_executable(av_sub src/main_sub.cpp ${CMAKE_CURRENT_SOURCE_DIR}/include/miniaudio.h)
target_include_directories(av_sub PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(av_sub PRIVATE zenohcxx::zenohc rigtorp::SPSCQueue questdb_client rnnoise)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)


