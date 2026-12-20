#include <iostream>
#include <chrono>
#include <vector>
#include <zenoh.hxx>
#include <opencv2/opencv.hpp>
#include <thread>
#define MINIAUDIO_IMPLEMENTATION
#include <include/miniaudio.h>
#include <atomic>
#include <fstream>
#include <optional>
#include <thread>
#include <include/BandPassFilter.h>
//#include <questdb/ingress/line_sender.hpp>
#include <questdb_ilp/line_sender.hpp>
#include <csignal>
#include <rnnoise.h>

//Initializing webcap as a video capture device
cv::VideoCapture webCam(0);

// Band Pass Filter for Voice Filtering
static VoiceBandpass voiceFilter;

//Neural Network Voice Filtering
DenoiseState* st=rnnoise_create(NULL);

//Multi Thread Flows 
std::atomic<bool> isRunning{true};

// Struct for measuring AV Drift
struct AVDrift
{
    std::atomic<uint64_t> vidTimestamp;
    std::atomic<uint64_t> audTimestamp;

    int64_t getDrift() const
    {
        // Returns signed drift in milliseconds (or whatever unit your timestamps are in)
        // Positive result: Video is ahead (or Audio is lagging)
        // Negative result: Audio is ahead (or Video is lagging)

        auto v=this->vidTimestamp.load();
        auto a=this->audTimestamp.load();

        if(v>=a)
        {
            return v-a;
        }
        else
        {
            return a-v;
        }
    }
};

AVDrift g_drift; //For Calculating AV Drift. 

//====Initializing Telemetry Variables=======

struct Telemetry
{
    std::atomic<uint64_t> avDrift;
    std::atomic<float> dbfs;
    std::atomic<double> fps;
}gTelemetry;
//For publishing data to questdb. 
std::optional<questdb::ingress::line_sender> lineSender; 

// For sending audio data over Zenoh. 
struct AudioPublisher
{
    //For creating timestamps. 
    zenoh::Session* session;
    zenoh::Publisher* famePub;
    zenoh::Publisher* dbfsPub;
    std::string* avPubId;
};


//Functions
//Convert from cv::mat to jpeg. 
std::vector<uchar> CVMatToJpeg(cv::Mat& frame, uint8_t quality=90);
//Microphone Audio Callback
void mic_data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);
void LogPublisher(std::string &avPubId);

void signalHandler(int signum)
{
    isRunning.store(false);
}

std::string get_timestamp()
{
    auto now = std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
    return std::format("{:%Y-%m-%d %H:%M:%S}", now);
}


