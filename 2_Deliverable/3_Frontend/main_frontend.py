from nicegui import app,ui,core
import zenoh
from ZSingleAudioStream import ZSingleAudioStream
from ZSingleVideoStream import  ZSingleVideoStream
from ZMultiVideoStream import zVideoTopics,ZMultiVideoStream
from ZQuestDbLogger import ZQuestDbLogger
import os 
import asyncio
from fastapi import WebSocket, WebSocketDisconnect
from ZDistributedLogger import LogPublisher,LogSubscriber,LogLevel
import pandas
import threading
import struct
import time
from datetime import datetime
import numpy as np
from AudioVisualDrift import AVDrift

"""Initializing Zenoh Session"""
zenoh_session=zenoh.open(zenoh.Config())
logPublisher=LogPublisher(zenoh_session=zenoh_session,topic="syslogs")

"""QuestDB Configuration"""
zQuestDB=ZQuestDbLogger("localhost",9000)

'''Initializing sound output widget.'''
# Inject frontend JavaScript using WebSocket + Web Audio API supporting multiple streams
ui.add_head_html('''
<script>
    let audioCtx = null;
    const SAMPLE_RATE = 48000;

    class SingleAudioPlayer {
        constructor(streamId) {
            this.streamId = streamId;
            this.ws = null;
            this.nextPlayTime = 0;
            this.gainNode = null;
            this.status = "idle";
            this.latestLatencyMs = null;
        }

        start() {
            if (!audioCtx) {
                audioCtx = new (window.AudioContext || window.webkitAudioContext)();
            }
            if (audioCtx.state === 'suspended') {
                audioCtx.resume();
            }

            if (!this.gainNode) {
                this.gainNode = audioCtx.createGain();
                this.gainNode.connect(audioCtx.destination);
            }

            if (!this.ws || this.ws.readyState === WebSocket.CLOSED) {
                this.status = "connecting";
                updateAllAudioStatus();
                const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
                const wsUrl = `${protocol}//${window.location.host}/audio-stream/${this.streamId}`;
                this.ws = new WebSocket(wsUrl);
                this.ws.binaryType = 'arraybuffer';

                this.ws.onopen = () => {
                    console.log(`Audio WebSocket stream ${this.streamId} connected.`);
                    this.nextPlayTime = audioCtx.currentTime;
                    this.status = "playing";
                    updateAllAudioStatus();
                };

                this.ws.onmessage = (event) => {
                    if (!(event.data instanceof ArrayBuffer) || event.data.byteLength <= 8) return;

                    // Extract 8-byte header: audioTimestampMs (float64)
                    const view = new DataView(event.data);
                    const audioTimestampMs = view.getFloat64(0, true);
                    const float32Data = new Float32Array(event.data, 8);

                    const audioBuffer = audioCtx.createBuffer(1, float32Data.length, SAMPLE_RATE);
                    audioBuffer.copyToChannel(float32Data, 0);

                    const source = audioCtx.createBufferSource();
                    source.buffer = audioBuffer;
                    source.connect(this.gainNode);

                    const now = audioCtx.currentTime;
                    // Prevent scheduling drift per stream: clamp if behind or too far ahead (>0.5s)
                    if (this.nextPlayTime < now || this.nextPlayTime > now + 0.5) {
                        this.nextPlayTime = now;
                    }

                    // Calculate latency when audio actually plays out of the hardware
                    const arrivalEpochMs = performance.timeOrigin + performance.now();
                    const queueDelayMs = (this.nextPlayTime - now) * 1000.0;
                    const hwLatencyMs = ((audioCtx.baseLatency || 0) + (audioCtx.outputLatency || 0)) * 1000.0;
                    const playoutEpochMs = arrivalEpochMs + queueDelayMs + hwLatencyMs;

                    const totalDiffMs = playoutEpochMs - audioTimestampMs;
                    this.latestLatencyMs = totalDiffMs;

                    if (this.ws.readyState === WebSocket.OPEN) {
                        const resp = new Float64Array([totalDiffMs]);
                        this.ws.send(resp.buffer);
                    }

                    source.onended = function() {
                        this.disconnect();
                        this.buffer = null;
                        this.onended = null;
                    };

                    source.start(this.nextPlayTime);
                    this.nextPlayTime += audioBuffer.duration;
                };

                this.ws.onerror = (err) => {
                    console.error(`Audio WebSocket stream ${this.streamId} error:`, err);
                    this.status = "error";
                    updateAllAudioStatus();
                };

                this.ws.onclose = () => {
                    console.log(`Audio WebSocket stream ${this.streamId} disconnected.`);
                    this.status = "idle";
                    updateAllAudioStatus();
                };
            }
        }

        stop() {
            if (this.ws) {
                this.ws.close();
                this.ws = null;
            }
            this.status = "idle";
            updateAllAudioStatus();
        }

        setVolume(val) {
            // Smoothly ramp gain to prevent audio clicks/pops
            if (this.gainNode && audioCtx) {
                const now = audioCtx.currentTime;
                this.gainNode.gain.cancelScheduledValues(now);
                this.gainNode.gain.linearRampToValueAtTime(val, now + 0.05);
            }
        }
    }

    const audioPlayers = {
        1: new SingleAudioPlayer(1),
        2: new SingleAudioPlayer(2),
        3: new SingleAudioPlayer(3)
    };

    function updateAudioStatus(text, colorClass) {
        const el = document.getElementById('audio-status-label');
        if (el) {
            el.innerText = text;
            if (colorClass) {
                el.className = `text-sm ${colorClass}`;
            }
        }
    }

    function updateAllAudioStatus() {
        const statuses = Object.entries(audioPlayers).map(([id, player]) => `${id}:${player.status}`);
        const anyPlaying = Object.values(audioPlayers).some(p => p.status === "playing");
        const anyError = Object.values(audioPlayers).some(p => p.status === "error");
        const anyConnecting = Object.values(audioPlayers).some(p => p.status === "connecting");

        let color = "text-gray-600";
        if (anyError) color = "text-red-600 font-medium";
        else if (anyPlaying) color = "text-green-600 font-medium";
        else if (anyConnecting) color = "text-yellow-600";

        updateAudioStatus(`Audio (${statuses.join(', ')})`, color);
    }

    function startAudio(streamId = null) {
        if (streamId) {
            if (audioPlayers[streamId]) audioPlayers[streamId].start();
        } else {
            Object.values(audioPlayers).forEach(p => p.start());
        }
    }

    function stopAudio(streamId = null) {
        if (streamId) {
            if (audioPlayers[streamId]) audioPlayers[streamId].stop();
        } else {
            Object.values(audioPlayers).forEach(p => p.stop());
            if (audioCtx && audioCtx.state !== 'closed') {
                audioCtx.suspend();
            }
        }
    }

    function setAudioVolume(streamId, volume) {
        if (audioPlayers[streamId]) {
            audioPlayers[streamId].setVolume(volume);
        }
    }
</script>
''')

