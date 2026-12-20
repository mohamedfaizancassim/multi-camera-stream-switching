#include <iostream>
#include <zenoh.hxx>
#include <chrono>
#include <cstdint>
#include <atomic>
#include <csignal>
#include <fstream>
#include <thread>
#include<cmath>
#include <mutex>
#include <queue>
#include <array>
#include <algorithm>
#include <vector>

#define FULL_VOLUME 1
#define REDUCED_VOLUME 0.5
#define VOLUME_THRESH -30

struct telemetry
{
    std::atomic<double> audio1Latency;
    std::atomic<double> audio2Latency;
    std::atomic<double> audio3Latency;
} g_telem;

struct AudioFrames
{
    std::mutex audioFrameMtx;
    std::queue<std::vector<float>> audioFrame;
    std::atomic<bool> isLoudnessThresh{false};
    std::atomic<float> loudness{0.0f};
}audioFrames[3]; 



// Performs fast soft cliping to keep float between [-1.0,1.0]
inline float fastSoftClip(float x) noexcept
{
    return x/(1.0f+std::fabs(x));
}


std::atomic<bool> isSigInt{false};
const char * logFileName="zenoh_log_bRaspberryPi.csv"; //Filename for log file.


// Notification Functions
void AudioFrame1Notif(const zenoh::Sample &sample);
void Dbfs1Notif(const zenoh::Sample &sample);

void AudioFrame2Notif(const zenoh::Sample &sample);
void Dbfs2Notif(const zenoh::Sample &sample);

void AudioFrame3Notif(const zenoh::Sample &sample);
void Dbfs3Notif(const zenoh::Sample &sample);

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
float GetGain(bool isAboveThresh);
void CombinedAudioPublisher(zenoh::Publisher &zPublisher);

int main (void)
{
    //Configure Zenoh
    zenoh::init_log_from_env_or("error");
    zenoh::Config config=zenoh::Config::create_default();
    auto session=zenoh::Session::open(std::move(config));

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

    //This is to handle Ctrl+c operations for graceful exit. 
    std::signal(SIGINT,SignalHandler);

    //Initialize Log File
    std::fstream logFile(logFileName,std::ios::out|std::ios::trunc);
    logFile<<"Video Latency (ms),Audio Latency (ms),Audio Visual Drif (ms)"<<std::endl;

    std::thread thCombinedAudioPublisher(CombinedAudioPublisher,std::ref(combinedAudioPub));

    while(true&&!isSigInt.load())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
    }

    std::cout<<"CTRL+C has been pressed! Gracefully exiting."<<std::endl;

    //write the logs to file
    logFile.close();
    
    //Close the publisher thread
    if(thCombinedAudioPublisher.joinable())
    {
        thCombinedAudioPublisher.join();
    }

    return 0;
}

