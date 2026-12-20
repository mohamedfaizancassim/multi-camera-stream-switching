#include <iostream>
#include <chrono>
#include <vector>
#include<zenoh.hxx>
#include <opencv2/opencv.hpp>
#include <thread>
#define MINIAUDIO_IMPLEMENTATION
#include <include/miniaudio.h>
#include <atomic>
#include <fstream>

#define MICROPHONE_NAME "4K AutoFocus Webcam, USB Audio"




//Initializing webcap as a video capture device
cv::VideoCapture webCam(0);
//Publisher Struct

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


struct AudioPublisher
{
    zenoh::Session* session;
    zenoh::Publisher* famePub;
    zenoh::Publisher* dbfsPub;
};


//Functions
//Convert from cv::mat to jpeg. 
std::vector<uchar> CVMatToJpeg(cv::Mat& frame, uint8_t quality=90);
//Microphone Audio Callback
void mic_data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);



int main(void)
{
    //===============================================
    //  Initializing Zenoh (Communications Protocol)
    //===============================================
    //Zenoh Preconfig
    zenoh::init_log_from_env_or("error");
    zenoh::Config config=zenoh::Config::create_default();
    auto session=zenoh::Session::open(std::move(config));

    //Setting up stream topics
    auto vidFramesPub=session.declare_publisher(zenoh::KeyExpr("video/1/frames"));
    auto micFramesPub=session.declare_publisher(zenoh::KeyExpr("audio/1/frames"));
    auto micDBFSPub=session.declare_publisher(zenoh::KeyExpr("microphone/1/dbfs"));
    auto avDriftPub=session.declare_publisher(zenoh::KeyExpr("1/avdrift"));

    //Creating an audio publisher *
    AudioPublisher audioPub;
    audioPub.session=&session;
    audioPub.famePub=&micFramesPub;
    audioPub.dbfsPub=&micDBFSPub;




    //====================================
    //  Initializing Video Parameters
    //====================================
    cv::Mat frame;
    if(!webCam.isOpened())
    {
        std::cerr<<"The webcam cannot be claimed.Check if it is in use."<<std::endl;
    }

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

    //Configure the microphone
    ma_device_config micConfig=ma_device_config_init(ma_device_type_capture);
    micConfig.capture.pDeviceID=&pMicDevicesInfo[micIdx].id;
    micConfig.capture.format= ma_format_f32;
    micConfig.capture.channels  = 1;     // Force mono to make RMS calculation easy
    micConfig.sampleRate        = 44100;
    micConfig.periodSizeInFrames=micConfig.sampleRate/webCam.get(cv::CAP_PROP_FPS); //Audio Sample Rate/ Vidoe FPS
    micConfig.dataCallback      = mic_data_callback;
    micConfig.pUserData         = &audioPub; // Pass the chosen hardware index

    ma_device_init(&context, &micConfig, &microphone); //Init microphone
    ma_device_start(&microphone); //Start microphone


    while(true)
    {
        //This is the webcam loop.
        webCam>>frame;

         //Create a Timestamp
        auto now=std::chrono::steady_clock::now().time_since_epoch();
        g_drift.vidTimestamp.store(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
        auto zTimestamp=session.new_timestamp();

        //Convert cv::Mat to jpeg frame
        std::vector<uchar> jpegFrame=CVMatToJpeg(frame,90);

        zenoh::Publisher::PutOptions opts=zenoh::Publisher::PutOptions::create_default();
        opts.timestamp=zTimestamp;

        //Publish Frame
        vidFramesPub.put(zenoh::ext::serialize(jpegFrame),std::move(opts));



        //Publish AV Drift
        avDriftPub.put(zenoh::ext::serialize(g_drift.getDrift()));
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
    auto* userData=static_cast<AudioPublisher*>(pDevice->pUserData);

    //Creating a Zenoh Timestamp
    auto zTimeStamp=userData->session->new_timestamp();


    //Convert pInput to float *
    const float* pInputFloat=static_cast<const float *>(pInput);

    float sumSquares=0.0f;
    for(ma_uint32 i = 0; i < frameCount; ++i)
    {
        float val = pInputFloat[i];
        sumSquares+=val*val;
    }

    //Obtaining the RMS Volume
    float rms=std::sqrt(sumSquares/frameCount);
    float dbfs=abs(20.0*std::log10(rms));

    // Initialize the vector only for network transmission
    std::vector<float> audioBuffer(pInputFloat, pInputFloat+frameCount);



    //Create a Timestamp
    auto now=std::chrono::steady_clock::now().time_since_epoch();
    g_drift.audTimestamp.store(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());

    //Encapsulate Timestamp
    zenoh::Publisher::PutOptions opts=zenoh::Publisher::PutOptions::create_default();
    opts.timestamp=zTimeStamp;
    //Publish Frame with Timestamp
    userData->famePub->put(zenoh::ext::serialize(audioBuffer),std::move(opts));

    //Publish DBFS Value
    userData->dbfsPub->put(zenoh::ext::serialize(dbfs));

}
