#!/usr/bin/env bash
# install_dependencies.sh
# Script to install build and runtime prerequisites for compiling the cam_to_rtsp project on Raspberry Pi / Debian.

set -e

echo "=== Updating Package Lists ==="
sudo apt-get update

echo "=== Installing Build Essentials & CMake ==="
sudo apt-get install -y build-essential cmake pkg-config

echo "=== Installing OpenCV Development Libraries ==="
sudo apt-get install -y libopencv-dev

echo "=== Installing FFmpeg Development Libraries ==="
sudo apt-get install -y \
    libavcodec-dev \
    libavformat-dev \
    libavutil-dev \
    libswscale-dev \
    libavdevice-dev

echo "=== Installing GLib & GStreamer Development Libraries ==="
sudo apt-get install -y \
    libglib2.0-dev \
    libgstreamer1.0-dev \
    libgstreamer-plugins-base1.0-dev \
    gstreamer1.0-plugins-good \
    gstreamer1.0-plugins-bad \
    gstreamer1.0-plugins-ugly \
    gstreamer1.0-libav

echo "=== Installing Audio Backends (for miniaudio ALSA support) ==="
sudo apt-get install -y libasound2-dev

echo "=== Dependencies Installed Successfully ==="
