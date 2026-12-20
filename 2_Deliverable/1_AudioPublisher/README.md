# Audio Visual Publisher 

## Description
The **Audio Visual Publisher**  is an application that publishes audio, video and the loudness of a microphone from the connected camera and user-selected microphone; on the **Rasberry Pis** connected to the demonstrator. 

## Instalation
1. Install the prerequisits

`sudo ./install_prerequisites.sh`

2. Make a build folder and move into it. 

`mkdir build && cd build`

3. Run CMakeLists.txt and compile the program. 

`cmake .. && make`

4. There should now be the `av_pub` program in the build folder. 

## Running the program
In order to run the program, there are two pices opf information, the user sould consider: **RaspberryPi / Camera ID** and **QuestDb IP Address**. Run the following code from the **build** folder. 

`./av_pub <id> <quest_db_ip_address>`

## Limitations

1. Only **one camera** is to be connected to a Raspberry Pi running this program. 

2. There can only be one instance of `./av_pub` running per raspberry pi. 

3. The **USB microphone** dongle **should not** be disconnected during runtime. 

4. Must be run on a **Linux** based system.

5. **AV Publisher 1** should be started first before the other two cameras. 

## Troubleshooting
- `./install_prerequisites.sh` has some errors when running it. 
    - This might be do to internet connectivity. Verify conectivity with `ping -c 4 1.1.1.1`

    - Rerun the script again. 

- Camera or Microphone Fails to be picked up.
    
    1. Enumerate USB Devices `lsusb` and check if the camera and microphone are on the list. If they are **not** on the list, **the camera / microphone device itself has issues**. 

    2.  Check `groups`, if your username has access to `audio` and `video` devices. If **not**, follow the following steps.
        1. `newgrp audio`
        2. `newgrp video`
        3. Verify using `groups` again. Audio and video should be visible. 
        4. Reload SSH session. 

## [Navigate to Main](../../README.md)
