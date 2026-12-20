#!/usr/bin/env bash
# ==============================================================================
# Script: install_prerequisites.sh
# Description: Installs build tools and dependencies required to build and run
#              the MultiCamMiddleware (av_sub) project.
# ==============================================================================

set -euo pipefail

trap 'echo "[-] Error on line $LINENO: command \"$BASH_COMMAND\" failed with exit code $?" >&2' ERR

ZENOH_VERSION="1.9.0"
WORK_DIR=$(mktemp -d)

echo "==> Preparing installation environment..."

# Check sudo access
SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then
        SUDO="sudo"
    else
        echo "Error: This script requires root privileges or sudo to install packages and system libraries." >&2
        exit 1
    fi
fi

cleanup() {
    rm -rf "${WORK_DIR}"
}
trap cleanup EXIT

echo "==> Updating package lists and installing core build dependencies..."
$SUDO apt-get update
$SUDO apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    pkg-config \
    git \
    curl \
    ca-certificates \
    libasound2-dev

# Ensure C++20 compatible compiler (GCC 11+)
if ! command -v g++ >/dev/null 2>&1; then
    echo "Error: g++ is not installed." >&2
    exit 1
fi

# Ensure Rust/Cargo is available (needed for Zenoh-C build)
if ! command -v cargo >/dev/null 2>&1; then
    echo "==> Rust/Cargo not found. Installing via rustup..."
    curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y
    source "$HOME/.cargo/env"
else
    echo "==> Rust/Cargo already installed ($(cargo --version))."
fi

# ==============================================================================
# 1. Install zenoh-c
# ==============================================================================
if pkg-config --exists zenohc 2>/dev/null || [ -f "/usr/local/lib/cmake/zenohc/zenohcConfig.cmake" ]; then
    echo "==> zenoh-c is already installed on the system."
else
    echo "==> Building and installing zenoh-c (version: ${ZENOH_VERSION})..."
    cd "${WORK_DIR}"
    git clone --depth 1 --branch "${ZENOH_VERSION}" https://github.com/eclipse-zenoh/zenoh-c.git
    cd zenoh-c
    cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
    cmake --build build --config Release -j"$(nproc)"
    $SUDO cmake --install build
fi

# ==============================================================================
# 2. Install zenoh-cpp
# ==============================================================================
if [ -f "/usr/local/lib/cmake/zenohcxx/zenohcxxConfig.cmake" ]; then
    echo "==> zenoh-cpp is already installed on the system."
else
    echo "==> Building and installing zenoh-cpp (version: ${ZENOH_VERSION})..."
    cd "${WORK_DIR}"
    git clone --depth 1 --branch "${ZENOH_VERSION}" https://github.com/eclipse-zenoh/zenoh-cpp.git
    cd zenoh-cpp
    cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
    cmake --build build --config Release -j"$(nproc)"
    $SUDO cmake --install build
fi

# Update dynamic linker cache
$SUDO ldconfig

echo "==> All prerequisites installed successfully!"
echo "You can now build the middleware:"
echo "    mkdir -p build && cd build"
echo "    cmake .."
echo "    cmake --build ."

