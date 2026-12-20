# Multi Camera Stream Switching

# Summary
Multi Camera Stream Switching is an intelligent distributed audio-visual system that dynamically switches active video streams based on microphone loudness (dBFS). Designed for multi-camera setups running on edge devices (such as Raspberry Pis), the system captures, processes, mixes, and streams audio/video in real-time using Eclipse Zenoh for high-performance low-latency communication and QuestDB, SysLogs for metrics and logging respectively.

# System Architecture & Components

The project is organized into three main deliverable modules:

![Deployment Diagram](assets/deployment_diagram.png)

<mark>**Important**: Deployment of the components should follow the deployment diagram above.</mark>
<mark>The links next to the app titles gives detailed instructions on how to prepare the environment, compile and build the apps.


1. **[Audio Visual Publisher](2_Deliverable/1_AudioPublisher/README.md)**:
   - C++ application running on each Raspberry Pi / edge node.
   - Captures camera video and microphone audio.
   - Computes real-time audio loudness (dBFS) and publishes audio, video, and metrics over Zenoh to QuestDB and downstream services.

2. **[Multi-Camera Middleware / Mixer](2_Deliverable/2_MultiCamMiddleware/README.md)**:
   - C++ backend middleware that subscribes to audio and dBFS telemetry across all edge nodes.
   - Applies selective audio signal processing and mixing.
   - Identifies the loudest microphone in real-time, determines the active camera stream, and publishes system events to journalctl/telemetry.

3. **[Web Frontend](2_Deliverable/3_Frontend/README.md)**:
   - Web application built with Python (NiceGUI, FastAPI) and Zenoh.
   - Allows users to monitor individual camera feeds as well as the dynamically switched active video stream.
   - Features an integrated web audio player using the Web Audio API and WebSockets for real-time mixed audio playback.
   - Provides pairing controls between microphones and cameras, distributed log viewing, and time-series performance/drift metrics.

# App Startup Order
Start the apps in the following order to ensure full telemetry capture. 

1. **[Multi-Camera Middleware / Mixer](2_Deliverable/2_MultiCamMiddleware/README.md)**
2. **[Web Frontend](2_Deliverable/3_Frontend/README.md)**
3. **[Audio Visual Publisher](2_Deliverable/1_AudioPublisher/README.md)**

# Data Loggging & Metrics
QuestDb is used for quantitative loggin, whilst SysLogs is used for qualitative logging. 

## Steps to Install QuestDb
The following steps only have to be performed once. 

1. Run the following command:
    ```bash
    curl -L https://github.com/questdb/questdb/releases/download/10.1.0/questdb-10.1.0-rt-linux-x86-64.tar.gz -o questdb.tar.gz
    ```
2. Extract the downloaded archive:
    ```bash
    tar -xzf questdb.tar.gz
    ```
3. Navigate into the extracted archive and start QuestDB:
    ```bash
    ./questdb.sh start 
    ```
