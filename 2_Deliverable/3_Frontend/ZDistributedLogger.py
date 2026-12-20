import zenoh
import threading
from collections import deque
import datetime
import time
import asyncio
from enum import Enum

class LogLevel(Enum):
    INFO= "[Info]"
    WARNING= "[Warning]"
    ERROR= "[ERROR]"





class LogPublisher:
    def __init__(self,zenoh_session:zenoh.Session,topic:str):
        '''Buffer to store logs'''
        self.loggBuffer=deque(maxlen=300)

        '''Zenoh Variables'''
        self.zLogPublisher=zenoh_session.declare_publisher(topic)

        '''Threading Variables'''
        self._running=True # Flag for /start /stop of thread. 
        self._thread=threading.Thread(target=self._publish_loop,daemon=True) #Daemon enabled for paralellism.
        self._thread.start()

    def push(self,log_item:str,level=LogLevel):
        timestamp=str(datetime.datetime.now())
        logStr=f"{timestamp} | {level.value} {log_item}"
        self.loggBuffer.append(logStr)

    def _publish_loop(self):
        '''Continously running loop for publishing log messages'''

        while self._running:
            try:
                logStr=self.loggBuffer.popleft()
                self.zLogPublisher.put(zenoh.ext.z_serialize(logStr))
            except IndexError:
                #Sleep to avoid hogging CPU
                time.sleep(0.05)

    def Shutdown(self):
        '''Function to shutdown thread'''
        self._running=False 
        self.loggBuffer.clear() #Empty the log buffer. 
        self._thread.join() #Let thread join main program for safe exit. 

    
class LogSubscriber:
    def __init__(self,zenoh_session:zenoh.Session,topic:str,handler=None,loop:asyncio.AbstractEventLoop=None):
        
        #Declaring Subscriber
        self._sub_logs=zenoh_session.declare_subscriber(topic,self._on_logRecived)

        #Event Handler Details
        self.loop=loop #Event loop
        self._handler=handler #Function Handler for event. 
        
    def _on_logRecived(self,sample:zenoh.Sample):
        logStr=sample.payload.to_string()

        if self.loop:
            if self._handler:
                asyncio.run_coroutine_threadsafe(self._handler(logStr),loop=self.loop)






