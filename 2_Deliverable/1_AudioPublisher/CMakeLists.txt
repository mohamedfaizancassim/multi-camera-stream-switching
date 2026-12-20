cmake_minimum_required(VERSION 3.16)
project(ZenohHelloWorld1 LANGUAGES CXX)

#Setting mininmum c++ version
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)

find_package(PkgConfig REQUIRED)

# Find OpenCV Packages
find_package(OpenCV REQUIRED)
include_directories(${OpenCV_INCLUDE_DIRS})

# Find Zenho packages 
find_package(zenohc REQUIRED) #Find the backend first. 
find_package(zenohcxx REQUIRED)

# Find RNN Noise Package
pkg_check_modules(RNNoise REQUIRED rnnoise)

#Finding Rigtop SPSC Queue
FetchContent_Declare(
  SPSCQueue
  GIT_REPOSITORY https://github.com/rigtorp/SPSCQueue.git
  GIT_TAG        master  # Or lock it to a specific git commit hash for stability
)
FetchContent_MakeAvailable(SPSCQueue)




message(STATUS "***************************************************************************************************************************")
message(STATUS "[Important] Due to QuestDB Client relying on A Rust/Cargo based build process, this can take some time [approx. 5-11 mins]")
message(STATUS "***************************************************************************************************************************")

add_subdirectory(lib/questdb_ilp)


#The following snippet is added because SPSCQueue is a header-only library. 
if(NOT TARGET rigtorp::SPSCQueue)
    add_library(rigtorp::SPSCQueue INTERFACE IMPORTED)
    target_include_directories(rigtorp::SPSCQueue INTERFACE "${spscqueue_SOURCE_DIR}/include")
endif()
#End


# =====================================================================
# TARGET 1: MultiCam Publisher
# ===================================================================== 
#set(CMAKE_BUILD_TYPE Debug)
add_executable(av_pub src/main_pub.cpp)
target_link_libraries(av_pub PRIVATE zenohcxx::zenohc ${OpenCV_LIBS} rigtorp::SPSCQueue questdb_client rnnoise)
target_include_directories(av_pub PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/include )
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)



#Enabling Processor Optimisations
# Detect architecture and apply SSE/AVX or NEON flags
if(CMAKE_SYSTEM_PROCESSOR MATCHES "(x86_64|AMD64|i386|i686)")
    # --- x86 / x86_64 Architectures (SSE4.1, AVX2) ---
    if(MSVC)
        # Visual Studio enables SSE2+ by default on x64; use /arch:AVX2 if desired
        target_compile_options(av_pub PRIVATE /O2 /arch:AVX2)
    else()
        # GCC / Clang on x86
        target_compile_options(av_pub PRIVATE -O3 -msse4.1 -mavx2)
    endif()

elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "(arm|aarch64)")
    # --- ARM / Raspberry Pi Architectures (NEON) ---
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        # 64-bit ARM (AArch64 - Raspberry Pi 4 / Pi 5 running 64-bit OS)
        # NEON is standard in AArch64, but -march=native unlocks specific CPU tuning (e.g., Cortex-A76 on Pi 5)
        target_compile_options(av_pub PRIVATE -O3 -march=native)
    else()
        # 32-bit ARM (ARMv7 - e.g., older Raspberry Pi running 32-bit OS)
        # Explicitly turn on hardware NEON floating-point vector registers
        target_compile_options(av_pub PRIVATE -O3 -mfpu=neon -mfloat-abi=hard)
    endif()
else()
    # Fallback default optimization
    target_compile_options(av_pub PRIVATE -O3)
endif()



message(STATUS "*********************************************************************************")
message(STATUS "[Success] Build complete !. You may now run make -j(nproc-2) to build the app.")
message(STATUS "*********************************************************************************")
