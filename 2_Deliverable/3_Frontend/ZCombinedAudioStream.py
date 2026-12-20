import zenoh
import threading
from collections import deque
from datetime import datetime,timezone
import sounddevice as sd
import struct 
import numpy as np
from typing import Optional

class ZSingleAudioStream:
    def __init__(self,zenoh_session:zenoh.Session,audioFrameTopic:str,dbfsTopic:str):
        '''Zenoh Session'''
        self.session=zenoh_session

        '''Video frame buffer for safely storing frames'''
        self.audioFrameBuffer=deque(maxlen=2)
        self.audioFrameBuffer_lock=threading.Lock() #For multithreading

        '''DBFS Volume'''
        self.dbfs_volume=float(-1)
        self.dbfs_volume_lock=threading.Lock()

        '''Latest Timestamp'''
        self.latestTimestamp_lock=threading.Lock()
        self.latestTimestamp:Optional[datetime.datetime]=None

        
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

        '''Processing packet latency'''
        # Obtaining current timestamp
        cur_timestamp=datetime.now(timezone.utc)#Current timestamp

        raw_payload=bytes(sample.payload)

        # Obtain audio1 source timestamp
        audio1_ts=  struct.unpack('<Q', raw_payload[:8])[0]
        
        # Obtaining recieved timestamp.
        recv_timestamp=sample.timestamp
        if recv_timestamp is not None:
            recv_timestamp=recv_timestamp.get_time()
            midLatency_ms=(cur_timestamp-recv_timestamp).total_seconds()*1000.0
            midLatency_ms=round(midLatency_ms,2);


        # Top 32 bits are Unix epoch seconds, bottom 32 bits are 2^32 fractional seconds
        audio1_sec = (audio1_ts >> 32) + (audio1_ts & 0xFFFFFFFF) / (2**32)
        cur_unix = datetime.now(timezone.utc).timestamp()
        totalLatency_ms = round((cur_unix - audio1_sec) * 1000.0, 2)

        # Converting audio 1 timestamp into datetime format
        audio1_dt = datetime.fromtimestamp(audio1_sec, tz=timezone.utc)
        with self.latestTimestamp_lock:
            self.latestTimestamp=audio1_dt

    

        # Obtaining Audio Payload
        audio=np.frombuffer(raw_payload[8:], dtype=np.float32)


        # #payload=zenoh.ext.z_deserialize(list[zenoh.ext.Float32],sample.payload)
        # payload=sample.payload.to_bytes()

        # # Skip Zenoh's LEB128 sequence header (if published as list[Float32])
        # skip_idx = 0
        # while skip_idx < len(payload):
        #     byte = payload[skip_idx]
        #     skip_idx += 1
        #     if not (byte & 0x80):
        #         break
        # payload = payload[skip_idx:]

        self.audioFrameBuffer.append((audio,totalLatency_ms,midLatency_ms))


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
        
    def Shutdown(self):
        """
        To safely close all threads. 
        """
        self._sub_audioFrame.undeclare()
