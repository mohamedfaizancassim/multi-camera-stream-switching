#include <iostream>
#include <zenoh.hxx>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <atomic>
#include <csignal>
#include <fstream>
#include <thread>
#include<cmath>
#include <queue>
#include <array>
#include <algorithm>
#include <vector>
#include <rigtorp/SPSCQueue.h>
#include <questdb/ingress/line_sender.hpp>
#include <optional>
#include <format>
#include <sstream>
#include <syslog.h>
#include <rnnoise.h>

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#define FULL_VOLUME 1
#define REDUCED_VOLUME 0.2
#define VOLUME_THRESH -25
#define MINIMUM_BUFFER 3

//Length of audio frame packet in milliseconds. 
#define AUDIO_FRAME_SIZE 10

#define HYSTERESIS_MARGIN 15

// TODO: Refactor this strucutre 
struct telemetry
{
    std::atomic<double> audio1Latency;
    std::atomic<double> audio2Latency;
    std::atomic<double> audio3Latency;
    std::atomic<int64_t> audioBuffLen1;
    std::atomic<int64_t> audioBuffLen2;
    std::atomic<int64_t> audioBuffLen3;
    std::atomic<uint64_t> audio1TimeStamp;
} g_telem;


//Neural Network Voice Filtering
DenoiseState* st=rnnoise_create(NULL);

std::atomic<uint8_t> prevMicIdx{0};

struct AudioFrame
{
    std::vector<float> audioFrame;
    uint64_t timeStamp;
};

struct AudioFrames
{
    rigtorp::SPSCQueue<AudioFrame> audioFrame{10};
    //std::queue<std::vector<float>> audioFrame;
    std::atomic<bool> isLoudnessThresh{false};
    std::atomic<float> loudness{-100.0f}; //Minimum DBFS
}audioFrames[3]; 


// Performs fast soft cliping to keep float between [-1.0,1.0]c
inline float fastSoftClip(float x) noexcept
{
    return x/(0.8f+std::fabs(x));
}

std::string get_timestamp()
{
    auto now = std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
    return std::format("{:%Y-%m-%d %H:%M:%S}", now);
}

std::atomic<bool> isSigInt{false};

//Global Variables
std::optional<questdb::ingress::line_sender>  qdbLineSender;
std::optional<zenoh::Publisher> gSysLogPub; //SysLog Publisher

// Notification Functions
void AudioFrame1Notif(const zenoh::Sample &sample);
void Dbfs1Notif(const zenoh::Sample &sample);

void AudioFrame2Notif(const zenoh::Sample &sample);
void Dbfs2Notif(const zenoh::Sample &sample);

void AudioFrame3Notif(const zenoh::Sample &sample);
void Dbfs3Notif(const zenoh::Sample &sample);

// System Logs Notification
void SysLogsNotif(const zenoh::Sample &sample);

//Heartbeat Noficiation Functions
void HeartBeat1(const zenoh::Sample &sample);
void HeartBeat2(const zenoh::Sample &sample);
void HeartBeat3(const zenoh::Sample &sample);


// Helper Functions
uint64_t get_current_ntp64(); //Obtaining current NTP Time. 
void SignalHandler(int signal); //Signal handler
void OnDrop(); //Zenoh connection drop handler. 

//For combining Audio Frames
std::vector<float>ProcessAudioFrame(AudioFrames &frame1,AudioFrames &frame2, AudioFrames &frame3);
std::vector<float>ProcessAudioFrameWithNodeGraph(AudioFrames &frame1,AudioFrames &frame2, AudioFrames &frame3);
float GetGain(bool isAboveThresh);
void CombinedAudioPublisher(zenoh::Publisher &zAudioPub,zenoh::Publisher &zdBFSPub,zenoh::Session &zSession);

//Loudest Microphone selection
void LoudestMicrophone(zenoh::Publisher &zPublisher);

