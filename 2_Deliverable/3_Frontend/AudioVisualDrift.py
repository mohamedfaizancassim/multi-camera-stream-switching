import datetime
import threading
from typing import Any, Optional


def _to_datetime(ts: Any) -> Optional[datetime.datetime]:
    if ts is None:
        return None
    if hasattr(ts, "get_time"):
        return ts.get_time()
    return ts


class AVDrift:
    def __init__(self):
        '''Audio Timestamp Variables'''
        self.audioTimestamp_lock = threading.Lock()
        self.audioTimestamp: Optional[datetime.datetime] = None

        '''Video Timestamp Variables'''
        self.videoTimestamp_lock = threading.Lock()
        self.videoTimestamp: Optional[datetime.datetime] = None

    def SetAudioTimestamp(self, timestamp: Any):
        with self.audioTimestamp_lock:
            self.audioTimestamp = _to_datetime(timestamp)

    def SetVideoTimestamp(self, timestamp: Any):
        with self.videoTimestamp_lock:
            self.videoTimestamp = _to_datetime(timestamp)

    def GetAVDrift(self) -> Optional[float]:
        """Calculates audio-visual drift in milliseconds (video - audio).

        Returns:
            float: Drift in milliseconds rounded to 2 decimal places, or None
            if either timestamp has not been set yet.
        """
        with self.audioTimestamp_lock:
            audio_ts = self.audioTimestamp
        with self.videoTimestamp_lock:
            video_ts = self.videoTimestamp

        if audio_ts is None or video_ts is None:
            return None

        drift_ms = (video_ts - audio_ts).total_seconds() * 1000.0
        return round(drift_ms, 2)

