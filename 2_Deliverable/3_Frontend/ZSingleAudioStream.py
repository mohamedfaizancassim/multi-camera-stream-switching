import zenoh
import threading
from collections import deque
from datetime import datetime,timezone
import sounddevice as sd
import struct 
import numpy as np
from typing import Optional

class ZSingleAudioStream:
    def __init__(self,zenoh_session:zenoh.Session,audioFrameTopic:str,dbfsTopic:str,audiothresh:float=-30.0):
        '''Zenoh Session'''
        self.session=zenoh_session

        '''Video frame buffer for safely storing frames'''
        self.audioFrameBuffer=deque(maxlen=2)
        self.audioFrameBuffer_lock=threading.Lock() #For multithreading

        '''DBFS Volume'''
        self.dbfs_volume=60.0
        self.dbfs_volume_lock=threading.Lock()

        '''Latest Timestamp'''
        self.latestTimestamp_lock=threading.Lock()
        self.latestTimestamp:Optional[datetime.datetime]=None

        '''Setting Audio Threshold.'''
        self.audioThreshold_lock=threading.Lock()
        self.audioThreshold=float(audiothresh)

        
        '''Creating Subscribers'''
        self._sub_audioFrame=self.session.declare_subscriber(
            audioFrameTopic,
            self._on_AudioFrame
        )
        self._sub_dbfs=self.session.declare_subscriber(
            dbfsTopic,
            self._on_dBFSNotification
        )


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

    def _on_AudioFrame(self,sample:zenoh.Sample):
        """
        Datanotification function for reciving audio frames. 
        """

        cur_timestamp = datetime.now(timezone.utc)
        
        # 1. Processing packet latency from Zenoh timestamp
        latency_ms = 0.0
        recv_time = None
        recv_timestamp = sample.timestamp
        if recv_timestamp is not None:
            recv_time = recv_timestamp.get_time()
            latency_ms = round((cur_timestamp - recv_time).total_seconds() * 1000.0, 2)
            
            with self.latestTimestamp_lock:
                self.latestTimestamp = recv_time
        # 2. Extract payload and strip LEB128 sequence header
        payload = sample.payload.to_bytes()
        skip_idx = 0
        while skip_idx < len(payload):
            byte = payload[skip_idx]
            skip_idx += 1
            if not (byte & 0x80):
                break
        payload = payload[skip_idx:]
        # 3. Ensure float32 alignment
        audio_data = np.frombuffer(payload, dtype=np.float32)

        self.audioFrameBuffer.append((audio_data, latency_ms, recv_time))

        with self.latestTimestamp_lock:
            self.latestTimestamp = recv_time
        


    def GetAudioFrame(self):
        """
        A function to obtain a audio frame (FIFO) and respective latency.
        """
        try:
            return self.audioFrameBuffer.popleft()
        except IndexError:
            return None
    def GetDBFSVolume(self):
        with self.dbfs_volume_lock:
            return self.dbfs_volume*-1

    def GetLatestTimestamp(self):
        with self.latestTimestamp_lock:
            return self.latestTimestamp

    def IsAudioAboveThresh(self):
        with self.dbfs_volume_lock:
            actual_dbfs = self.dbfs_volume * -1.0
            return actual_dbfs > self.audioThreshold

    def SetAudioThreshold(self, thresh: float):
        with self.dbfs_volume_lock:
            self.audioThreshold = float(thresh)

        
    def Shutdown(self):
        """
        To safely close all threads. 
        """
        self._sub_audioFrame.undeclare()
