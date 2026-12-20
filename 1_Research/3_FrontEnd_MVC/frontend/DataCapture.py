import zenoh
import threading
from collections import deque
import struct
from dataclasses import dataclass
import base64
import sounddevice as sd
import numpy as np

@dataclass
class ZenoTopics:
    cvFramesTopic:str
    audioFramesTopic:str
    dbfsVolumeTopic: str


class MultiDeviceCapture:
    def __init__(self,topics:ZenoTopics):
        #Zenoh Session
        self.zenoh_session=zenoh.open(zenoh.Config())
        #Frame Buffer
        self.videoFrameBuffer=deque(maxlen=100)
        self.videoFrameBuffer_lock=threading.Lock()
        #Audio Frame Buffer
        self.audioFrameBuffer=deque(maxlen=100)
        self.audioFrameBuffer_lock=threading.Lock()
        #DBFS Volume
        self.dbfs_volume=0
        self.dbfs_volume_lock=threading.Lock()
        #Initializing sound output device
        self.sound_output=sd.OutputStream(samplerate=44100,channels=1,dtype='float32')
        self.sound_output.start()

        #Subscribe to the Zenoh topics
        self.sub_cvframes = self.zenoh_session.declare_subscriber(topics.cvFramesTopic,self._cvframes_datanotification)
        self.sub_dbfs_volume = self.zenoh_session.declare_subscriber(topics.dbfsVolumeTopic,self._dbfs_volume_datanotification)
        self.sub_audioFrames=self.zenoh_session.declare_subscriber(topics.audioFramesTopic,self.__audioFrames_datanotification)
        
    def _cvframes_datanotification(self,sample:zenoh.Sample):
        """
        This data notification function handles the reciving of video frames 
        from backend. 
        TODO: In Progress
        """
        #Obtain Jpeg Buffer
        payload=sample.payload.to_bytes()
        hex_String=payload.hex(' ')

        # with open("logs/video_frame.log","a") as video_log:
        #     video_log.write(hex_String)
        #     video_log.write('\r\n\r\n')

        #Start of Image (SOI) marker
        soi_marker=b'\xff\xd8'
        imgStartIdx=payload.find(soi_marker) # Obtain index of when image starts
        payload=payload[imgStartIdx:] # Crop payload from image start

        # # Lambda function to check JPEG signature (SOI: 0xFF 0xD8, EOI: 0xFF 0xD9)
        # is_valid_jpeg = lambda b: len(b) >= 4 and b[:2] == b'\xff\xd8' and b[-2:] == b'\xff\xd9'
        
        # if not is_valid_jpeg(out_bytes):
        #     print("[Warning] Invalid JPEG frame received. Dropping frame.")
        #     print(f"JPEG Check: 0x{out_bytes[0]:02X} 0x{out_bytes[1]:02X} || 0x{out_bytes[-1]:02X} 0x{out_bytes[-2]:02X}")
        #     return
        print(f"JPEG Check: 0x{payload[0]:02X} 0x{payload[1]:02X} || 0x{payload[-2]:02X} 0x{payload[-1]:02X}")
            
        jpeg_bytes=base64.b64encode(payload).decode('utf-8')
        jpeg_url=f"data:image/jpeg;base64,{jpeg_bytes}"
        #Convert to Nice Gui format
        #Lock queue
        with self.videoFrameBuffer_lock:
            #Append to frame Buffer
            self.videoFrameBuffer.append(jpeg_url)
            pass

    def _dbfs_volume_datanotification(self, sample:zenoh.Sample):
        """
        This data notification function handles reciving the volume of the microphone 
        from the backend. 
        """

        print("[Info] Data notification recieved.")

        #Obtain payload
        payload=sample.payload.to_bytes()
        #Convet the payload into a float and populate volume function
        try:
            with self.dbfs_volume_lock:
                self.dbfs_volume=struct.unpack("<f",payload[:4])[0]
        except struct.error:
            print("[Error] DBFS Volume | Failed to decode float value.")
    def __audioFrames_datanotification(self,sample:zenoh.Sample):
        """
        This is for recieving audio frames. 
        """
        payload=sample.payload.to_bytes()

        # 1. Parse and skip Zenoh's variable-length LEB128 sequence header
        skip_idx = 0
        while skip_idx < len(payload):
            byte = payload[skip_idx]
            skip_idx += 1
            if not (byte & 0x80):  # Most Significant Bit is 0, marking the end of the LEB128 int
                break
            
        # 2. Extract the true raw float32 bytes
        raw_audio_bytes = payload[skip_idx:]

        # 3. Add the Raw Audio bytes to a queue
        with self.audioFrameBuffer_lock:
            self.audioFrameBuffer.append(raw_audio_bytes)
  
    def GetVideoFrame(self):
        """
        Get the frame from the top of the queue. 
        """
        with self.videoFrameBuffer_lock:
            if len(self.videoFrameBuffer)!=0:
                return self.videoFrameBuffer.popleft()
            else:
                return None
            
    def PlayAudioFrame(self):
        """
        Play the available audio stream, if buffer is not empty. 
        """
        with self.audioFrameBuffer_lock:
            #Ensuring there is atleast one frame to pop
            if len(self.audioFrameBuffer)!=0:
                audio_data_bytes=self.audioFrameBuffer.popleft()
                audio_data=np.frombuffer(audio_data_bytes,dtype=np.float32)
                self.sound_output.write(audio_data)
                return audio_data
            else:
                return None


    def GetVolume(self):
        """
        The volume of the microphone from the backend. 
        """
        with self.dbfs_volume_lock:
            return self.dbfs_volume
    
    def GetNodesInfo(self):
        pass
        
    def Shutdown(self):
        self.sub_audioFrames.undeclare()
        self.sub_cvframes.undeclare()
        self.sub_dbfs_volume.undeclare()
        self.zenoh_session.close()

        