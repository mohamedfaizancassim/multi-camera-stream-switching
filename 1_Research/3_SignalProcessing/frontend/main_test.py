import time
from DataCapture import MultiDeviceCapture,ZenoTopics

#Populating the topics
zTopics=ZenoTopics("","","")
#zTopics.audioFramesTopic="combinedAudioFrames"
zTopics.audioFramesTopic="audio/1/frames"
zTopics.cvFramesTopic="video/1/frames"
zTopics.dbfsVolumeTopic="audio/1/dbfs"

#Initializing the device capture class
deviceCapture=MultiDeviceCapture(zTopics)

while True:
    #Play audio frame if available. 
    audio_frame=deviceCapture.PlayAudioFrame()
    #Obtain video frame
    video_frame=deviceCapture.GetVideoFrame()
    #Obtain volume
    volume=deviceCapture.GetVolume()

    print(f"Voume (dBFS): {volume}")

    # if audio_frame is not None:
    #     with open("logs/audio_frames.log","ab") as audio_log:
    #         audio_log.write(audio_frame)
    #         audio_log.write(b'\r\n\r\n')
    # if video_frame is not None:
    #     with open("logs/video_frame.log","ab") as video_log:
    #         video_log.write(video_frame)
    #         video_log.write(b'\n\n')

    
    