"""Zenoh Topics"""
#For Multi Video
videoTopics=zVideoTopics("video/1/frames","video/2/frames","video/3/frames","selectedMicrophone")

"""Initializing the Audio/Video Stream Classes"""
'''Single Video Streams'''
videoStream1=ZSingleVideoStream(zenoh_session,videoTopics.videoTopic1,dbfsTopic="audio/1/dbfs")
videoStream2=ZSingleVideoStream(zenoh_session,videoTopics.videoTopic2,dbfsTopic="audio/2/dbfs")
videoStream3=ZSingleVideoStream(zenoh_session,videoTopics.videoTopic3,dbfsTopic="audio/3/dbfs")

'''Single Audio Stream'''
audio1=ZSingleAudioStream(zenoh_session,"audio/1/frames","audio/1/dbfs")
audio2=ZSingleAudioStream(zenoh_session,"audio/2/frames","audio/2/dbfs")
audio3=ZSingleAudioStream(zenoh_session,"audio/3/frames","audio/3/dbfs")

'''Combined Video Stream'''
multiVideoSteam=ZMultiVideoStream(zenoh_session=zenoh_session,vidTopics=videoTopics)

'''AV Drift Calculators '''
avDrift1=AVDrift()
avDrift2=AVDrift()
avDrift3=AVDrift()

