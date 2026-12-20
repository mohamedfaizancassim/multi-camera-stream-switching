#include <rigtorp/SPSCQueue.h>
#include <thread>
#include <stdio.h>
#include <atomic>
#include <iostream>
#include <questdb/ingress/line_sender.hpp>
#define LOGS_PATH "./logs"
#define AUDIO_LOGS "AudioLogs.csv" 
#define VIDEO_LOGS "VideoLogs.csv"

#define LOG_BUFFER_THRESH 300

struct AudioLogs
{
    uint64_t loopTime; //Timestamp in milliseconds. 
    float dBFS; //Loudness
};

struct VideoLogs
{
    uint64_t loopTime; //Timestamp in milliseconds
    int64_t avDrift; //Audio Visual Srift in milliseconds. 
};

class AVLogs
{
private:
    rigtorp::SPSCQueue<AudioLogs> m_audioQueue{4096};
    rigtorp::SPSCQueue<VideoLogs> m_videoQueue{4096};
    std::thread m_thLogWriter;
    
    std::atomic<bool> m_isRunning{true};


private:
    bool  CreateFolder()
    {
        bool ret=false;
        //Create a folder. 
        if(std::filesystem::create_directories(LOGS_PATH,ecFolders))
        {
            std::cout<<"[Info] Logs folder created successfully!"<<std::endl;
            ret=true;
        }
        else if(ecFolders)
        {
            std::cout<<"[Error] Failed to create folder....\r\nReason: "<<ecFolders.message()<<std::endl;
            ret=false;
        }
        else
        {
            std::cout<<"[Info] The folder already exists!"<<std::endl;
            ret=true;
        }
        return ret;
    }

    void LogWriter()
    {
        while (this->m_isRunning.load())
        {
            // size_t audioSize=this->m_audioQueue.size();
            // size_t videoSize=this->m_videoQueue.size();
            // if(audioSize>0 || videoSize>0)
            // {
            //     //Determine minimum batch size
            //     size_t minBatch=std::min({audioSize,videoSize});

            //     for (size_t i = 0; i < minBatch; i++)
            //     {
            //        //Obtain the log from the queue
            //         auto* audioLog=this->m_audioQueue.front();
            //         auto* videoLog=this->m_videoQueue.front();

            //         //Write the log to file
            //         this->m_audioLogFile<<audioLog->timestamp<<","<<audioLog->dBFS<<"\n";
            //         this->m_videoLogFile<<videoLog->timestamp<<","<<videoLog->avDrift<<"\n";
                    
            //         //Pop the elements
            //         this->m_audioQueue.pop();
            //         this->m_videoQueue.pop();
            //     }
                
            //     //Flush the buffers
            //     this->m_audioLogFile.flush();
            //     this->m_videoLogFile.flush();
                
            //     std::this_thread::sleep_for(std::chrono::microseconds(10));
            // }
            // else
            // {
            //     std::this_thread::yield();
            // }

            if(this->m_audioQueue.size()>0)
            {
                auto* audioLog=this->m_audioQueue.front();
                this->m_audioLogFile<<audioLog->timestamp<<","<<audioLog->dBFS<<std::endl;
                this->m_audioQueue.pop();
            }
            else if(this->m_videoQueue.size()>0)
            {
                auto* videoLog=this->m_videoQueue.front();
                this->m_videoLogFile<<videoLog->timestamp<<","<<videoLog->avDrift<<std::endl;
                this->m_videoQueue.pop();
            }
            else
            {
                std::this_thread::yield();
            }
        }
    }
   

public:
    AVLogs()
    {

    }
    ~AVLogs()
    {
        //For exiting the while true loop within the thread. 
        this->m_isRunning.store(false);

        //Waiting for thead to stop
        if(this->m_thLogWriter.joinable())
        {
            this->m_thLogWriter.join();
        }
    }

    /// @brief Pushes the audio log to the queue. 
    /// @param audioLog 
    /// @return If the pushing of the log has succeded or not. 
    bool AddAudioLog(AudioLogs audioLog)
    {
        return this->m_audioQueue.try_push(audioLog);
    }

    /// @brief Pushes the video log to the queue. 
    /// @param videoLog 
    /// @return if the pushing of the log has succeeded or not. 
    bool AddVideoLog(VideoLogs videoLog)
    {
        return this->m_videoQueue.try_push(videoLog);
    }
};
