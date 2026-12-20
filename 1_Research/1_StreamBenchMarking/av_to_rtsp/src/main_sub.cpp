#include <opencv2/opencv.hpp>
#include <iostream>
#include <chrono>
#include <thread>
#include <iomanip>
#include <fstream> 
#include <csignal>
#include <atomic>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libavutil/opt.h>
#include <libavutil/time.h>
}

const char* rtsp_url = "rtsp://multicam1.local:8554/live/stream";

//The log file for AV to RTSP comparison. 
const char* log_file="av_to_rtsp_h264_log_bRaspberryPi.csv";

std::atomic<bool> sigExitCalled{false};

void signal_handler(int num)
{
    sigExitCalled.store(true);
}


int main() {
    std::cout << "RTSP Benchmark Subscriber Demo" << std::endl;
    std::cout << "Subscribing to: " << rtsp_url << std::endl;

    //Register Ctrl+C Signal
    std::signal(SIGINT,signal_handler);

    // Initialize Network for FFmpeg
    avformat_network_init();
    
    //Init log file and write header row. 
    std::ofstream logFile(log_file);
    logFile<<"Video Latnecy (ms),Audio Latency (ms),AV Drift (ms)"<<"\r\n";

    AVFormatContext* format_ctx = avformat_alloc_context();
    AVDictionary* opts = nullptr;
    
    
    av_dict_set(&opts, "rtsp_transport", "udp", 0);

    if (avformat_open_input(&format_ctx, rtsp_url, nullptr, &opts) != 0) {
        std::cerr << "Error: Could not open RTSP stream." << std::endl;
        return -1;
    }

    if (avformat_find_stream_info(format_ctx, nullptr) < 0) {
        std::cerr << "Error: Could not retrieve stream info." << std::endl;
        avformat_close_input(&format_ctx);
        return -1;
    }

    int video_stream_idx = -1;
    int audio_stream_idx = -1;

    for (unsigned int i = 0; i < format_ctx->nb_streams; i++) {
        if (format_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && video_stream_idx < 0) {
            video_stream_idx = i;
        } else if (format_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && audio_stream_idx < 0) {
            audio_stream_idx = i;
        }
    }

    if (video_stream_idx < 0) {
        std::cerr << "Error: No video stream found." << std::endl;
        avformat_close_input(&format_ctx);
        return -1;
    }

    // --- Setup Video Decoder ---
    AVCodecParameters* v_codecpar = format_ctx->streams[video_stream_idx]->codecpar;
    const AVCodec* v_codec = avcodec_find_decoder(v_codecpar->codec_id);
    if (!v_codec) {
        std::cerr << "Error: Video decoder not found." << std::endl;
        return -1;
    }
    AVCodecContext* v_codec_ctx = avcodec_alloc_context3(v_codec);
    avcodec_parameters_to_context(v_codec_ctx, v_codecpar);
    if (avcodec_open2(v_codec_ctx, v_codec, nullptr) < 0) {
        std::cerr << "Error: Could not open video decoder." << std::endl;
        return -1;
    }

    // --- Setup Audio Decoder ---
    AVCodecContext* a_codec_ctx = nullptr;
    if (audio_stream_idx >= 0) {
        AVCodecParameters* a_codecpar = format_ctx->streams[audio_stream_idx]->codecpar;
        const AVCodec* a_codec = avcodec_find_decoder(a_codecpar->codec_id);
        if (a_codec) {
            a_codec_ctx = avcodec_alloc_context3(a_codec);
            avcodec_parameters_to_context(a_codec_ctx, a_codecpar);
            if (avcodec_open2(a_codec_ctx, a_codec, nullptr) < 0) {
                std::cerr << "Warning: Could not open audio decoder." << std::endl;
                avcodec_free_context(&a_codec_ctx);
                a_codec_ctx = nullptr;
            }
        }
    } else {
        std::cerr << "Warning: No audio stream found." << std::endl;
    }

    // Allocate Frames and Packets
    AVFrame* video_frame = av_frame_alloc();
    AVFrame* audio_frame = av_frame_alloc();
    AVPacket* pkt = av_packet_alloc();
    SwsContext* sws_ctx = nullptr;
    cv::Mat frame_bgr;

    // Tracking Metrics
    uint64_t latest_video_send_time = 0;
    double latest_video_pts_sec = 0.0;
    
    double video_latency_ms = 0.0;
    double audio_latency_ms = 0.0;
    double av_drift_ms = 0.0;
    int frame_counter = 0;

    std::cout << "\nStarting benchmark... Press Ctrl+C to terminate.\n" << std::endl;

    while (av_read_frame(format_ctx, pkt) >= 0 && !sigExitCalled.load()) {
        if (pkt->stream_index == video_stream_idx) {
            int ret = avcodec_send_packet(v_codec_ctx, pkt);
            if (ret >= 0) {
                while (avcodec_receive_frame(v_codec_ctx, video_frame) == 0) {
                    uint64_t recv_time = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::system_clock::now().time_since_epoch()
                    ).count();

                    // Initialize scaling context on demand
                    if (!sws_ctx) {
                        sws_ctx = sws_getContext(
                            video_frame->width, video_frame->height, (AVPixelFormat)video_frame->format,
                            video_frame->width, video_frame->height, AV_PIX_FMT_BGR24,
                            SWS_BICUBIC, nullptr, nullptr, nullptr
                        );
                        frame_bgr = cv::Mat(video_frame->height, video_frame->width, CV_8UC3);
                    }

                    // Convert frame to BGR for pixel analysis
                    uint8_t* dest[4] = { frame_bgr.data, nullptr, nullptr, nullptr };
                    int dest_linesize[4] = { static_cast<int>(frame_bgr.step), 0, 0, 0 };
                    sws_scale(sws_ctx, video_frame->data, video_frame->linesize, 0, video_frame->height, dest, dest_linesize);

                    // Decode the 64-bit microsecond timestamp from the top-left 4x4 blocks
                    uint64_t send_time = 0;
                    int block_width = 4;
                    int block_height = 4;
                    for (int i = 0; i < 64; ++i) {
                        int x = i * block_width + block_width / 2;
                        int y = block_height / 2;
                        
                        cv::Vec3b pixel = frame_bgr.at<cv::Vec3b>(y, x);
                        // Calculate average brightness of the pixel
                        uint8_t brightness = (pixel[0] + pixel[1] + pixel[2]) / 3;
                        uint64_t bit = (brightness > 128) ? 1 : 0;
                        send_time |= (bit << i);
                    }

                    // Extract robust PTS for video frame
                    int64_t v_pts = video_frame->pts;
                    if (v_pts == AV_NOPTS_VALUE) {
                        v_pts = video_frame->best_effort_timestamp;
                    }
                    if (v_pts == AV_NOPTS_VALUE) {
                        v_pts = pkt->pts;
                    }

                    // Sanity check: Ensure decoded timestamp is reasonable (within the last hour)
                    if (send_time > 0 && recv_time > send_time && (recv_time - send_time) < 3600000000ULL) {
                        video_latency_ms = (recv_time - send_time) / 1000.0;
                        latest_video_send_time = send_time;
                        if (v_pts != AV_NOPTS_VALUE) {
                            latest_video_pts_sec = v_pts * av_q2d(format_ctx->streams[video_stream_idx]->time_base);
                        }
                    }

                    frame_counter++;
                    if (frame_counter % 30 == 0) {
                        std::cout << std::fixed << std::setprecision(2)
                                  << "\r[Metrics] Video Latency: " << video_latency_ms << " ms | "
                                  << "Audio Latency: " << audio_latency_ms << " ms | "
                                  << "AV Drift: " << av_drift_ms << " ms     " << std::flush;
                        logFile<<video_latency_ms<<","<<audio_latency_ms<<","<<av_drift_ms<<"\r\n";
                    }
                }
            }
        } else if (pkt->stream_index == audio_stream_idx && a_codec_ctx) {
            int ret = avcodec_send_packet(a_codec_ctx, pkt);
            if (ret >= 0) {
                while (avcodec_receive_frame(a_codec_ctx, audio_frame) == 0) {
                    uint64_t recv_time = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::system_clock::now().time_since_epoch()
                    ).count();

                    // Extract robust PTS for audio frame
                    int64_t a_pts = audio_frame->pts;
                    if (a_pts == AV_NOPTS_VALUE) {
                        a_pts = audio_frame->best_effort_timestamp;
                    }
                    if (a_pts == AV_NOPTS_VALUE) {
                        a_pts = pkt->pts;
                    }

                    if (latest_video_send_time > 0 && a_pts != AV_NOPTS_VALUE) {
                        double audio_pts_sec = a_pts * av_q2d(format_ctx->streams[audio_stream_idx]->time_base);
                        // Project audio send time relative to the latest video frame's timestamp
                        double pts_diff_sec = audio_pts_sec - latest_video_pts_sec;
                        uint64_t audio_send_time = latest_video_send_time + static_cast<int64_t>(pts_diff_sec * 1000000.0);
                        
                        audio_latency_ms = (recv_time - audio_send_time) / 1000.0;
                        av_drift_ms = video_latency_ms - audio_latency_ms;
                    }
                }
            }
        }
        av_packet_unref(pkt);
    }
    // Cleanup
    av_frame_free(&video_frame);
    av_frame_free(&audio_frame);
    av_packet_free(&pkt);
    avcodec_free_context(&v_codec_ctx);
    if (a_codec_ctx) avcodec_free_context(&a_codec_ctx);
    avformat_close_input(&format_ctx);
    if (sws_ctx) sws_freeContext(sws_ctx);
    logFile.close();

    std::cout << "\nSubscriber stopped." << std::endl;
    return 0;
}
