import pandas as pd
import matplotlib.pyplot as plt
import seaborn as sns

# 1. Loading CSV Files
df_rtsp_h264=pd.read_csv("av_to_rtsp_log_h264.csv")
df_rtsp_h265=pd.read_csv("av_to_rtsp_log_h265.csv")
df_zenoh=pd.read_csv("zenoh_log.csv")


video_col="Video Latency (ms)"
audio_col="Audio Latency (ms)"
avDrift_col="AV Drift (ms)"

# 2. Regroup data based on metric
df_video=pd.DataFrame({
    "H.264":df_rtsp_h264[video_col],
    "H.265":df_rtsp_h265[video_col],
    "Zenoh":df_zenoh[video_col]
})

df_audio=pd.DataFrame({
    "H.264":df_rtsp_h264[audio_col],
    "H.265":df_rtsp_h265[audio_col],
    "Zenoh":df_zenoh[audio_col]
})

df_drift=pd.DataFrame({
    "H.264":df_rtsp_h264[avDrift_col],
    "H.265":df_rtsp_h265[avDrift_col],
    "Zenoh":df_zenoh[avDrift_col]
})


# --- Plotting the DataFrames ---

# Set up a 1x3 grid of subplots so you can see them all side-by-side
fig, axes = plt.subplots(1, 3, figsize=(15, 5), sharey=False)
sns.set_theme(style="whitegrid")

# Plot 1: Video Latency
sns.boxplot(data=df_video, ax=axes[0], palette="Set2")
axes[0].set_title('Video Latency (ms)')
axes[0].set_ylabel('Time (ms)')

# Plot 2: Audio Latency
sns.boxplot(data=df_audio, ax=axes[1], palette="Set2")
axes[1].set_title('Audio Latency (ms)')

# Plot 3: AV Drift
sns.boxplot(data=df_drift, ax=axes[2], palette="Set2")
axes[2].set_title('AV Drift (ms)')

fig.suptitle("Non Distributed Video Streaming Metrics (PC Only)")

# Adjust layout and show the plots
plt.tight_layout()
plt.savefig('non_distributed_streaming.png', dpi=300, bbox_inches='tight')