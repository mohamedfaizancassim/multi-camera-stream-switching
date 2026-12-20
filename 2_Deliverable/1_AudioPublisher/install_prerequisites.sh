#!/usr/bin/env bash
# ==============================================================================
# Script to install prerequisites for AudioPublisher (Zenoh + OpenCV + RNNoise)
# Target OS: Debian/Ubuntu Linux vanilla system
# ==============================================================================

set -euo pipefail

# Ensure script is run with root privileges
if [ "$(id -u)" -ne 0 ]; then
    echo "[ERROR] This script must be run as root or using sudo:" >&2
    echo "        sudo ./install_prerequisites.sh" >&2
    exit 1
fi

echo "==> [1/6] Updating system package lists..."
apt-get update -y

echo "==> [2/6] Installing core build tools and development libraries..."
# - build-essential: g++, gcc, make, etc.
# - cmake: build system generator (>= 3.16 required)
# - pkg-config: package configuration tool
# - git, curl: dependency retrieval
# - libopencv-dev: OpenCV C++ libraries and CMake configs
# - libasound2-dev: ALSA sound development headers for miniaudio
apt-get install -y \
    build-essential \
    cmake \
    pkg-config \
    git \
    curl \
    libopencv-dev \
    libasound2-dev \
    autoconf \
    libtool

echo "==> [3/6] Installing RNNoise library..."
if apt-get install -y librnnoise-dev 2>/dev/null; then
    echo "    librnnoise-dev installed successfully via apt."
else
    echo "    librnnoise-dev package not found in apt repos. Building RNNoise from source..."
    TMP_RNNOISE=$(mktemp -d)
    git clone https://github.com/xiph/rnnoise.git "$TMP_RNNOISE"
    pushd "$TMP_RNNOISE"
    ./autogen.sh
    ./configure --prefix=/usr/local
    make -j"$(nproc)"
    make install
    popd
    rm -rf "$TMP_RNNOISE"
fi

# Verify pkg-config detection of RNNoise
if pkg-config --exists rnnoise; then
    echo "    RNNoise pkg-config check: PASSED"
else
    echo "[WARNING] pkg-config could not find 'rnnoise'. Make sure PKG_CONFIG_PATH includes /usr/local/lib/pkgconfig"
fi

echo "==> [4/6] Ensuring Rust toolchain is installed (required to compile zenoh-c)..."
if ! command -v cargo &>/dev/null; then
    if [ -f "$HOME/.cargo/env" ]; then
        # shellcheck disable=SC1090
        source "$HOME/.cargo/env"
    elif [ -f "/root/.cargo/env" ]; then
        # shellcheck disable=SC1090
        source "/root/.cargo/env"
    fi
fi

if ! command -v cargo &>/dev/null; then
    echo "    Cargo not found. Installing Rust toolchain..."
    curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --default-toolchain stable
    export PATH="$HOME/.cargo/bin:/root/.cargo/bin:$PATH"
    if [ -f "$HOME/.cargo/env" ]; then
        # shellcheck disable=SC1090
        source "$HOME/.cargo/env"
    fi
fi
echo "    Rust version: $(rustc --version)"

# Temporary folder for building Zenoh repos
WORK_DIR=$(mktemp -d)
trap 'rm -rf "$WORK_DIR"' EXIT

echo "==> [5/6] Building and installing Zenoh C library (zenohc)..."
pushd "$WORK_DIR"
git clone https://github.com/eclipse-zenoh/zenoh-c.git
cd zenoh-c
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . --target install -j"$(nproc)"
popd

echo "==> [6/6] Building and installing Zenoh C++ wrapper (zenohcxx)..."
pushd "$WORK_DIR"
git clone https://github.com/eclipse-zenoh/zenoh-cpp.git
cd zenoh-cpp
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --install .
popd

echo "==> Updating library cache (ldconfig)..."
ldconfig

echo "=========================================================================="
echo " All prerequisites installed successfully!"
echo " To build the project:"
echo "   mkdir -p build && cd build && cmake .. && make"
echo "=========================================================================="
