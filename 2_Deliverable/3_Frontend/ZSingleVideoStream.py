import zenoh
import threading
from collections import deque
import base64
from datetime import datetime,timezone
import asyncio
import struct

class ZSingleVideoStream:
    def __init__(self,zenoh_session:zenoh.Session,videoFrameTopic:str,dbfsTopic:str):
    
        '''Zenoh session and video variables'''
        self.session=zenoh_session
        self.soi_marker=b'\xff\xd8' # Start of Image (SOI) marker
        self.fps=30 # Frames Per Second (FPS) of video source. 

        '''DBFS Volume'''
        self.dbfs_volume=float(-1)
        self.dbfs_volume_lock=threading.Lock()

        '''Video frame buffer for safely storing frames'''
        self.videoFrameBuffer=deque(maxlen=5)
        self.videoFrameBuffer_lock=threading.Lock()

        '''Setting up subscribers'''
        self.subscriber=self.session.declare_subscriber(
            videoFrameTopic,
            self._on_videoFrame
        )

        self._sub_dbfs=self.session.declare_subscriber(
            dbfsTopic,
            self._on_dBFSNotification
        )

    def _on_videoFrame(self,sample:zenoh.Sample):
        """
        Data notification function for reciving video frame data. 
        """
        '''Processing packet latency'''
        # Obtaining current timestamp
        cur_timestamp=datetime.now(timezone.utc)#Current timestamp

        # Obtaining recieved timestamp. 
        recv_timestamp=sample.timestamp
        if recv_timestamp is not None:
            recv_timestamp=recv_timestamp.get_time()
            diff_ms=(cur_timestamp-recv_timestamp).total_seconds()*1000.0
            diff_ms=round(diff_ms,2)
            
        payload=sample.payload.to_bytes()

        '''Processing image data'''
        #Obtain location of SOI
        imgStart=payload.find(self.soi_marker)
        #Crop until SOI
        payload=payload[imgStart:]
        
        '''Adding image to queue'''
        self.videoFrameBuffer.append((payload,diff_ms,recv_timestamp))

    def _on_dBFSNotification(self,sample:zenoh.Sample):
        """
        Datanotification for dBFS loudness values. 
        """
        try:
            payload = sample.payload.to_bytes()
            # Unpack 4-byte little-endian float sent from C++
            dBFS = struct.unpack('<f', payload)[0]
            dBFS=round(dBFS,2)*-1

            with self.dbfs_volume_lock:
                self.dbfs_volume = dBFS
        except Exception as e:
            print(f"Error unpacking dBFS: {e}")

    def GetVideoFrame(self):
        """
        A function to obtain a video frame (FIFO) and respective latency.

        Returns: (jpegBytes,diff_ms,recv_timestamp)
        """
        try:
            payload,diff_ms,recv_timestamp=self.videoFrameBuffer.popleft()

            #Encoding to B64 for frontend Widget. 
            jpegBytes = base64.b64encode(payload).decode('utf-8')
            jpegBytes = f"data:image/jpeg;base64,{jpegBytes}"
            
            return jpegBytes, diff_ms, recv_timestamp
        except IndexError:
            return None

    def GetDBFSVolume(self):
        with self.dbfs_volume_lock:
            return self.dbfs_volume*-1

    def GetVideoBufferDuration_ms(self):
        """
        A function to obtain buffer latency in miliseconds. 
        """
        with self.videoFrameBuffer_lock:
            return 1000*len(self.videoFrameBuffer)*(1/self.fps)

    def Shutdown(self):
        """
        A function called when video subsbiber object is no longder needed. 
        """
        self.subscriber.undeclare()
        self.videoFrameBuffer.clear()

