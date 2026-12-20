#include <iostream>
#include <chrono>
#include <vector>
#include <opencv2/opencv.hpp>
#include <thread>
#define MINIAUDIO_IMPLEMENTATION
#include <include/miniaudio.h>
#include <atomic>
#include <fstream>
#include <cstdlib>

#define CAMERA_NAME "4K AutoFocus Webcam, USB Audio"


struct AudioDevice
{
    uint32_t id=0;
    std::string deviceName;
};

int main(void)
{
    setenv("OPENCV_LOG_LEVEL", "None", 1);
    //====================================
    //  Enumerating Microphones
    //====================================

    //Configuring MiniAudio
    ma_context context;
    ma_device_info* pMicDevicesInfo;
    uint32_t micCount=0;
    ma_device microphone;
    int micIdx=0;
    //Initializ Context Manager for audio backends
    ma_context_init(NULL,0,NULL,&context);

    //To hold the chozen microphone. 
    AudioDevice microhpone;

    //Find the defailt mic
    ma_context_get_devices(&context,NULL,NULL,&pMicDevicesInfo,&micCount);

    {
        using namespace std;

        cout<<"# of Microphones: "<<micCount<<endl;

        for(uint8_t i=0;i<micCount;i++)
        {
            std::string micName=pMicDevicesInfo[i].name;
            cout<<(int)i<<"\t Device Id: "<<&pMicDevicesInfo[i].id<<"\tDevice Name:"<<pMicDevicesInfo[i].name<<"\tIsDefault: "<<pMicDevicesInfo[i].isDefault<<endl;

            if(micName.find(CAMERA_NAME)!=string::npos)
            {
                microhpone.deviceName=micName;
                microhpone.id=i;
            }
        }
        
        cout<<"Selected Microphone:  Name: "<<microhpone.deviceName<<"\t Id:"<<microhpone.id<<endl;
    }

    //====================================
    //  Enumerating Cameras
    //====================================

    {
        using namespace std;

        for(int i=0;i<=10;i++)
        {
            try
            {
                cv::VideoCapture vidCap(i);

                if(vidCap.isOpened())
                {
                    cout<<"Id: "<<i<<"\tFPS:"<<vidCap.get(cv::CAP_PROP_FPS)<<endl;
                }
            }
            catch(const std::exception& e)
            {
                //std::cerr << e.what() << '\n';
            }
        }

    }
    
    return 0;
}

