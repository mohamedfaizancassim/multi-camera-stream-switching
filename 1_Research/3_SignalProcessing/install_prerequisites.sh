#!/bin/bash

# Exit immediately if a command exits with a non-zero status
set -e

echo "Updating package lists..."
apt-get update

echo "Installing build essentials and dependencies..."
# build-essential: provides g++, make, and standard development tools
# cmake: required version 3.16+
# pkg-config: required by find_package(PkgConfig)
# libopencv-dev: required by find_package(OpenCV)
apt-get install -y \
    build-essential \
    cmake \
    pkg-config \
    libopencv-dev

echo "Installing Zenoh ..."
# Installing Rust 
echo "[Zenoh] Installing and seting up Rust.."
apt-get install -y curl
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --default-toolchain stable
source "$HOME/.cargo/env"
rustup update 
# Installing and setting up Zenoh-c backend. 
echo "[Zenoh] Installing of Rust is complete."
echo "[Zenoh] Cloning the Zenoh C backend repo..."
git clone https://github.com/eclipse-zenoh/zenoh-c.git
cd zenoh-c
# Building Zenoh
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build .
# Installing Zenoh
cmake --build . --target install
cd ../../ #Exit Zenoh folder. 
pwd
echo "[Zenoh] Zenoh backend has been installed"

#Installing Zenoh-CXX Wrapper
echo "[Zenoh] Installing Zenoh CXX Wrapper"
git clone https://github.com/eclipse-zenoh/zenoh-cpp.git
cd zenoh-cpp
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --install .
cd ../..
pwd
echo "[Zenoh] Zenoh CXX Wrapper has been installed."

#Install Zenoh-Pico wrapper
echo "[Zenoh] Installing Zenoh Pico Wrapper"
git clone https://github.com/eclipse-zenoh/zenoh-pico.git
cd zenoh-pico
make -j4
make install .
cd ../..
pwd 
echo "[Zenoh] Installing Zenoh Pico Wrapper"

echo "Prerequisites installed successfully."