with ui.tabs() as tabs:
    ui.tab("v",label="Video Steams")
    ui.tab("c",label="Config")
    ui.tab("l",label="Logs")

with ui.tab_panels(tabs,value="v").classes('w-full grow flex flex-col'):
    with ui.tab_panel('v'):
        with ui.row().classes('w-full items-center justify-between pb-2'):
            ui.label("Live Feeds").classes('text-lg font-bold')
            with ui.row().classes('items-center gap-2'):
                ui.button("Start Audio", on_click=lambda: ui.run_javascript("startAudio()")).props('color=primary icon=volume_up')
                ui.button("Stop Audio", on_click=lambda: ui.run_javascript("stopAudio()")).props('color=negative icon=volume_off')
                audio_status_label = ui.label("Audio: idle").props('id=audio-status-label').classes('text-sm text-gray-600')
        with ui.grid(columns=3).classes("grow grid grid-cols-3 grid-rows-2 gap-4 p-4"):
            with ui.card().tight():
                ui.label("Video Stream 1")
                vidPlayer1=ui.interactive_image().classes('w-full h-full flex items-center justify-center bg-white shadow-md')
            with ui.card().tight():
                ui.label("Video Stream 2")
                vidPlayer2=ui.interactive_image().classes('w-full h-full flex items-center justify-center bg-white shadow-md')
            with ui.card().classes('row-span-2 flex flex-col justify-center items-end'):
                with ui.card().classes('items-end'):
                    ui.label("Microphone Loudness Levels:").classes('text-right')
                    line_plot = ui.line_plot(n=3, limit=20, figsize=(5, 4), update_every=5).with_legend(
                        ['mic 1', 'mic 2', 'mic 3'], loc='upper center', ncol=2)
                with ui.card().classes('items-end'):
                    ui.label("Currently Loudest Mic: ").classes('text-right')
                    with ui.row().classes('gap-2 items-center'):
                        loudest_badge1 = ui.badge("MIC 1", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        loudest_badge2 = ui.badge("MIC 2", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        loudest_badge3 = ui.badge("MIC 3", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                with ui.card().classes('items-end'):
                    ui.label("Video 1 Microphone Selection:").classes('text-right')
                    with ui.row().classes('gap-2 items-center'):
                        vid1_badge1 = ui.badge("MIC 1", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        vid1_badge2 = ui.badge("MIC 2", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        vid1_badge3 = ui.badge("MIC 3", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')

                    ui.label("Video 2 Microphone Selection:").classes('text-right')
                    with ui.row().classes('gap-2 items-center'):
                        vid2_badge1 = ui.badge("MIC 1", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        vid2_badge2 = ui.badge("MIC 2", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        vid2_badge3 = ui.badge("MIC 3", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')

                    ui.label("Video 3 Microphone Selection:").classes('text-right')
                    with ui.row().classes('gap-2 items-center'):
                        vid3_badge1 = ui.badge("MIC 1", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        vid3_badge2 = ui.badge("MIC 2", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')
                        vid3_badge3 = ui.badge("MIC 3", color="grey-4").props('rounded text-color=dark').classes('text-xs font-bold px-3 py-1 transition-all')

                    with ui.row().classes('items-center justify-end gap-2 w-full pt-2'):
                        ui.label("Active Microphones: ").classes('text-right')
                        thresh_badge1 = ui.badge("Mic 1", color="red").props('rounded').classes('text-xs font-semibold px-2')
                        thresh_badge2 = ui.badge("Mic 2", color="red").props('rounded').classes('text-xs font-semibold px-2')
                        thresh_badge3 = ui.badge("Mic 3", color="red").props('rounded').classes('text-xs font-semibold px-2')
                
                '''
                TODO: Add 3 new togles showing currently selected mic for each of the 3 video streams. 
                '''
            with ui.card().tight():
                ui.label("Video Stream 3")
                vidPlayer3=ui.interactive_image().classes('w-full h-full flex items-center justify-center bg-white shadow-md')
            with ui.card().tight():
                ui.label("Switched Stream")
                vidPlayerSwitched=ui.interactive_image().classes('w-full h-full flex items-center justify-center bg-white shadow-md')
                


    with ui.tab_panel('c'):
        with ui.card().classes('w-full max-w-2xl gap-4'):
            ui.label("Microphone Camera Mapping").classes('text-base font-bold')
            vid1Selector=ui.select([1,2,3],label="Video 1: Select microphone pair:",value=1).classes('w-full')
            vid2Selector=ui.select([1,2,3],label="Video 2: Select microphone pair:",value=1).classes('w-full')
            vid3Selector=ui.select([1,2,3],label="Video 3: Select microphone pair:",value=1).classes('w-full')

            ui.separator()

            ui.label("Audio Threshold Configuration").classes('text-base font-bold')
            with ui.row().classes('w-full items-center justify-between'):
                ui.label("Threshold (dBFS):")
                thresh_val_label = ui.label("-30 dBFS").classes('font-bold text-primary')

            thresh_slider = ui.slider(min=-50, max=-10, step=1, value=-30).classes('w-full')
            thresh_slider.bind_value_to(thresh_val_label, 'text', forward=lambda val: f"{int(val)} dBFS")

            def ConfigureSettings():
                with multiVideoSteam.loudestMic_lock:
                    multiVideoSteam.SetMicrophonePairs(1, vid1Selector.value)
                    multiVideoSteam.SetMicrophonePairs(2, vid2Selector.value)
                    multiVideoSteam.SetMicrophonePairs(3, vid3Selector.value)
                '''Clear the buffer after config'''
                with multiVideoSteam.videoFrameBuffer_lock:
                    multiVideoSteam.videoFrameBuffer.clear()

                '''Apply Audio Threshold'''
                t_val = float(thresh_slider.value)
                audio1.SetAudioThreshold(t_val)
                audio2.SetAudioThreshold(t_val)
                audio3.SetAudioThreshold(t_val)

                logPublisher.push(
                    f"Configured mics (Vid1: {vid1Selector.value}, Vid2: {vid2Selector.value}, Vid3: {vid3Selector.value}) | Audio Threshold: {t_val} dBFS",
                    LogLevel.INFO
                )
                ui.notify(f"Settings configured! Audio threshold set to {int(t_val)} dBFS", type='positive')

            ui.button("Configure", on_click=ConfigureSettings).props('color=primary icon=save')

    with ui.tab_panel('l'):
        ui.label("System Logs")
        log=ui.log(max_lines=10).classes('w-full h-40')



async def UpdateLog(mesg:str):
    log.push(mesg)

logSub=LogSubscriber(zenoh_session=zenoh_session,topic="syslogs",handler=UpdateLog,loop=core.loop)


"""Video Frame Update Functions"""
def UpdateVidFrame1():
    global vidLatency1
    frame1=videoStream1.GetVideoFrame()
    bufLen1=videoStream1.GetVideoBufferDuration_ms()
    if frame1 is not None:
        vidPlayer1.set_source(frame1[0])
        avDrift1.SetVideoTimestamp(frame1[2])
        avDrift1.SetAudioTimestamp(audio1.GetLatestTimestamp())
        payload=pandas.DataFrame({
            'measurement':"latency",
            'video1_latency':[float(frame1[1])],
            'video1_bufflen':bufLen1
        })

        if avDrift1.GetAVDrift()is not None:
            payload['video1_avDrift']=float(avDrift1.GetAVDrift())

        zQuestDB.AppendRow(pdDataFrame=payload,tableName="av_frontend_video1")
ui.timer(0.0167,UpdateVidFrame1)

def UpdateVidFrame2():
    global vidLatency2
    frame2=videoStream2.GetVideoFrame()
    bufLen2=videoStream1.GetVideoBufferDuration_ms()
    if frame2 is not None:
        vidPlayer2.set_source(frame2[0])
        avDrift2.SetVideoTimestamp(frame2[2])
        avDrift2.SetAudioTimestamp(audio2.GetLatestTimestamp())
        payload=pandas.DataFrame({
            'measurement':"latency",
            'video2_latency':[float(frame2[1])],
            'video2_bufflen':bufLen2,
        })

        if avDrift2.GetAVDrift()is not None:
            payload['video2_avDrift']=float(avDrift2.GetAVDrift())
        
        zQuestDB.AppendRow(pdDataFrame=payload,tableName="av_frontend_video2")  
ui.timer(0.0167,UpdateVidFrame2)

def UpdateVidFrame3():
    global vidLatency3
    frame3=videoStream3.GetVideoFrame()
    bufLen3=videoStream1.GetVideoBufferDuration_ms()
    if frame3 is not None:
        vidPlayer3.set_source(frame3[0])
        avDrift3.SetVideoTimestamp(frame3[2])
        avDrift3.SetAudioTimestamp(audio3.GetLatestTimestamp())
        payload=pandas.DataFrame({
            'measurement':"latency",
            'video3_latency':[float(frame3[1])],
            'video3_bufflen':bufLen3
        })
        zQuestDB.AppendRow(pdDataFrame=payload,tableName="av_frontend_video3")

        if avDrift3.GetAVDrift()is not None:
            payload['video3_avDrift']=float(avDrift3.GetAVDrift())

ui.timer(0.0167,UpdateVidFrame3)

def UpdateSwitchedFrame():
    switchedFrame=multiVideoSteam.GetVideoFrame()
    if switchedFrame is not None:
        vidPlayerSwitched.set_source(switchedFrame)
ui.timer(0.0167,UpdateSwitchedFrame)

"""Audio Playback Function - broadcasts frames to browser WebSocket clients"""
audio_streams = {
    1: audio1,
    2: audio2,
    3: audio3,
}

# Total latency (ms) from audio source timestamp to JS Web Audio speaker playout
audio_player_latency = {
    1: None,
    2: None,
    3: None,
}

async def _receive_player_latency(websocket: WebSocket, stream_id: int):
    try:
        while True:
            data = await websocket.receive_bytes()
            if len(data) == 8:
                total_diff_ms = struct.unpack('<d', data)[0]
                print(f"[Debug]  Websocket Audio {stream_id} Latency: {total_diff_ms} ms.")
                audio_player_latency[stream_id] = round(total_diff_ms, 2)
            else:
                print(f"Received non-8-byte message from stream {stream_id}: length {len(data)}")
    except (WebSocketDisconnect, asyncio.CancelledError):
        pass
    except Exception as e:
        print(f"Audio WebSocket latency receive {stream_id} error: {e}")

@app.websocket('/audio-stream/{stream_id}')
async def audio_stream_endpoint(websocket: WebSocket, stream_id: int):
    target_stream = audio_streams.get(stream_id)
    if not target_stream:
        await websocket.close(code=1003, reason=f"Invalid stream ID {stream_id}")
        return

    await websocket.accept()
    recv_task = asyncio.create_task(_receive_player_latency(websocket, stream_id))
    try:
        while True:
            frame_data = target_stream.GetAudioFrame()
            if frame_data is not None:
                payload, aLatency, timestamp = frame_data
                if payload is not None and len(payload) > 0:
                    raw_audio_bytes = payload.tobytes() if isinstance(payload, np.ndarray) else payload
                    audio_ts_ms = timestamp.timestamp() * 1000.0 if timestamp is not None else time.time() * 1000.0
                    header = struct.pack('<d', audio_ts_ms)
                    await websocket.send_bytes(header + raw_audio_bytes)
                await asyncio.sleep(0.005)
            else:
                await asyncio.sleep(0.01)
    except (WebSocketDisconnect, asyncio.CancelledError):
        pass
    except Exception as e:
        print(f"Audio WebSocket stream {stream_id} error: {e}")
    finally:
        recv_task.cancel()

# Backwards compatibility endpoint for default /audio-stream -> stream 1
@app.websocket('/audio-stream')
async def audio_stream_default(websocket: WebSocket):
    await audio_stream_endpoint(websocket, 1)

def dbfs_to_rms(dbfs, min_db=-60.0, max_db=0.0):
    if dbfs is None or dbfs <= min_db:
        return 0.0
    if dbfs >= max_db:
        return 9.0
    return max(0.0, min(1.0, (dbfs - min_db) / (max_db - min_db)))

def update_mic_badges(badges, selected_id):
    for mic_num, badge in badges.items():
        if mic_num == selected_id:
            badge.props('color=primary text-color=white')
        else:
            badge.props('color=grey-4 text-color=dark')
        badge.update()

def PrintVolumes():
    dbfs1=videoStream1.GetDBFSVolume()
    dbfs2=videoStream2.GetDBFSVolume()
    dbfs3=videoStream3.GetDBFSVolume()
    line_plot.push([datetime.now()],[[dbfs1],[dbfs2],[dbfs3]], y_limits=(-60,0))

    # Update badge widget states
    loudest_mic = int(multiVideoSteam.GetLoudestMicrophone())
    update_mic_badges({1: loudest_badge1, 2: loudest_badge2, 3: loudest_badge3}, loudest_mic)
    update_mic_badges({1: vid1_badge1, 2: vid1_badge2, 3: vid1_badge3}, multiVideoSteam.micNo1)
    update_mic_badges({1: vid2_badge1, 2: vid2_badge2, 3: vid2_badge3}, multiVideoSteam.micNo2)
    update_mic_badges({1: vid3_badge1, 2: vid3_badge2, 3: vid3_badge3}, multiVideoSteam.micNo3)

    # Dynamic volume adjustment based on threshold: 100% (1.0) above threshold, 50% (0.5) below
    thresh1 = audio1.IsAudioAboveThresh()
    thresh2 = audio2.IsAudioAboveThresh()
    thresh3 = audio3.IsAudioAboveThresh()

    thresh_badge1.props(f'color={"positive" if thresh1 else "negative"}')
    thresh_badge2.props(f'color={"positive" if thresh2 else "negative"}')
    thresh_badge3.props(f'color={"positive" if thresh3 else "negative"}')
    thresh_badge1.update()
    thresh_badge2.update()
    thresh_badge3.update()

    vol1 = 1.0 if thresh1 else 0.5
    vol2 = 1.0 if thresh2 else 0.5
    vol3 = 1.0 if thresh3 else 0.5
    ui.run_javascript(f"setAudioVolume(1, {vol1}); setAudioVolume(2, {vol2}); setAudioVolume(3, {vol3});")
ui.timer(0.1,PrintVolumes)




'''Clean App Shutdown Routine'''
def app_cleanup_routine():
    try:
        videoStream1.Shutdown()
        videoStream2.Shutdown()
        videoStream3.Shutdown()
        audio1.Shutdown()
        audio2.Shutdown()
        audio3.Shutdown()
        logPublisher.Shutdown()
        #multiVideoStream.Shutdown()
        #Close Zenoh Session
        zenoh_session.close()
        zQuestDB.Shutdown()
    except Exception as e:
        print(f"Error shutting process: {e}")
    finally:
        os._exit()

#Routine to perform when app is shutting down.
app.on_shutdown(app_cleanup_routine)
ui.run(reload=False,show=False,on_air=False)