4. Acess the  [QuestDB Console](http://127.0.0.1:9000).

## Acessing SysLogs
In order to acess the qualitative logs, open up a terminal window (ctrl+alt+T) and enter the following:
```
#To view logs (with scrolling)
journalctl -t multicamera -f

#To Clear logs 
sudo journalctl --rotate 
```
The logs should show up like bellow:

![Syslogs](assets/syslogs.png)

# System Dependencies

The system comprises three main sub-components spanning edge nodes (Raspberry Pi / Linux) and the central host PC. Each component requires specific system-level and build dependencies.

## 1. General Requirements
- **Operating System:** Linux (Debian / Ubuntu recommended; tested on Raspberry Pi OS 64-bit / Ubuntu).
- **Core Build Tools:** `build-essential` (GCC / G++ 11+ supporting C++20), `cmake` (>= 3.16), `pkg-config`, `git`, `curl`, `ca-certificates`.
- **Rust Toolchain:** `rustc` and `cargo` (required to compile `zenoh-c` and QuestDB ILP client). Install via `curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh`.
- **Python Environment:** Python 3.14+ managed via [uv](https://astral.sh/uv).
- **External Services:**
  - **QuestDB:** Version 10.1.0+ (requires Java / RT package for Linux x86_64 / aarch64).
  - **systemd / journald:** For qualitative syslogging.
  - **Cloudflare Tunnel (`cloudflared`):** (Optional) For remote access to the Web Frontend.
- **Mikrotik Switch with configuration**
    1. Download the [Mikrotik configuration file](assets/Faizan_MutiCamera.backup)
    2. Upload the configuration. 
    3. Apply the configuration. 



---

## 2. Component Dependency Matrix

| Component | Target Machine | Key System Packages & Libraries | Installation Method |
| :--- | :--- | :--- | :--- |
| **Audio Visual Publisher** (`av_pub`) | Edge Node (Raspberry Pi) | • `build-essential`, `cmake`, `pkg-config`, `git`, `curl`<br>• `libopencv-dev`<br>• `libasound2-dev` (ALSA)<br>• `librnnoise-dev` (or built from source via autoconf/libtool)<br>• `zenoh-c` & `zenoh-cpp` (v1.9.0)<br>• `rigtorp::SPSCQueue`<br>• `questdb_client` (ILP C/C++ client) | Run `sudo ./install_prerequisites.sh` in [`2_Deliverable/1_AudioPublisher`](2_Deliverable/1_AudioPublisher/install_prerequisites.sh) |
| **Multi-Camera Middleware** (`av_sub`) | Central PC / Host | • `build-essential`, `cmake`, `pkg-config`, `git`, `curl`<br>• `libasound2-dev` (ALSA)<br>• `miniaudio`<br>• `zenoh-c` & `zenoh-cpp` (v1.9.0)<br>• `rigtorp::SPSCQueue`<br>• `questdb_client` (ILP C/C++ client) | Run `sudo ./install_prerequisites.sh` in [`2_Deliverable/2_MultiCamMiddleware`](2_Deliverable/2_MultiCamMiddleware/install_prerequisites.sh) |
| **Web Frontend** | Central PC / Host | • Python (>= 3.14)<br>• `uv` package manager<br>• Python packages: `nicegui`, `eclipse-zenoh`, `questdb`, `sounddevice`, `numpy`, `pandas`, `matplotlib`, `audioop-lts`<br>• `cloudflared` (optional, for remote sharing) | Managed via `uv run main_frontend.py` in [`2_Deliverable/3_Frontend`](2_Deliverable/3_Frontend) |

---

# Known Limitations

The following limitations apply across the respective sub-components of the system:

### 1. Audio Visual Publisher (`av_pub` / Edge Nodes)
- **Single Camera per Edge Node:** Only **one camera** should be connected to each Raspberry Pi running `av_pub`.
- **Single Process Instance:** Only one instance of `./av_pub` can be executed per Raspberry Pi.
- **Hardware Disconnection:** The **USB microphone** dongle must **not** be disconnected or re-plugged during runtime.
- **Startup Order:** **AV Publisher 1** should be started first before launching the other two edge camera nodes.
- **OS Requirement:** Must be run on a **Linux**-based operating system (e.g., Raspberry Pi OS 64-bit / Debian).

### 2. Multi-Camera Middleware / Mixer (`av_sub` / Central Host)
- **Local QuestDB Requirement:** **QuestDB** must be installed and running on the **same** PC/Laptop that executes `./av_sub`.
- **Single Process Instance:** Only **one** instance of `./av_sub` may run on the host machine.
- **OS Requirement:** Must be run on a **Linux**-based operating system.

### 3. Web Frontend (`main_frontend.py` / Central Host)
- **QuestDB Colocation:** Requires **QuestDB** to be accessible on the host machine.
- **Single Process Instance:** Only **one** instance of the frontend application should run per host PC/Laptop to prevent port binding and audio stream conflicts.

### 4. Combined Audio Playback
 - There may be added artifacts to the audio playback, but the voice should be mostly intelligible. 



# Contact Info
**Name and Email**: Mohamed Faizan Cassim (m.f.cassim@amrc.co.uk)  
**Working Location**: Digtal Team | AMRC North West