int main(int argc,char* argv[])
{
    //Register the signal and signal handler. 
    std::signal(SIGINT,signalHandler);
    
    for(int i=0;i<argc;++i)
    {
        std::cout << "***Argument***: " << i << ": " << argv[i] << std::endl;
    }

    if(argc<3)
    {
        std::cerr << "Usage: " << argv[0] << " <id> <questdb_ip>"<< std::endl;
        return 1;
    }

    std::string id=argv[1];
    std::string questIpAddr=argv[2];


    if(atoi(id.c_str())<1||atoi(id.c_str())>3)
    {
        std::cerr<<"<id> cannot be less than 1 or more than 3."<<std::endl;
    }

    //===============================================
    //  Configuring Loging
    //===============================================
    std::string questDbConf="tcp::addr="+questIpAddr+":9009";

    try
    {
        lineSender.emplace(questdb::ingress::line_sender::from_conf(questDbConf));
        std::cout<<"[Info] Successfully connected to QuestDB"<<std::endl;
    }
    catch(const std::exception& e)
    {
        std::cout<<"[Error] Cannot connect to QuestDB instance. Please check if the database is up or ip_addr is correct."<<std::endl;
        std::cout<<"[Error] "<<e.what()<<std::endl;
    }

    //Initiailzing DataLoggin thread
    std::thread thDataLogging(LogPublisher,std::ref(id));
    
    //===============================================
    //  Initializing Zenoh (Communications Protocol)
    //===============================================
    //Zenoh Preconfig
    zenoh::init_log_from_env_or("error");
    zenoh::Config config=zenoh::Config::create_default();
    auto session=zenoh::Session::open(std::move(config));

    //Setting up stream topics
    auto vidFramesPub=session.declare_publisher(zenoh::KeyExpr(("video/"+id+"/frames").c_str()));
    auto micFramesPub=session.declare_publisher(zenoh::KeyExpr(("audio/"+id+"/frames").c_str()));
    auto micDBFSPub=session.declare_publisher(zenoh::KeyExpr(("audio/"+id+"/dbfs").c_str()));
    auto avDriftPub=session.declare_publisher(zenoh::KeyExpr(("avdrift/"+id).c_str()));
    auto sysLogsPub=session.declare_publisher(zenoh::KeyExpr("syslog"));

    //Create a heartbeat token
    auto heatbeatToken=session.liveliness_declare_token(zenoh::KeyExpr(("heartbeat/"+id).c_str()));
    
    //Creating an audio publisher *
    AudioPublisher audioPub;
    audioPub.session=&session;
    audioPub.famePub=&micFramesPub;
    audioPub.dbfsPub=&micDBFSPub;
    audioPub.avPubId=&id;

    //====================================
    //  Initializing Video Parameters
    //====================================
    cv::Mat frame;
    if(!webCam.isOpened())
    {
        std::cerr<<"[ERROR] The webcam cannot be claimed. Check if it is in use."<<std::endl;
    }

    gTelemetry.fps.store(webCam.get(cv::CAP_PROP_FPS));

    //Printing out FPS
    std::cout<<"[Info] Camera FPS: "<<gTelemetry.fps.load()<<" fps."<<std::endl;

    //====================================
    //  Initializing Audio Parameters
    //====================================

    //Configuring MiniAudio
    ma_context context;
    ma_device_info* pMicDevicesInfo;
    uint32_t micCount=0;
    ma_device microphone;
    int micIdx=0;
    //Initializ Context Manager for audio backends
    ma_context_init(NULL,0,NULL,&context);

    //Find the defailt mic
    ma_context_get_devices(&context,NULL,NULL,&pMicDevicesInfo,&micCount);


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
    std::string selectedMicName=pMicDevicesInfo[micIdx].name; //Used for mic disconnections

    //Configure the microphone
    ma_device_config micConfig=ma_device_config_init(ma_device_type_capture);
    micConfig.capture.pDeviceID=&pMicDevicesInfo[micIdx].id;
    micConfig.capture.format= ma_format_f32;
    micConfig.capture.channels  = 1;     // Force mono to make RMS calculation easy
    micConfig.sampleRate        = 48000;    
    micConfig.periodSizeInMilliseconds=10;
    //micConfig.periodSizeInFrames=micConfig.sampleRate/webCam.get(cv::CAP_PROP_FPS); //Audio Sample Rate/ Vidoe FPS
    micConfig.dataCallback      = mic_data_callback;
    micConfig.pUserData         = &audioPub; // Pass the chosen hardware index
    

    //Initializing Voice Bandpass Filter
    voiceFilter.init((float)micConfig.sampleRate,300.0f,3400.0f,1.0f,2,1);


    ma_device_init(&context, &micConfig, &microphone); //Init microphone
    ma_device_start(&microphone); //Start microphone

    while(isRunning.load())
    {

        //Create a Timestamp
        auto now=std::chrono::steady_clock::now().time_since_epoch();
        g_drift.vidTimestamp.store(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
        auto zTimestamp=session.new_timestamp();

        //This is the webcam loop.
        webCam>>frame;

        //=============================================
        //  Camera Disconnection Handler 
        //=============================================
        if(frame.empty()|| !webCam.isOpened())
        {
            //Send the Disconnection SOS message only once.
            std::stringstream ss;
            ss<<get_timestamp()<<" | "<<"[INFO] Camera "<<id<<"'s USB cable has been disconnected.";
            sysLogsPub.put(zenoh::ext::serialize(ss.str()));

            //Release the disconnected webcam
            webCam.release();

            //Prevent spiking  of loop
            std::this_thread::sleep_for(std::chrono::milliseconds(100));

            //Try to reopen the camera. 
            webCam.open(0);

            //Skip the rest of the code, until camera is connected. 
            continue;
        }
        

        //=============================================
        //  Microphone Disconnection Handler 
        //=============================================

        //TOOD: Add a timer based chekc on event function for microphone disconnection. 
        /*if(!ma_device_is_started(&microphone))
        {
            //The microphone has been disconnected. 
            std::cout<<"[ERROR] The microphone has been disconnected"<<std::endl;
            //Clean up the old microphone
            ma_device_uninit(&microphone);

            //Renumerate Devices
            ma_device_info * pCaptureInfos=nullptr;
            ma_uint32 captureCount=0;
            if(ma_context_get_devices(&context, NULL, NULL, &pCaptureInfos, &captureCount)==MA_SUCCESS)
            {
                for(ma_uint32 i=0;i<=captureCount;i++)
                {
                    if(selectedMicName==pCaptureInfos[i].name)
                    {
                        //The disconnected microphone has been found. 

                        micConfig.capture.pDeviceID=&pCaptureInfos[i].id; //Assigning ID

                        //Initializing device
                        if(ma_device_init(&context,&micConfig,&microphone)==MA_SUCCESS)
                        {
                            //Attemtping to start the device
                            if(ma_device_start(&microphone)==MA_SUCCESS)
                            {
                                std::cout<<"[Info] Successfully reconnected Microphone"<<std::endl;
                            }
                        }


                        //No need to work through rest of microphones
                        break;

                    }

                }
            }
        }*/


        //Add feed number to the frame
        cv::putText(frame,std::string(id),cv::Point(10,50),cv::FONT_HERSHEY_PLAIN,3.1,cv::Scalar(0,0,255),2,cv::LINE_AA);

        // cv::imshow("Frame",frame);
        // cv::waitKey(1);

        
        //Convert cv::Mat to jpeg frame
        std::vector<uchar> jpegFrame=CVMatToJpeg(frame,90);

        zenoh::Publisher::PutOptions opts=zenoh::Publisher::PutOptions::create_default();
        opts.timestamp=zTimestamp;

        //Publish Frame
        vidFramesPub.put(zenoh::ext::serialize(jpegFrame),std::move(opts));

        //Publish AV Drift
        //avDriftPub.put(zenoh::ext::serialize(g_drift.getDrift()));
    }

    // Stop and uninitialize audio device
    ma_device_uninit(&microphone);
    ma_context_uninit(&context);
    webCam.release();

    //Ensuring safe shutdown of datalogging thread. 
    if(thDataLogging.joinable())
    {
        thDataLogging.join();
    }

    return 0;
}

std::vector<uchar> CVMatToJpeg(cv::Mat &frame, uint8_t quality)
{
    std::vector<uchar> buffer; //Main buffer to store the jpeg image. 

    //Defining the parameters
    std::vector<int> params;
    params.push_back(cv::IMWRITE_JPEG_QUALITY);
    params.push_back(quality); // 0 to 100, where 100 is best. 

    // Encode the image
    if(!cv::imencode(".jpeg",frame,buffer,params))
    {
        std::cerr<<"Error: Could not encode the frame to jpeg."<<std::endl;
    }
    return buffer;
}

void mic_data_callback(ma_device *pDevice, void *pOutput, const void *pInput, ma_uint32 frameCount)
{
    //Create a Timestamp
    auto now=std::chrono::steady_clock::now().time_since_epoch();
    g_drift.audTimestamp.store(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());

    auto* userData=static_cast<AudioPublisher*>(pDevice->pUserData);
  
    //Creating a Zenoh Timestamp
    auto zTimeStamp=userData->session->new_timestamp();


    //Convert pInput to float *
    float* pInputFloat=(float *)(pInput);

    //RNN Noice Filter
    float vad_prob=rnnoise_process_frame(st,pInputFloat,pInputFloat);
    //Voice Filters
    voiceFilter.processBuffer(pInputFloat,frameCount);


    
    float sumSquares=0.0f;
    for(ma_uint32 i = 0; i < frameCount; ++i)
    {
        float val = pInputFloat[i];
        sumSquares+=val*val;
    }

    //Obtaining the RMS Volume
    float rms=std::sqrt(sumSquares/frameCount);
    float dbfs=20.0*std::log10(rms);
    gTelemetry.dbfs.store(dbfs);

    // Initialize the vector only for network transmission
    std::vector<float> audioBuffer(pInputFloat, pInputFloat+frameCount);

    //Encapsulate Timestamp
    zenoh::Publisher::PutOptions opts=zenoh::Publisher::PutOptions::create_default();
    opts.timestamp=zTimeStamp;
    //Publish Frame with Timestamp
    userData->famePub->put(zenoh::ext::serialize(audioBuffer),std::move(opts));

    //Publish DBFS Value
    userData->dbfsPub->put(zenoh::ext::serialize(dbfs));
}

void LogPublisher(std::string &avPubId)
{
    while(isRunning.load())
    {
        using namespace questdb::ingress::literals;

        if(lineSender.has_value())
        {
            auto &sender=lineSender.value();

            auto audioTelemBuf=sender.new_buffer();
            auto videoTelemBuf=sender.new_buffer();

            audioTelemBuf.table("av_pub_dbfs"_tn)
                .symbol("deviceId"_cn,avPubId)
                .column("dBFS"_cn,(double)gTelemetry.dbfs.load())
                .at(questdb::ingress::timestamp_micros::now());

            videoTelemBuf.table("av_pub_avDrift"_tn)
                .symbol("deviceId"_cn,avPubId)
                .column("avDrift"_cn,g_drift.getDrift())
                .column("fps"_cn,(double)gTelemetry.fps.load())
                .column("period_between_vid_frame"_cn,(double)(1/gTelemetry.fps.load()))
                .at(questdb::ingress::timestamp_micros::now());
            try
            {
                sender.flush(audioTelemBuf);
                sender.flush(videoTelemBuf);
            }
            catch(const std::exception& e)
            {
                std::cerr << e.what() << '\n';
                
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}
