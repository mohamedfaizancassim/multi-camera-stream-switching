#include <iostream>
#include <zenoh.hxx>
#include <chrono>
#include <cstdint>
#include <atomic>
#include <csignal>
#include <fstream>
#include <thread>



struct telemetry
{
    std::atomic<double> videoLatency;
    std::atomic<double> audioLatency;
    std::atomic<double> avDrift;
} g_telem;


std::atomic<bool> isSigInt{false};
const char * logFileName="zenoh_log_bRaspberryPi.csv"; //Filename for log file. 


void VidFrameNotification(const zenoh::Sample &sample);
void AudioFrameNotification(const zenoh::Sample &sample);
void DbfsNotification(const zenoh::Sample &sample);
void AvDriftNotification(const zenoh::Sample &sample);


uint64_t get_current_ntp64(); //Obtaining current NTP Time. 
void SignalHandler(int signal); //Signal handler
void OnDrop(); //Zenoh connection drop handler. 

int main (void)
{
    //Configure Zenoh
    zenoh::init_log_from_env_or("error");
    zenoh::Config config=zenoh::Config::create_default();
    auto session=zenoh::Session::open(std::move(config));

    //Register Subscriber Notifications
    auto vidSub=session.declare_subscriber(zenoh::KeyExpr("video/1/frames"),&VidFrameNotification,&OnDrop);
    auto audioSub=session.declare_subscriber(zenoh::KeyExpr("audio/1/frame"),&AudioFrameNotification,&OnDrop);
    //auto dbfsSub=session.declare_subscriber(zenoh::KeyExpr("audio/1/dbfs"),&DbfsNotification,&OnDrop);
    auto avDriftSub=session.declare_subscriber(zenoh::KeyExpr("1/avdrift"),&AvDriftNotification,&OnDrop);

    //This is to handle Ctrl+c operations for graceful exit. 
    std::signal(SIGINT,SignalHandler);

    //Initialize Log File
    std::fstream logFile(logFileName,std::ios::out|std::ios::trunc);
    logFile<<"Video Latency (ms),Audio Latency (ms),Audio Visual Drif (ms)"<<std::endl;

    while(true&&!isSigInt.load())
    {
        std::cout<<"Video Latency (ms):"<<g_telem.videoLatency.load()<<"\tAudio Latency (ms):"<<g_telem.audioLatency.load()<<"\tAudio Visual Drift (ms):"<<g_telem.avDrift.load()<<std::endl;
        logFile<<g_telem.videoLatency.load()<<","<<g_telem.audioLatency.load()<<","<<g_telem.avDrift.load()<<std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
    }

    std::cout<<"CTRL+C has been pressed! Gracefully exiting."<<std::endl;

    //write the logs to file
    logFile.close();

    return 0;
}

void VidFrameNotification(const zenoh::Sample &sample)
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
            g_telem.videoLatency.store(diff_ms);
        }

    }
}

void AudioFrameNotification(const zenoh::Sample &sample)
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
            g_telem.audioLatency.store(diff_ms);
        }

    }
}

void DbfsNotification(const zenoh::Sample &sample)
{
    // Do nothing
}

void AvDriftNotification(const zenoh::Sample &sample)
{
    double avDrift=zenoh::ext::deserialize<double>(sample.get_payload());
    g_telem.avDrift.store(avDrift);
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