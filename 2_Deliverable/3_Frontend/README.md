# Multi Camera Frontend

## Description
The **Audio Visual Frontend**  is a wbe-based frontend applicaiton, which allows the user to view: the 3 individual video streams, the switched video stream and distributed system log files by selecting the appropriate tabs. The user can also configure which microphone pairs up with which camera. The user can also listen to the procssed audio stream from a web based audio player located within the web app itself. 

## Instalation
1. Install the UV package manager (if not allready installed)

- For Ubuntu / Linux

`sudo curl -LsSf https://astral.sh/uv/install.sh | sh`

- For Windows
    1. Open Powershell in admin mode. 
    2. Run the following: 
        
        `
powershell -ExecutionPolicy ByPass -c "irm https://astral.sh/uv/install.ps1 | iex"
`

## Running the program
Run the following code from the **same ** folder. 

`uv run main_frontend.py`

## Limitations

1. **QuestDb** should be installed on the **same** PC/Laptop running `./av_sub`. 

2. There can only be **one** instance of the **frontend** running on the PC / Laptop. 


## Access outside PC / Laptop or Network

To share the frontend and live audio stream with remote users without configuring port forwarding or NAT rules, use **Cloudflare Tunnel (`cloudflared`)**. It tunnels both the HTTP web interface and the custom audio WebSocket (`/audio-stream`) over a secure HTTPS/WSS link.

### 1. Install `cloudflared`

Select the command corresponding to your operating system:

- **Linux (Debian / Ubuntu):**
  ```bash
  curl -L --output cloudflared.deb https://github.com/cloudflare/cloudflared/releases/latest/download/cloudflared-linux-amd64.deb
  sudo dpkg -i cloudflared.deb
  ```

- **Linux (Other / Standalone Binary):**
  ```bash
  curl -L --output cloudflared https://github.com/cloudflare/cloudflared/releases/latest/download/cloudflared-linux-amd64
  chmod +x cloudflared
  sudo mv cloudflared /usr/local/bin/
  ```

- **macOS (via Homebrew):**
  ```bash
  brew install cloudflared
  ```

- **Windows (via Winget or Scoop):**
  ```powershell
  # Using Winget (Command Prompt or PowerShell)
  winget install --id Cloudflare.cloudflared

  # Or using Scoop
  scoop install cloudflared
  ```

---

### 2. Run the Tunnel

1. Start the frontend application in your project directory:
   ```bash
   uv run main_frontend.py
   ```

2. In a separate terminal, start a free Cloudflare Quick Tunnel (no account or login required):
   ```bash
   cloudflared tunnel --url http://localhost:8080
   ```

3. Look for the generated URL in the terminal output (e.g. `https://<random-words>.trycloudflare.com`).
4. Share that URL with remote users.

## [Navigate to Main](../../README.md)


