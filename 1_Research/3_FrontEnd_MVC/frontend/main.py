import time
from nicegui import ui,app
from DataCapture import MultiDeviceCapture,ZenoTopics
from datetime import datetime


#Populating the topics
zTopics=ZenoTopics("","","")
zTopics.audioFramesTopic="audio/1/frames"
zTopics.cvFramesTopic="video/1/frames"
zTopics.dbfsVolumeTopic="microphone/1/dbfs"

#Initializing the reception of frames. 

deviceCapture=MultiDeviceCapture(zTopics)


def handle_shutdown():
    deviceCapture.Shutdown()

with ui.card():
    ui.label("Webcam Stream").classes('text-4xl font-bold text-gray-800')
    image_frame=ui.interactive_image()

with ui.card():
    # ui.label("Microphone Volume")
    # volume_bar=ui.linear_progress(value=0, show_value=False).props('color=primary')
    line_plot=ui.line_plot(n=1,limit=50,figsize=(3,2),update_every=5).with_legend(['microphone volume (dbfs)'],loc='upper center',ncol=2)


def FrameUpdateLoop():
    frame = deviceCapture.GetVideoFrame()
    if frame is not None:
        image_frame.set_source(frame)
    now=datetime.now()
    line_plot.push([now],[[deviceCapture.GetVolume()]])
    #volume_bar.set_value(deviceCapture.GetVolume()/100)

def AudioPlaybackLoop():
    deviceCapture.PlayAudioFrame()

ui.timer(0.001,FrameUpdateLoop)
ui.timer(0.00000227,AudioPlaybackLoop)
ui.run()

# while True:
#     pass
    