int main (void)
{
    //===============================================
    //  Logging Init
    //===============================================
    openlog("multicamera", LOG_PID | LOG_CONS, LOG_USER);
    syslog(LOG_INFO,"AV Mixer Loaded.");
    
    //===============================================
    //  Zenoh Init
    //===============================================
    //Configure Zenoh
    zenoh::init_log_from_env_or("error");
    zenoh::Config config=zenoh::Config::create_default();
    auto session=zenoh::Session::open(std::move(config));

    //===============================================
    //  Zenoh Topics
    //===============================================

    //Register Subscriber Notifications
    //Audio Frame Notificatiosn
    auto audioSub1=session.declare_subscriber(zenoh::KeyExpr("audio/1/frames"),&AudioFrame1Notif,&OnDrop);
    auto audioSub2=session.declare_subscriber(zenoh::KeyExpr("audio/2/frames"),&AudioFrame2Notif,&OnDrop);
    auto audioSub3=session.declare_subscriber(zenoh::KeyExpr("audio/3/frames"),&AudioFrame3Notif,&OnDrop);
    //Audio Volume Notifications
    auto dbfsSub1=session.declare_subscriber(zenoh::KeyExpr("audio/1/dbfs"),&Dbfs1Notif,&OnDrop);
    auto dbfsSub2=session.declare_subscriber(zenoh::KeyExpr("audio/2/dbfs"),&Dbfs2Notif,&OnDrop);
    auto dbfsSub3=session.declare_subscriber(zenoh::KeyExpr("audio/3/dbfs"),&Dbfs3Notif,&OnDrop);
    //Heatbeat Notifications
    auto heartBeat1Sub=session.liveliness_declare_subscriber(zenoh::KeyExpr("heartbeat/1"),&HeartBeat1,zenoh::closures::none);
    auto heartBeat2Sub=session.liveliness_declare_subscriber(zenoh::KeyExpr("heartbeat/2"),&HeartBeat2,zenoh::closures::none);
    auto heartBeat3Sub=session.liveliness_declare_subscriber(zenoh::KeyExpr("heartbeat/3"),&HeartBeat3,zenoh::closures::none);

    //Publisher for Combined Audio
    auto combinedAudioPub=session.declare_publisher(zenoh::KeyExpr("combinedAudioFrames"));
    auto combinedDbfsPub=session.declare_publisher(zenoh::KeyExpr("combinedDbfs"));
    //Selected Microphone
    auto selectedMicrophonePub=session.declare_publisher(zenoh::KeyExpr("selectedMicrophone"));

    //SysLogs Distributed Loggin
    gSysLogPub.emplace(session.declare_publisher(zenoh::KeyExpr("syslogs")));
    auto sysLogsSub=session.declare_subscriber(zenoh::KeyExpr("syslogs"),&SysLogsNotif,&OnDrop);

    //===============================================
    //  Configuring Telemetry Logging
    //===============================================
    std::string questDbConf="tcp::addr=127.0.0.1:9009";

    try
    {
        qdbLineSender.emplace(questdb::ingress::line_sender::from_conf(questDbConf));
        std::cout<<"[Info][QuestDB] Quest DB Sucessfully connected"<<std::endl;
    }
    catch(const std::exception& e)
    {
        std::cerr<<"[Error][QuestDB] " << e.what() << std::endl;
    }
   


    //This is to handle Ctrl+c operations for graceful exit. 
    std::signal(SIGINT,SignalHandler);

    //Initialize Log File
    

    //Creating threads for regular software coponnets. 
    std::thread thCombinedAudioPublisher(CombinedAudioPublisher,std::ref(combinedAudioPub),std::ref(combinedDbfsPub),std::ref(session)); //Publishing the combined audio stream
    std::thread thMicrophoneSelector(LoudestMicrophone,std::ref(selectedMicrophonePub)); //Publishing the loudest microphone

    while(true&&!isSigInt.load())
    {
        if(qdbLineSender.has_value())
        {
            using namespace questdb::ingress::literals;

            try
            {
                auto buffer1=qdbLineSender->new_buffer();
                auto buffer2=qdbLineSender->new_buffer();
                auto buffer3=qdbLineSender->new_buffer();

                buffer1.table("av_mixer_audio1_metrics"_tn)
                .column("audio1_latency"_cn,g_telem.audio1Latency.load())
                .column("audio1_buffer"_cn,g_telem.audioBuffLen1.load())
                .at(questdb::ingress::timestamp_micros::now());

                buffer2.table("av_mixer_audio2_metrics"_tn)
                .column("audio2_latency"_cn,g_telem.audio2Latency.load())
                .column("audio2_buffer"_cn,g_telem.audioBuffLen2.load())
                .at(questdb::ingress::timestamp_micros::now());

                buffer3.table("av_mixer_audio3_metrics"_tn)
                .column("audio3_latency"_cn,g_telem.audio3Latency.load())
                .column("audio3_buffer"_cn,g_telem.audioBuffLen3.load())
                .at(questdb::ingress::timestamp_micros::now());

                qdbLineSender->flush(buffer1);
                qdbLineSender->flush(buffer2);
                qdbLineSender->flush(buffer3);
            }
            catch(const std::exception& e)
            {
                std::cerr << e.what() << '\n';
            }
            
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    std::cout<<"CTRL+C has been pressed! Gracefully exiting."<<std::endl;


    
    //Close the publisher thread
    if(thCombinedAudioPublisher.joinable())
    {
        thCombinedAudioPublisher.join();
    }

    if(thMicrophoneSelector.joinable())
    {
        thMicrophoneSelector.join();
    }

    closelog();
    return 0;
}

//=========================================
//  AUDIO FRAME NOTIFICATION FUNCTIONS
//=========================================

void AudioFrame1Notif(const zenoh::Sample &sample)
{
    auto recvTimestamp=sample.get_timestamp();
    uint64_t frameRecvTs=get_current_ntp64();
    if(recvTimestamp.has_value())
    {
        frameRecvTs=recvTimestamp.value().get_time();
        //Store the audio 1 timestamp for combined latency calculation. 
        g_telem.audio1TimeStamp.store(frameRecvTs);
        uint64_t now=get_current_ntp64();

        uint64_t diff=now-frameRecvTs;

        double diff_ms = (static_cast<double>(diff) * 1000.0) / (1ULL << 32);

        {
            using namespace std;
            g_telem.audio1Latency.store(diff_ms);
        }
    }

    // Extract the audio frame. 
    std::vector<float> recvAudioFrame=zenoh::ext::deserialize<std::vector<float>>(sample.get_payload());
   
    //Check if SPSC Queue has capacity before pushing into queue. 
    if(audioFrames[0].audioFrame.size()<audioFrames[0].audioFrame.capacity())
    {
        //Add the audio frame to the queue
        audioFrames[0].audioFrame.push({recvAudioFrame,frameRecvTs});
    }
}
void AudioFrame2Notif(const zenoh::Sample &sample)
{
    auto recvTimestamp=sample.get_timestamp();
    uint64_t frameRecvTs=get_current_ntp64();
    if(recvTimestamp.has_value())
    {
        frameRecvTs=recvTimestamp.value().get_time();
        uint64_t now=get_current_ntp64();

        uint64_t diff=now-frameRecvTs;

        double diff_ms = (static_cast<double>(diff) * 1000.0) / (1ULL << 32);

        {
            using namespace std;
            g_telem.audio2Latency.store(diff_ms);
        }
    }

    // Extract the audio frame. 
    std::vector<float> recvAudioFrame=zenoh::ext::deserialize<std::vector<float>>(sample.get_payload());

    //Check if SPSC Queue has capacity before pushing into queue. 
    if(audioFrames[1].audioFrame.size()<audioFrames[1].audioFrame.capacity())
    {
        //Add the audio frame to the queue
        audioFrames[1].audioFrame.push({recvAudioFrame,frameRecvTs});
    }
}
void AudioFrame3Notif(const zenoh::Sample &sample)
{
    auto recvTimestamp=sample.get_timestamp();
    uint64_t frameRecvTs=get_current_ntp64();
    if(recvTimestamp.has_value())
    {
        frameRecvTs=recvTimestamp.value().get_time();
        uint64_t now=get_current_ntp64();

        uint64_t diff=now-frameRecvTs;

        double diff_ms = (static_cast<double>(diff) * 1000.0) / (1ULL << 32);

        {
            using namespace std;
            g_telem.audio3Latency.store(diff_ms);
        }
    }

    // Extract the audio frame. 
    std::vector<float> recvAudioFrame=zenoh::ext::deserialize<std::vector<float>>(sample.get_payload());

    //Check if SPSC Queue has capacity before pushing into queue. 
    if(audioFrames[2].audioFrame.size()<audioFrames[2].audioFrame.capacity())
    {
        //Add the audio frame to the queue
        audioFrames[2].audioFrame.push({recvAudioFrame,frameRecvTs});
    }
}

//=========================================
//  LOUDNESS NOTIFICATION FUNCTIONS
//=========================================

void Dbfs1Notif(const zenoh::Sample &sample)
{
    float dbfsVolume=zenoh::ext::deserialize<float>(sample.get_payload());
    audioFrames[0].loudness.store(dbfsVolume);
    dbfsVolume>VOLUME_THRESH?audioFrames[0].isLoudnessThresh.store(true):audioFrames[0].isLoudnessThresh.store(false);


}
void Dbfs2Notif(const zenoh::Sample &sample)
{
    float dbfsVolume=zenoh::ext::deserialize<float>(sample.get_payload());
    audioFrames[1].loudness.store(dbfsVolume);
    dbfsVolume>VOLUME_THRESH?audioFrames[1].isLoudnessThresh.store(true):audioFrames[1].isLoudnessThresh.store(false);
}

void Dbfs3Notif(const zenoh::Sample &sample)
{
    float dbfsVolume=zenoh::ext::deserialize<float>(sample.get_payload());
    audioFrames[2].loudness.store(dbfsVolume);
    dbfsVolume>VOLUME_THRESH?audioFrames[2].isLoudnessThresh.store(true):audioFrames[2].isLoudnessThresh.store(false);
}

void SysLogsNotif(const zenoh::Sample &sample)
{
    std::string logMsg=sample.get_payload().as_string();
    syslog(LOG_INFO,logMsg.c_str());
}

//=========================================
//  HEARTBEAT NOTIFICATION FUNCTIONS
//=========================================

void HeartBeat1(const zenoh::Sample &sample)
{
    if(qdbLineSender.has_value())
    {
        using namespace questdb::ingress::literals;
        auto &sender=qdbLineSender.value();
        auto buffer=sender.new_buffer();

        if(sample.get_kind()==Z_SAMPLE_KIND_DELETE)
        {
            //The publisher device has disconnected.
            audioFrames[0].isLoudnessThresh.store(false); //Reset the threshold flag
            audioFrames[0].loudness.store(-100.0); //Set to minimum loudness.

            if(gSysLogPub.has_value())
            {
                std::stringstream ss;
                ss<<get_timestamp()<<" | "<<"[Info] Camera 1 Disconneced.";
                gSysLogPub->put(zenoh::ext::serialize(ss.str()));
            }

            buffer.table("av_mixer_heartbeat"_tn)
            .symbol("measurement"_cn,"heartbeat")
            .column("CameraId",(int64_t)1)
            .column("IsConnected",false)
            .at(questdb::ingress::timestamp_micros::now());
        }
        if(sample.get_kind()==Z_SAMPLE_KIND_PUT)
        {
            if(gSysLogPub.has_value())
            {
                std::stringstream ss;
                ss<<get_timestamp()<<" | "<<"[Info] Camera 1 Connected.";
                gSysLogPub->put(zenoh::ext::serialize(ss.str()));
            }

            buffer.table("av_mixer_heartbeat"_tn)
            .symbol("measurement"_cn,"heartbeat")
            .column("CameraId",(int64_t)1)
            .column("IsConnected",true)
            .at(questdb::ingress::timestamp_micros::now());
        }

        sender.flush(buffer);
    }
}
void HeartBeat2(const zenoh::Sample &sample)
{
    if(qdbLineSender.has_value())
    {
        using namespace questdb::ingress::literals;
        auto &sender=qdbLineSender.value();
        auto buffer=sender.new_buffer();

        if(sample.get_kind()==Z_SAMPLE_KIND_DELETE)
        {
            //The publisher device has disconnected.
            audioFrames[1].isLoudnessThresh.store(false); //Reset the threshold flag
            audioFrames[1].loudness.store(-100.0); //Set to minimum loudness.

            if(gSysLogPub.has_value())
            {
                std::stringstream ss;
                ss<<get_timestamp()<<" | "<<"[Info] Camera 2 Disconnected.";
                gSysLogPub->put(zenoh::ext::serialize(ss.str()));
            }

            buffer.table("av_mixer_heartbeat"_tn)
            .symbol("measurement"_cn,"heartbeat")
            .column("CameraId",(int64_t)2)
            .column("IsConnected",false)
            .at(questdb::ingress::timestamp_micros::now());
        }

        if(sample.get_kind()==Z_SAMPLE_KIND_PUT)
        {
            if(gSysLogPub.has_value())
            {
                std::stringstream ss;
                ss<<get_timestamp()<<" | "<<"[Info] Camera 2 Connected.";
                gSysLogPub->put(zenoh::ext::serialize(ss.str()));
            }

            buffer.table("av_mixer_heartbeat"_tn)
            .symbol("measurement"_cn,"heartbeat")
            .column("CameraId",(int64_t)2)
            .column("IsConnected",true)
            .at(questdb::ingress::timestamp_micros::now());
        }
        sender.flush(buffer);
    }

}

void HeartBeat3(const zenoh::Sample &sample)
{
    if(qdbLineSender.has_value())
    {
        using namespace questdb::ingress::literals;
        auto &sender=qdbLineSender.value();
        auto buffer=sender.new_buffer();

        if(sample.get_kind()==Z_SAMPLE_KIND_DELETE)
        {
            //The publisher device has disconnected.
            audioFrames[2].isLoudnessThresh.store(false); //Reset the threshold flag
            audioFrames[2].loudness.store(-100.0); //Set to minimum loudness.

            if(gSysLogPub.has_value())
            {
                std::stringstream ss;
                ss<<get_timestamp()<<" | "<<"[Info] Camera 3 Disconnected.";
                gSysLogPub->put(zenoh::ext::serialize(ss.str()));
            }

            buffer.table("av_mixer_heartbeat"_tn)
            .symbol("measurement"_cn,"heartbeat")
            .column("CameraId",(int64_t)3)
            .column("IsConnected",false)
            .at(questdb::ingress::timestamp_micros::now());
        }
        if(sample.get_kind()==Z_SAMPLE_KIND_PUT)
        {
            if(gSysLogPub.has_value())
            {
                std::stringstream ss;
                ss<<get_timestamp()<<" | "<<"[Info] Camera 3 Connected.";
                gSysLogPub->put(zenoh::ext::serialize(ss.str()));
            }

            buffer.table("av_mixer_heartbeat"_tn)
            .symbol("measurement"_cn,"heartbeat")
            .column("CameraId",(int64_t)3)
            .column("IsConnected",true)
            .at(questdb::ingress::timestamp_micros::now());
        }
        sender.flush(buffer);
    }
    
}

uint64_t get_current_ntp64()
{
    auto now = std::chrono::system_clock::now().time_since_epoch();
    uint64_t secs = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    auto subseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(
        now % std::chrono::seconds(1)).count();
    uint64_t fraction = (subseconds * (1ULL << 32)) / 1'000'000'000;
    return (secs << 32) | (fraction & 0xFFFFFFFF);
}

void SignalHandler(int signal)
{
    isSigInt.store(true);
}

void OnDrop()
{
    std::cout<<"connection dropped"<<std::endl;
}

std::vector<float> ProcessAudioFrame(AudioFrames &frame1, AudioFrames &frame2, AudioFrames &frame3)
{
   

    // If all queues are empty, return an empty vector
    // if (frame1.audioFrame.size()<MINIMUM_BUFFER && frame2.audioFrame.size()<MINIMUM_BUFFER && frame3.audioFrame.size()<MINIMUM_BUFFER)
    // {
    //     return {};
    // }

    g_telem.audioBuffLen1.store(frame1.audioFrame.size()*AUDIO_FRAME_SIZE);
    g_telem.audioBuffLen2.store(frame2.audioFrame.size()*AUDIO_FRAME_SIZE);
    g_telem.audioBuffLen3.store(frame3.audioFrame.size()*AUDIO_FRAME_SIZE);

    // Peak at the front of each queue
    auto* f1=frame1.audioFrame.front();
    auto* f2=frame2.audioFrame.front();
    auto* f3=frame3.audioFrame.front();

    std::vector<float> v1;
    std::vector<float> v2;
    std::vector<float> v3;

    // Define a synchronization tolerance window 
    // 0.5ms tolerence
    const uint64_t TOLERANCE_TICKS = 2147484;

    // Extract timestamps, default to uint64_max if queue is empty
    uint64_t t1=f1? f1->timeStamp: UINT64_MAX;
    uint64_t t2=f2?f2->timeStamp:UINT64_MAX;
    uint64_t t3 = f3?f3->timeStamp : UINT64_MAX;


    uint64_t targetTimeStamp=std::min({t1,t2,t3});

    uint8_t activeStreams=0;

    if(f1&&t1<=targetTimeStamp+TOLERANCE_TICKS)
    {
        v1=f1->audioFrame;
        frame1.audioFrame.pop();
        activeStreams++;
    }

    if(f2&&t2<=targetTimeStamp+TOLERANCE_TICKS)
    {
        v2=f2->audioFrame;
        frame2.audioFrame.pop();
        activeStreams++;
    }

    if(f3&&t3<=targetTimeStamp+TOLERANCE_TICKS)
    {
        v3=f3->audioFrame;
        frame3.audioFrame.pop();
        activeStreams++;
    }

    // Determine the size of the largest audio block
    size_t nSamples = std::max({v1.size(), v2.size(), v3.size()});
    if(nSamples==0) return {};
    std::vector<float> result(nSamples, 0.0f);

    // Calculating the normalisation factor for multiple streams
    const float normFactor = 1.0f / std::sqrt(activeStreams);

    // Cache the respective gains for this processing batch
    float gain1 = GetGain(frame1.isLoudnessThresh.load());
    float gain2 = GetGain(frame2.isLoudnessThresh.load());
    float gain3 = GetGain(frame3.isLoudnessThresh.load());

    // Process the blocks element-by-element
    for (size_t i = 0; i < nSamples; ++i)
    {
        float combinedVal = 0.0f;

        if (i < v1.size()) combinedVal += v1[i]*gain1;
        if (i < v2.size()) combinedVal += v2[i]*gain2;
        if (i < v3.size()) combinedVal += v3[i]*gain3;

        // Normalizing the audio sample and applying soft clipping
        result[i] = fastSoftClip(combinedVal * normFactor);
        
    }

    return result;
}

float GetGain(bool isAboveThresh)
{
    return isAboveThresh==true?FULL_VOLUME:REDUCED_VOLUME;
}

// Custom source node context for feeding buffer data into miniaudio
struct FrameSourceNode {
    ma_node_base base;
    const float* pBuffer;
    size_t size;
    size_t cursor;
};

static void frame_source_node_process(
    ma_node* pNode,
    const float** /*ppFramesIn*/,
    ma_uint32* pFrameCountIn,
    float** ppFramesOut,
    ma_uint32* pFrameCountOut)
{
    auto* srcNode = reinterpret_cast<FrameSourceNode*>(pNode);
    float* pOut = ppFramesOut[0];
    ma_uint32 framesToRead = *pFrameCountOut;

    ma_uint32 available = (srcNode->cursor < srcNode->size) 
                          ? static_cast<ma_uint32>(srcNode->size - srcNode->cursor) 
                          : 0;
    ma_uint32 framesCopied = std::min(framesToRead, available);

    if (framesCopied > 0 && srcNode->pBuffer) {
        std::memcpy(pOut, srcNode->pBuffer + srcNode->cursor, framesCopied * sizeof(float));
        srcNode->cursor += framesCopied;
    }

    if (framesCopied < framesToRead) {
        std::fill(pOut + framesCopied, pOut + framesToRead, 0.0f);
    }

    if (pFrameCountIn) *pFrameCountIn = 0;
    *pFrameCountOut = framesToRead;
}

static ma_node_vtable g_frame_source_vtable = {
    frame_source_node_process,
    nullptr,
    0, // 0 input buses (source node)
    1, // 1 output bus
    0
};

std::vector<float> ProcessAudioFrameWithNodeGraph(AudioFrames &frame1, AudioFrames &frame2, AudioFrames &frame3)
{
    g_telem.audioBuffLen1.store(frame1.audioFrame.size() * AUDIO_FRAME_SIZE);
    g_telem.audioBuffLen2.store(frame2.audioFrame.size() * AUDIO_FRAME_SIZE);
    g_telem.audioBuffLen3.store(frame3.audioFrame.size() * AUDIO_FRAME_SIZE);

    // Peak at the front of each queue
    auto* f1 = frame1.audioFrame.front();
    auto* f2 = frame2.audioFrame.front();
    auto* f3 = frame3.audioFrame.front();

    std::vector<float> v1;
    std::vector<float> v2;
    std::vector<float> v3;

    // Define a synchronization tolerance window (0.5ms tolerance)
    const uint64_t TOLERANCE_TICKS = 2147484;

    uint64_t t1 = f1 ? f1->timeStamp : UINT64_MAX;
    uint64_t t2 = f2 ? f2->timeStamp : UINT64_MAX;
    uint64_t t3 = f3 ? f3->timeStamp : UINT64_MAX;

    uint64_t targetTimeStamp = std::min({t1, t2, t3});
    uint8_t activeStreams = 0;

    if (f1 && t1 <= targetTimeStamp + TOLERANCE_TICKS)
    {
        v1 = f1->audioFrame;
        frame1.audioFrame.pop();
        activeStreams++;
    }

    if (f2 && t2 <= targetTimeStamp + TOLERANCE_TICKS)
    {
        v2 = f2->audioFrame;
        frame2.audioFrame.pop();
        activeStreams++;
    }

    if (f3 && t3 <= targetTimeStamp + TOLERANCE_TICKS)
    {
        v3 = f3->audioFrame;
        frame3.audioFrame.pop();
        activeStreams++;
    }

    size_t nSamples = std::max({v1.size(), v2.size(), v3.size()});
    if (nSamples == 0) return {};

    // 1 channel (mono)
    ma_node_graph_config graphConfig = ma_node_graph_config_init(1);
    ma_node_graph nodeGraph;
    if (ma_node_graph_init(&graphConfig, nullptr, &nodeGraph) != MA_SUCCESS) {
        return {};
    }

    ma_node* endpoint = ma_node_graph_get_endpoint(&nodeGraph);
    const float normFactor = 1.0f / std::sqrt(static_cast<float>(activeStreams));

    ma_uint32 outChannels = 1;
    ma_node_config nodeConfig = ma_node_config_init();
    nodeConfig.vtable = &g_frame_source_vtable;
    nodeConfig.pOutputChannels = &outChannels;

    // Node 1
    FrameSourceNode srcNode1{};
    srcNode1.pBuffer = v1.data();
    srcNode1.size = v1.size();
    srcNode1.cursor = 0;
    ma_node_init(&nodeGraph, &nodeConfig, nullptr, &srcNode1.base);
    ma_node_set_output_bus_volume(&srcNode1.base, 0, GetGain(frame1.isLoudnessThresh.load()) * normFactor);
    ma_node_attach_output_bus(&srcNode1.base, 0, endpoint, 0);

    // Node 2
    FrameSourceNode srcNode2{};
    srcNode2.pBuffer = v2.data();
    srcNode2.size = v2.size();
    srcNode2.cursor = 0;
    ma_node_init(&nodeGraph, &nodeConfig, nullptr, &srcNode2.base);
    ma_node_set_output_bus_volume(&srcNode2.base, 0, GetGain(frame2.isLoudnessThresh.load()) * normFactor);
    ma_node_attach_output_bus(&srcNode2.base, 0, endpoint, 0);

    // Node 3
    FrameSourceNode srcNode3{};
    srcNode3.pBuffer = v3.data();
    srcNode3.size = v3.size();
    srcNode3.cursor = 0;
    ma_node_init(&nodeGraph, &nodeConfig, nullptr, &srcNode3.base);
    ma_node_set_output_bus_volume(&srcNode3.base, 0, GetGain(frame3.isLoudnessThresh.load()) * normFactor);
    ma_node_attach_output_bus(&srcNode3.base, 0, endpoint, 0);

    // Read combined output from the node graph
    std::vector<float> result(nSamples, 0.0f);
    ma_uint64 framesRead = 0;
    ma_node_graph_read_pcm_frames(&nodeGraph, result.data(), nSamples, &framesRead);

    // Apply fast soft clipping
    for (size_t i = 0; i < nSamples; ++i) {
        result[i] = fastSoftClip(result[i]);
    }

    // Clean up
    ma_node_uninit(&srcNode1.base, nullptr);
    ma_node_uninit(&srcNode2.base, nullptr);
    ma_node_uninit(&srcNode3.base, nullptr);
    ma_node_graph_uninit(&nodeGraph, nullptr);

    return result;
}

void CombinedAudioPublisher(zenoh::Publisher &zAudioPub,zenoh::Publisher &zdBFSPub,zenoh::Session &zSession)
{

     using namespace std::chrono;

    // e.g. 960 samples at 48kHz = 20ms per block
    constexpr auto blockDuration = milliseconds(10);

    auto nextDeadline = steady_clock::now();

    while (!isSigInt.load())
    {

        nextDeadline += blockDuration;

        //Obtaining new timestamp
        auto zTimestamp=zSession.new_timestamp(); 
        zenoh::Publisher::PutOptions opts=zenoh::Publisher::PutOptions::create_default();
        opts.timestamp=zTimestamp;

        //Obtain the comined audio frame. 
        std::vector<float> cmbAudioFrame=ProcessAudioFrameWithNodeGraph(audioFrames[0],audioFrames[1],audioFrames[2]);

        if (!cmbAudioFrame.empty())
        {
            rnnoise_process_frame(st, cmbAudioFrame.data(), cmbAudioFrame.data());
        }

        float sumSquares=0.0f;
        for(int16_t i=0;i<cmbAudioFrame.size();i++)
        {
            sumSquares+=cmbAudioFrame[i]*cmbAudioFrame[i];
        }
        float dBFS=20.0*std::log10(std::sqrt(sumSquares/cmbAudioFrame.size()));

        /*Assembling the payload with the audioframe vector<float32) and timestamp <uint64_t> and audio1Timestamp <uint64_t>*/

        std::vector<uint8_t> payload(sizeof(uint64_t)+cmbAudioFrame.size()*sizeof(float));
        uint64_t audio1Ts=g_telem.audio1TimeStamp.load();
        std::memcpy(payload.data(),&audio1Ts,sizeof(uint64_t));
        std::memcpy(payload.data()+sizeof(uint64_t),cmbAudioFrame.data(),cmbAudioFrame.size()*sizeof(float));

        //Publish frame to stream
        if(!cmbAudioFrame.empty())
        {
            zAudioPub.put(zenoh::Bytes(std::move(payload)),std::move(opts));
            zdBFSPub.put(zenoh::ext::serialize(dBFS));
        }

        std::this_thread::sleep_until(nextDeadline);
    }
}

void LoudestMicrophone(zenoh::Publisher &zPublisher)
{
    while (!isSigInt.load())
    {
        std::array<float,3> micLoudnessVals={
            audioFrames[0].loudness.load(),
            audioFrames[1].loudness.load(),
            audioFrames[2].loudness.load()
        };

        std::array<uint8_t,3> indices={0,1,2};

        //Sorting out the indices list based on the microphone loudness values.
        std::sort(indices.begin(),indices.end(), [&](int a,int b)
        {
            return micLoudnessVals[a] > micLoudnessVals [b];
        });

        //Obtaining loudest microphone
        uint8_t micIdx=indices[0];
       

        //Obtaining Hysterisis
        float hysterisis=abs(micLoudnessVals[indices[0]]-micLoudnessVals[indices[1]]);

        if(micIdx!=prevMicIdx.load())
        {
            if(hysterisis>HYSTERESIS_MARGIN)
            {
                //If the difference between the loudness is greater than the 
                //  hysterisis margin, then publish the index.
                micIdx+=1;
                zPublisher.put(zenoh::ext::serialize(static_cast<int>(micIdx)));

                //Plublish to logs that the microphone has switched.
                if(gSysLogPub.has_value())
                {
                    std::stringstream ss;
                    ss<<get_timestamp()<<" | "<<"[Info] Loudest Microphone changed from "<<
                    static_cast<int>(prevMicIdx.load())<<" to "<<static_cast<int>(micIdx)<<" ."<<std::endl;

                    gSysLogPub->put(zenoh::ext::serialize(ss.str()));
                }
                
                //Reset and store old configuration. 
                micIdx-=1;
                prevMicIdx.store(micIdx);  
            }
            
        }
        
        if(qdbLineSender.has_value())
        {
            using namespace questdb::ingress::literals;

            auto &sender=qdbLineSender.value();

            auto buffer=sender.new_buffer();

            buffer.table("av_mixer_microphone_switchiing"_tn)
            .symbol("measurement"_cn,"loudest_microphone")
            .column("mic1_dBFS"_cn,(double)micLoudnessVals[0])
            .column("mic2_dBFS"_cn,(double)micLoudnessVals[1])
            .column("mic3_dBFS"_cn,(double)micLoudnessVals[2])
            .column("mic1_isThresh"_cn,audioFrames[0].isLoudnessThresh.load())
            .column("mic2_isThresh"_cn,audioFrames[1].isLoudnessThresh.load())
            .column("mic3_isThresh"_cn,audioFrames[2].isLoudnessThresh.load())
            .column("hysterisis"_cn,(double)hysterisis)
            .column("selectedMic"_cn,(int64_t)prevMicIdx.load())
            .at(questdb::ingress::timestamp_micros::now());
            sender.flush(buffer);
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}
