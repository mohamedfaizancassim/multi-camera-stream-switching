 SELECT
        f.timestamp,
        m.audio1_latency AS source_latency,
        m.audio1_buffer AS buffer_length,
        f.audio_latency AS frontend_latency,
        (m.audio1_latency + m.audio1_buffer + frontend_latency) AS e2e_latency
    FROM av_frontend_audio f
    ASOF JOIN av_mixer_audio1_metrics m
    ORDER BY f.timestamp DESC
    LIMIT 100;
