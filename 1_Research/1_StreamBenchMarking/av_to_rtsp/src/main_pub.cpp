#include <opencv2/opencv.hpp>
#include <iostream>
#include <chrono>
#include <RTSPStreamer.h>
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

cv::VideoCapture webcam(0);
const char * rtsp_url = "rtsp://127.0.0.1:8554/live/stream";

// Helper function to embed 64-bit microsecond timestamp into the frame's pixels
// Uses 4x4 blocks for robust decoding under H.265 compression
void embed_timestamp(cv::Mat& frame, uint64_t timestamp_us) {
    if (frame.empty() || frame.cols < 256) return;
    
    int block_width = 4;
    int block_height = 4;
    
    for (int i = 0; i < 64; ++i) {
        uint8_t bit = (timestamp_us >> i) & 1;
        uint8_t color_val = bit ? 255 : 0;
        
        cv::Rect block(i * block_width, 0, block_width, block_height);
        cv::rectangle(frame, block, cv::Scalar(color_val, color_val, color_val), -1);
    }
}

// Microphone Data Callback Function
void mic_data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);

int main() {
    std::cout << "Web Cam to RTSP Publisher Demo" << std::endl;

    //=====================================================
    // Initializing Video Context
    //=====================================================

    // Checking if webcam is open
    if (!webcam.isOpened()) {
        std::cerr << "Error: Could not open webcam." << std::endl;
        return -1;
    }

    cv::Mat frame;
    


    // Capturing video capture device properties
    int width = webcam.get(cv::CAP_PROP_FRAME_WIDTH);
    int height = webcam.get(cv::CAP_PROP_FRAME_HEIGHT);
    int fps = 30;

    // Initializing the RTSP Streamer
    auto rtspStreamer = std::make_unique<RTSPStreamer>(rtsp_url, width, height, fps);

    //=====================================================
    // Initializing Audio Context
    //=====================================================
    ma_context context;
    ma_device_info* pMicDevicesInfo;
    uint32_t micCount = 0;
    ma_device microphone;
    int micIdx = 0;
    
    // Initialize Context Manager for audio backends
    ma_context_init(NULL, 0, NULL, &context);

    // Find the default mic
    ma_context_get_devices(&context, NULL, NULL, &pMicDevicesInfo, &micCount);

    printf("Select your microphone:\r\n===================================\r\n");
    for (uint32_t i = 0; i < micCount; i++)
    {
        {
            using namespace std;
            cout<<"Id: "<<i<<"\tMicrophone Name: "<<pMicDevicesInfo[i].name<<"\tIs_Default: "<<pMicDevicesInfo[i].isDefault<<endl;
        }
    }
    printf("Enter id number and press enter:\r\n");
    std::cin>>micIdx; //User selected microphone is inputed. 

    // Configure the microphone
    ma_device_config micConfig = ma_device_config_init(ma_device_type_capture);
    micConfig.capture.pDeviceID = &pMicDevicesInfo[micIdx].id;
    micConfig.capture.format = ma_format_f32;
    micConfig.capture.channels = 1;     // Force mono to make RMS calculation easy
    micConfig.sampleRate = 44100;
    //micConfig.periodSizeInFrames = 1024;  // Setting period size in frames as per AAC standard.
    micConfig.periodSizeInFrames = micConfig.sampleRate/webcam.get(cv::CAP_PROP_FPS);
    micConfig.dataCallback = mic_data_callback;
    micConfig.pUserData = rtspStreamer.get();


    ma_device_init(&context, &micConfig, &microphone); // Init microphone
    ma_device_start(&microphone); // Start microphone

    while (true) {
        webcam >> frame;
        if (!frame.empty()) {
            // Get high-resolution system capture time
            uint64_t timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count();

            // Embed optical timestamp
            embed_timestamp(frame, timestamp_us);

            // Send video frame
            if (!rtspStreamer->sendFrame(frame, timestamp_us)) {
                std::cerr << "RTSP Stream has failed. Reconnecting..." << std::endl;
                rtspStreamer = std::make_unique<RTSPStreamer>(rtsp_url, width, height, fps);
                // Also update the microphone config pointer
                microphone.pUserData = rtspStreamer.get();
            }
        }
    }
    
    ma_device_uninit(&microphone);
    ma_context_uninit(&context);
    return 0;
}

void mic_data_callback(ma_device *pDevice, void *pOutput, const void *pInput, ma_uint32 frameCount) {
    const float *pInputFloat = (const float*)pInput;
    std::vector<float> audio(pInputFloat, pInputFloat + frameCount);

    RTSPStreamer* streamer = (RTSPStreamer*)pDevice->pUserData;
    if (!streamer) return;

    // Get current system time and subtract buffer duration to get the capture start time of this audio packet
    uint64_t callback_time_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
    
    uint64_t buffer_duration_us = (frameCount * 1000000ULL) / 44100ULL;
    uint64_t timestamp_us = callback_time_us - buffer_duration_us;

    streamer->sendAudio(audio, timestamp_us);
}
