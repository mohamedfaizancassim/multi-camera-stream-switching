import pandas as pd
import seaborn as sns
import matplotlib.pyplot as plt
#============================================
#   1. Importing data from CSV Files
#============================================
# H.264
h264_lLoopback_df=pd.read_csv("av_to_rtsp_h264_log_lLoopback.csv").assign(Source="Local",Protocol="H.264")
h264_bRaspberryPi_df=pd.read_csv("av_to_rtsp_h264_log_bRaspberryPi.csv").assign(Source="RasberryPi",Protocol="H.264")

# H.265
h265_lLoopback_df=pd.read_csv("av_to_rtsp_h265_log_lLoopback.csv").assign(Source="Local",Protocol="H.265")
h265_bRaspberryPi_df=pd.read_csv("av_to_rtsp_h265_log_bRaspberryPi.csv").assign(Source="RasberryPi",Protocol="H.265")

# Zenoh
zenoh_lLoopback_df=pd.read_csv("zenoh_log_lLocalLoopback.csv").assign(Source="Local",Protocol="Zenoh")
zenoh_bRaspberryPi_df=pd.read_csv("zenoh_log_lLocalLoopback.csv").assign(Source="RasberryPi",Protocol="Zenoh")

#Fields
video_latency="Video Latency (ms)"
audio_latency="Audio Latency (ms)"
av_drift="AV Drift (ms)"

#============================================
#   2. Data Sorting
#============================================
df_all=pd.concat([
    h264_lLoopback_df,
    h264_bRaspberryPi_df,
    h265_lLoopback_df,
    h265_bRaspberryPi_df,
    zenoh_lLoopback_df,
    zenoh_bRaspberryPi_df
])

#============================================
#   3. Display
#============================================
plt.figure(figsize=(10, 6))
sns.boxplot(data=df_all, x='Protocol', y='Video Latency (ms)', hue='Source')
plt.title('Video Latency: Local vs Raspberry Pi by Protocol')
plt.show()