void AudioFrame1Notif(const zenoh::Sample &sample)
{
    auto recvTimestamp=sample.get_timestamp();
    if(recvTimestamp.has_value())
    {
        uint64_t frameRecvTs=recvTimestamp.value().get_time();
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
    //Lock the respective frame queue
    audioFrames[0].audioFrameMtx.lock();
    //Add the audio frame to the queue
    audioFrames[0].audioFrame.push(recvAudioFrame);
    //Unlock respective frame queue
    audioFrames[0].audioFrameMtx.unlock();

}
void AudioFrame2Notif(const zenoh::Sample &sample)
{
    auto recvTimestamp=sample.get_timestamp();
    if(recvTimestamp.has_value())
    {
        uint64_t frameRecvTs=recvTimestamp.value().get_time();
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
    //Lock the respective frame queue
    audioFrames[1].audioFrameMtx.lock();
    //Add the audio frame to the queue
    audioFrames[1].audioFrame.push(recvAudioFrame);
    //Unlock respective frame queue
    audioFrames[1].audioFrameMtx.unlock();
}
void AudioFrame3Notif(const zenoh::Sample &sample)
{
    auto recvTimestamp=sample.get_timestamp();
    if(recvTimestamp.has_value())
    {
        uint64_t frameRecvTs=recvTimestamp.value().get_time();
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
    //Lock the respective frame queue
    audioFrames[2].audioFrameMtx.lock();
    //Add the audio frame to the queue
    audioFrames[2].audioFrame.push(recvAudioFrame);
    //Unlock respective frame queue
    audioFrames[2].audioFrameMtx.unlock();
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

void HeartBeat1(const zenoh::Sample &sample)
{
    if(sample.get_kind()==Z_SAMPLE_KIND_PUT)
    {
        //The publisher device has disconnected.
        audioFrames[0].isLoudnessThresh.store(false); //Reset the threshold flag
        audioFrames[0].loudness.store(-60); //Set to minimum loudness. 
    }
}
void HeartBeat2(const zenoh::Sample &sample)
{
    if(sample.get_kind()==Z_SAMPLE_KIND_PUT)
    {
        //The publisher device has disconnected.
        audioFrames[0].isLoudnessThresh.store(false); //Reset the threshold flag
        audioFrames[0].loudness.store(-60); //Set to minimum loudness. 
    }
}

void HeartBeat3(const zenoh::Sample &sample)
{
    if(sample.get_kind()==Z_SAMPLE_KIND_PUT)
    {
        //The publisher device has disconnected.
        audioFrames[0].isLoudnessThresh.store(false); //Reset the threshold flag
        audioFrames[0].loudness.store(-60); //Set to minimum loudness. 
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
    // Locking the 3 queues safely
    std::lock_guard<std::mutex> lgFrame1(frame1.audioFrameMtx);
    std::lock_guard<std::mutex> lgFrame2(frame2.audioFrameMtx);
    std::lock_guard<std::mutex> lgFrame3(frame3.audioFrameMtx);

    // If all queues are empty, return an empty vector
    if (frame1.audioFrame.empty() && frame2.audioFrame.empty() && frame3.audioFrame.empty())
    {
        return {};
    }

    // Extract the front vector chunks from each queue (if available)
    std::vector<float> v1 = !frame1.audioFrame.empty() ? std::move(frame1.audioFrame.front()) : std::vector<float>();
    if (!frame1.audioFrame.empty()) frame1.audioFrame.pop();

    std::vector<float> v2 = !frame2.audioFrame.empty() ? std::move(frame2.audioFrame.front()) : std::vector<float>();
    if (!frame2.audioFrame.empty()) frame2.audioFrame.pop();

    std::vector<float> v3 = !frame3.audioFrame.empty() ? std::move(frame3.audioFrame.front()) : std::vector<float>();
    if (!frame3.audioFrame.empty()) frame3.audioFrame.pop();

    // Determine the size of the largest audio block
    size_t nSamples = std::max({v1.size(), v2.size(), v3.size()});
    std::vector<float> result(nSamples, 0.0f);

    // Calculating the normalisation factor for multiple streams
    const float normFactor = 1.0f / std::sqrt(3.0f);

    // Cache the respective gains for this processing batch
    float gain1 = GetGain(frame1.isLoudnessThresh.load());
    float gain2 = GetGain(frame2.isLoudnessThresh.load());
    float gain3 = GetGain(frame3.isLoudnessThresh.load());

    // Process the blocks element-by-element
    for (size_t i = 0; i < nSamples; ++i)
    {
        float combinedVal = 0.0f;

        if (i < v1.size()) combinedVal += v1[i] * gain1;
        if (i < v2.size()) combinedVal += v2[i] * gain2;
        if (i < v3.size()) combinedVal += v3[i] * gain3;

        // Normalizing the audio sample and applying soft clipping
        result[i] = fastSoftClip(combinedVal * normFactor);
    }
    
    return result;
}

float GetGain(bool isAboveThresh)
{
    return isAboveThresh==true?FULL_VOLUME:REDUCED_VOLUME;
}

void CombinedAudioPublisher(zenoh::Publisher &zPublisher)
{
    while (true&&!isSigInt.load())
    {
        //Obtain the comined audio frame. 
        std::vector<float> cmbAudioFrame=ProcessAudioFrame(audioFrames[0],audioFrames[1],audioFrames[2]);
        //Publish frame to stream
        if(cmbAudioFrame.size()>0)
        {
            zPublisher.put(zenoh::ext::serialize(cmbAudioFrame));
        }
    }
}
