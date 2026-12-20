import questdb
from questdb import ServerTimestamp
import pandas as pd
from queue import Queue, Empty
from dataclasses import dataclass
import threading

@dataclass
class QuestPayload:
    pdDataFrame:pd.DataFrame
    tableName:str

class ZQuestDbLogger:
    def __init__(self,ip_addr:str,port:int):
        '''Quest DB Variables'''
        self.conf=f"ws::addr={ip_addr}:{port};"
        self.db=questdb.connect(self.conf)
        '''Buffer to store logs'''
        self.dbRowBuffer: Queue[QuestPayload] = Queue(maxsize=300)
        '''Threading Variables'''
        self._running=True #Start thread imedietly
        self._thread=threading.Thread(target=self._FlushLogs,daemon=True) #Daemon enabled for paralellism.
        self._thread.start()

    def AppendRow(self,pdDataFrame:pd.DataFrame,tableName:str):
        payload=QuestPayload(pdDataFrame=pdDataFrame,tableName=tableName)
        self.dbRowBuffer.put(payload,block=False)

    def _FlushLogs(self):
        while self._running:
            try:
                row=self.dbRowBuffer.get(timeout=0.5)
                self.db.dataframe(row.pdDataFrame,table_name=row.tableName,at=ServerTimestamp)
            except Empty:
               continue

    def Shutdown(self):
        '''Function to shutdown thread'''
        self._running=False 
        self._thread.join() #Let thread join main program for safe exit. 
        
        