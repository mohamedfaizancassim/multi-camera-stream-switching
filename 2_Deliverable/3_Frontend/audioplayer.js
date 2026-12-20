(() => {
  if (window._audioplayer_loaded) {
    return;
  }
  window._audioplayer_loaded = true;

  console.log("[audioplayer] audioplayer.js script loaded into browser");

  let audioCtx = null;
  let nextPlayTime = 0;
  const sampleRate = 44100; // Match the samplerate of your source stream (44100 Hz)

  let activeWs = null;

  async function startAudio() {
    console.log("[audioplayer] startAudio() called");
    try {
      if (!audioCtx) {
        audioCtx = new (window.AudioContext || window.webkitAudioContext)({
          sampleRate: sampleRate,
        });
        console.log(
          "[audioplayer] AudioContext created with sampleRate:",
          audioCtx.sampleRate,
          "state:",
          audioCtx.state,
        );
      }

      if (audioCtx.state === "suspended") {
        await audioCtx.resume();
        console.log(
          "[audioplayer] AudioContext resumed, state:",
          audioCtx.state,
        );
      }

      nextPlayTime = audioCtx.currentTime;

      if (activeWs && (activeWs.readyState === WebSocket.OPEN || activeWs.readyState === WebSocket.CONNECTING)) {
        console.log("[audioplayer] WebSocket already open/connecting, skipping reconnect");
        return;
      }

      const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
      const wsUrl = `${protocol}//${window.location.host}/ws/audio`;
      console.log("[audioplayer] Connecting WebSocket to:", wsUrl);
      const ws = new WebSocket(wsUrl);
      activeWs = ws;
      ws.binaryType = "arraybuffer";

      ws.onopen = () => {
        console.log("[audioplayer] WebSocket connected successfully");
      };

      ws.onerror = (err) => {
        console.error("[audioplayer] WebSocket error:", err);
      };

      ws.onclose = (event) => {
        console.warn(
          "[audioplayer] WebSocket closed:",
          event.code,
          event.reason,
        );
        activeWs = null;
      };

      let frameCount = 0;
      ws.onmessage = async (event) => {
        if (!audioCtx) return;
        if (audioCtx.state === "suspended") {
          await audioCtx.resume();
        }

        // Convert the incoming binary buffer to Float32Array
        const floatData = new Float32Array(event.data);
        frameCount++;
        if (frameCount % 100 === 1) {
          console.log(
            `[audioplayer] Received audio chunk #${frameCount}, samples:`,
            floatData.length,
          );
        }

        if (floatData.length === 0) return;

        // Create an AudioBuffer for mono channel playback
        const audioBuffer = audioCtx.createBuffer(
          1,
          floatData.length,
          sampleRate,
        );
        audioBuffer.copyToChannel(floatData, 0);

        // Create a buffer source node
        const source = audioCtx.createBufferSource();
        source.buffer = audioBuffer;
        source.connect(audioCtx.destination);

        // Schedule playback sequentially to avoid stuttering/gaps
        const now = audioCtx.currentTime;
        if (nextPlayTime < now) {
          nextPlayTime = now + 0.02; // Small 20ms lead to prevent underruns
        }
        source.start(nextPlayTime);
        nextPlayTime += audioBuffer.duration;
      };
    } catch (err) {
      console.error("[audioplayer] Failed to start audio:", err);
    }
  }

  window.startAudio = startAudio;
})();
