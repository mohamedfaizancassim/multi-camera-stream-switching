#pragma once
#include <iostream>
#include <vector>
#include <opencv2/opencv.hpp>
#include<mutex>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
}

class RTSPStreamer {
public:
    RTSPStreamer(const std::string& url, int width, int height, int fps, int sample_rate = 44100);
    ~RTSPStreamer();

    bool sendFrame(const cv::Mat& frame, uint64_t timestamp_us);
    bool sendAudio(const std::vector<float>& audio_data, uint64_t timestamp_us);

private:
    // FFmpeg Contexts
    AVFormatContext* output_context = nullptr;
    AVCodecContext* video_ctx = nullptr;
    AVCodecContext* audio_ctx = nullptr;
    AVStream* video_stream = nullptr;
    AVStream* audio_stream = nullptr;
    SwsContext* sws_ctx = nullptr;

    // Frames and Packets
    AVFrame* yuv_frame = nullptr;
    AVFrame* audio_frame = nullptr;
    AVPacket* packet = nullptr;

    uint64_t start_time_us = 0;
    int width, height;

    int64_t last_video_pts = -1;
    int64_t last_audio_pts = -1;
    int64_t last_video_dts = -1;
    int64_t last_audio_dts = -1;

    std::mutex streamMtx;
};