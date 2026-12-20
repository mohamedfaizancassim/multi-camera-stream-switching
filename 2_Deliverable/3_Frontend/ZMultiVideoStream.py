import zenoh
import threading
from collections import deque
import base64
from dataclasses import dataclass
import asyncio

@dataclass
class zVideoTopics:
    videoTopic1:str
    videoTopic2:str
    videoTopic3:str
    loudestMic:str

class ZMultiVideoStream:
    def __init__(self,zenoh_session:zenoh.Session,vidTopics:zVideoTopics,asyncFrameQueue:asyncio.Queue=None,loop:asyncio.AbstractEventLoop=None):
        '''Initializing variables.''' 
        self.session=zenoh_session
        self.topics=vidTopics
        self.soi_marker=b'\xff\xd8' # Start of Image (SOI) marker
        self.fps=30 #Helps to calcucate buffer lag. 

        self.loudestMic=-1
        self.loudestMic_lock=threading.Lock()

        '''Video frame buffer for safely storing frames'''
        self.videoFrameBuffer=deque(maxlen=3)
        self.videoFrameBuffer_lock=threading.Lock() #For multithreading

        '''Subscribing to Zenoh streams'''
        """Loudest Microphone"""
        self._sub_loudestMic=self.session.declare_subscriber(self.topics.loudestMic,self._on_loudestMic)

        self._micNo1=1
        self._micNo2=2
        self._micNo3=3
        
        """Video Streams"""
        self._sub_vid1=self.session.declare_subscriber(self.topics.videoTopic1,self._on_vid1)
        self._sub_vid2=self.session.declare_subscriber(self.topics.videoTopic2,self._on_vid2)
        self._sub_vid3=self.session.declare_subscriber(self.topics.videoTopic3,self._on_vid3)

    def _on_vid1(self,sample:zenoh.Sample):
        """
        Datanotification for Video Stream 1
        """
        self.loudestMic_lock.acquire()
        if self.loudestMic==self._micNo1:
            self.loudestMic_lock.release()
            payload=sample.payload.to_bytes()
            '''Processing image data'''
            #Obtain location of SOI
            imgStart=payload.find(self.soi_marker)
            #Crop until SOI
            payload=payload[imgStart:]
            #Encode in Base64
            jpegBytes=base64.b64encode(payload).decode('utf-8')
            #Add jpeg preamble
            jpegBytes=f"data:image/jpeg;base64,{jpegBytes}"

            '''Adding image to queue'''
            self.videoFrameBuffer.append(jpegBytes)
        if self.loudestMic_lock.locked():
         self.loudestMic_lock.release()

    def _on_vid2(self,sample:zenoh.Sample):
        """
        Datanotification for Video Stream 2
        """
        self.loudestMic_lock.acquire()
        if self.loudestMic==self._micNo2:
            self.loudestMic_lock.release()
            payload=sample.payload.to_bytes()
            '''Processing image data'''
            #Obtain location of SOI
            imgStart=payload.find(self.soi_marker)
            #Crop until SOI
            payload=payload[imgStart:]
            #Encode in Base64
            jpegBytes=base64.b64encode(payload).decode('utf-8')
            #Add jpeg preamble
            jpegBytes=f"data:image/jpeg;base64,{jpegBytes}"

            '''Adding image to queue'''
            self.videoFrameBuffer.append(jpegBytes)
        if self.loudestMic_lock.locked():
            self.loudestMic_lock.release()

    def _on_vid3(self,sample:zenoh.Sample):
        """
        Datanotification for Video Stream 2
        """
        self.loudestMic_lock.acquire()
        if self.loudestMic==self._micNo3:
            self.loudestMic_lock.release()
            payload=sample.payload.to_bytes()
            '''Processing image data'''
            #Obtain location of SOI
            imgStart=payload.find(self.soi_marker)
            #Crop until SOI
            payload=payload[imgStart:]
            #Encode in Base64
            jpegBytes=base64.b64encode(payload).decode('utf-8')
            #Add jpeg preamble
            jpegBytes=f"data:image/jpeg;base64,{jpegBytes}"
            '''Adding image to queue'''
            self.videoFrameBuffer.append(jpegBytes)

        if self.loudestMic_lock.locked():
            self.loudestMic_lock.release()

    def _on_loudestMic(self,sample:zenoh.Sample):
        """
        Datanotification for loudest mic.
        """
        payload=sample.payload
        with self.loudestMic_lock:
            self.loudestMic=zenoh.ext.z_deserialize(zenoh.ext.Int8,payload)

    def GetVideoFrame(self):
        """
        A function to obtain a video frame.
        """
        try:
            return self.videoFrameBuffer.popleft()
        except IndexError:
            return None

    def GetBufferLength_ms(self):
        """
        A function to get the length of buffer in milliseconds. 
        """
        with self.videoFrameBuffer_lock:
            return 1000*len(self.videoFrameBuffer)*(1/self.fps)
    def GetLoudestMicrophone(self):
        """
        A function to get the loudest microphone.
        """
        with self.loudestMic_lock:
            return int(self.loudestMic)

    def SetMicrophonePairs(self,vidId,micId):
        """
        A function to set the video stream - microphone pairs. 
        """
        if(vidId==1):
            self.micNo1=micId
        elif vidId==2:
            self.micNo2=micId
        elif vidId==3:
            self.micNo3=micId
        else:
            pass
        
    def Shutdown(self):
        """
        A function called when video subsbiber object is no longder needed. 
        """
        self._sub_vid1.undeclare()
        self._sub_vid2.undeclare()
        self._sub_vid3.undeclare()
        self._sub_loudestMic.undeclare()
        self.videoFrameBuffer.clear()

    

    



