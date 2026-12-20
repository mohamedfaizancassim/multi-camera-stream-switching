# Audio Visual Mixer

## Description
The **Audio Visual Mixer**  is an application that takes in 3.x microphone audio streams, along with their respective dBFS values from the 3 Raspberry Pis, applies selective audio processing, combines the 3 processed audio streams, touts the loudest microphone and publishes multicamera system logs to journalctl. 

## Instalation
1. Install the prerequisits

`sudo ./install_prerequisites.sh`

2. Make a build folder and move into it. 

`mkdir build && cd build`

3. Run CMakeLists.txt and compile the program. 

`cmake .. && make`

4. There should now be the `av_sub` program in the build folder. 

## Running the program
Run the following code from the **build** folder. 

`./av_sub`

## Limitations

1. **QuestDb** should be installed on the **same** PC/Laptop running `./av_sub`. 

2. There can only be **one** instance of `./av_pub` running on the PC / Laptop.

3. Must run on a **Linux** based system. 

## Troubleshooting
- `./install_prerequisites.sh` has some errors when running it. 
    - This might be do to internet connectivity. Verify conectivity with `ping -c 4 1.1.1.1`

    - Rerun the script again. 
## [Navigate to Main](../../README.md)