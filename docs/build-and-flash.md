[← Back to docs](README.md) · [← Back to root](../README.md)

# Build and flash

How to build the simulator for your Mac (host build) and for the Pico 2 (firmware), put the firmware on the board, and open the terminal. For the breadboard itself, see [wiring.md](wiring.md).

Status: the firmware has been built, flashed and run on a Pico 2, and every hardware check in the root README's status table has passed.

## 1. Prerequisites

| Need | How the project finds it | Notes |
| --- | --- | --- |
| Pico SDK (I tested with 2.3.0) | `PICO_SDK_PATH` (CMake variable or environment); if unset, `../pico-dev/pico-sdk` next to this repository | <https://github.com/raspberrypi/pico-sdk> |
| Arm GNU Toolchain `arm-none-eabi` (I tested with 15.2.rel1) | `PICO_TOOLCHAIN_PATH`, the folder that contains `bin/arm-none-eabi-gcc`; if unset, `../pico-dev/arm-gnu-toolchain-15.2.rel1-darwin-arm64-arm-none-eabi`. A toolchain already on your `PATH` also works | <https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads> |
| CMake 3.13 or newer | on your `PATH` | For example `brew install cmake`. |
| picotool (optional) | `-Dpicotool_DIR=<folder containing picotool-config.cmake>` | Without it the SDK downloads and builds picotool the first time you configure, which needs network access. I have not tested that route for this project. |
| A C11 compiler | on your `PATH` | Host build only (Apple clang or gcc). |

The sibling `../pico-dev` layout is only a convenience default. If you keep the SDK somewhere else, set the two variables before configuring:

```sh
export PICO_SDK_PATH=/path/to/pico-sdk
export PICO_TOOLCHAIN_PATH=/path/to/arm-gnu-toolchain
```

## 2. Host build (no hardware)

```sh
cmake -S . -B build/host -DSWITCHSIM_PLATFORM=host
cmake --build build/host
ctest --test-dir build/host --output-on-failure
./build/host/switchsim_host
```

`ctest` runs 11 tests: nine unit-test programs and two end-to-end scripts that pipe console commands into the real program. On the host the ports are simulated, so use `plug 1`, `unplug 1` and so on instead of LEDs. Type `help` for the commands.

## 3. Pico build

```sh
cmake -S . -B build/pico                      # optionally -Dpicotool_DIR=/path/to/picotool
cmake --build build/pico
```

The result is `build/pico/switchsim.uf2` (about 150 KB). The board defaults to `pico2` (RP2350, not the wireless model); pass `-DPICO_BOARD=...` to override.

The `-Dpicotool_DIR` flag makes the SDK reuse a picotool you have already built (any earlier Pico project's `build/_deps/picotool` folder works). Without it, the SDK downloads and builds picotool itself the first time, which needs network access.

## 4. Flash

1. Unplug the USB cable.
2. Hold the BOOTSEL button on the board.
3. While holding it, plug the USB cable into the Mac, then release the button.
4. A drive appears. List the candidates with `ls /Volumes/`; on macOS it is usually named `RP2350`.
5. Copy the firmware onto it:

   ```sh
   cp build/pico/switchsim.uf2 /Volumes/RP2350/
   ```

   Use the name you saw in step 4. The drive disappears and the board reboots into the firmware.

### Reflashing without the BOOTSEL button

Once this firmware is running you do not need to unplug anything to flash a new build. The Pico SDK's USB serial code reboots the board into BOOTSEL mode when the serial port is opened at 1200 baud:

1. Close `screen` if it is open (only one program can hold the port).
2. Ask for the reboot. Use the device name `ls /dev/cu.usbmodem*` shows:

   ```sh
   stty -f /dev/cu.usbmodem1101 1200
   ```

3. The `RP2350` drive appears within a few seconds. Copy the firmware as in step 5 above.

This is how I flashed the tuned sensor thresholds during development. If the firmware has crashed or the port is missing, fall back to the BOOTSEL button.

## 5. Connect to the serial terminal

```sh
ls /dev/tty.usbmodem*
screen /dev/tty.usbmodem<name> 115200
```

Replace `<name>` with what `ls` printed. The firmware sends its text over USB serial, so the `115200` is only a formality that `screen` wants. To leave `screen`: Ctrl-A, then K, then y.

At boot the firmware waits until a terminal is connected before it prints anything (`platform_init` blocks until a program has the USB serial port open, then pauses half a second). After that, every time a terminal connects later (for example you close `screen` and open it again, or open it long after the board booted) the main loop notices and prints the banner, the current `ports` table and the `switch>` prompt again. While no terminal is attached, port events stay queued and are handled after the greeting, so an LED plugged in with nobody watching lights up only when a terminal attaches. Arrow keys and other special keys are ignored by the console (there is no command history).

## 6. First-session checklist

Do these in order. Stop at the first one that fails and use the troubleshooting table.

1. The banner appears ("Pico Switch Simulator") with a wiring summary listing Port 1 = GP26, Port 2 = GP27, Port 3 = GP28.
2. Type `help`. You see the command list.
3. With no LEDs in any slot, type `adc`. Each of the three ports must read above 3650 and be classified "empty slot". On my board they read 3913 to 3962.
4. Push an LED into slot 1 and run `adc` again. Port 1 must read below 3500 ("LED present"). See [wiring.md](wiring.md) for typical values per LED colour.
5. With the LED in, after about a tenth of a second the terminal starts narrating "Port 1: link detected", and the LED lights.
6. Answer the two identity prompts (or press Enter for the defaults). The story continues through the MAC address, learning and a gateway ping.
7. Pull the LED out. You should see "Port 1: link lost" and the LED goes dark.
8. No wiring yet? `demo` runs the whole tour without LEDs, and `plug 1` / `unplug 1` act like inserting and removing an LED. `auto 1` hands a port back to the real sensor.

## 7. Rebuilding after changes

- Edited the contents of an existing `.c` or `.h` file: just run `cmake --build build/pico` (or `build/host`). Re-run nothing else.
- Added, removed or renamed a source file, or added a test: edit the file lists in `CMakeLists.txt` (sources are listed explicitly, there is no globbing) and re-run the configure step, the `cmake -S . -B ...` line. Then build.
- Changed a `-D` option (platform, picotool path) or moved the SDK: re-run the configure step. If it still behaves strangely, delete the build folder (`rm -rf build/pico`) and configure again.
- After flashing a new build, the board reboots into it. You do not need to reconnect `screen`, but if the port disappears and comes back with a different name, run `ls /dev/tty.usbmodem*` again.
- Changed pins or thresholds in `include/config.h`: rebuild and flash. See [architecture.md](architecture.md) for what else depends on the pins.

## 8. Troubleshooting

| Symptom | Likely cause | What to do |
| --- | --- | --- |
| No `/dev/tty.usbmodem*` | The board is still in BOOTSEL (drive) mode, the cable is power-only, or the firmware did not start | Use a data USB cable. Unplug and replug without holding BOOTSEL. If it only ever shows up as a drive, the `.uf2` copy may not have finished: copy it again. |
| No `/dev/tty.usbmodem*`, yet the board is listed as "Pico" under USB in System Information | macOS is waiting for you to approve the accessory. The running firmware is a different USB device from the BOOTSEL drive, so macOS asks again. This happens on the first flash of a new firmware | Click Allow on the "Allow accessory to connect?" prompt. If no prompt is showing, unplug and replug the board (without BOOTSEL) while the Mac is unlocked. |
| No drive in `/Volumes` | BOOTSEL was not held while plugging in, or the cable is power-only | Unplug, hold BOOTSEL, plug in, release. Try another cable or port. Run `ls /Volumes/` again; the name may not be `RP2350`. |
| picotool not found / CMake tries to download or build picotool | `-Dpicotool_DIR` missing or pointing at a folder that does not exist | Check that the folder you pass contains `picotool-config.cmake` (or drop the flag and let the SDK build picotool, which needs network access). Delete `build/pico` after fixing it, then configure again. |
| Compiler or SDK not found at configure time | The sibling `../pico-dev` folders are not where `CMakeLists.txt` looks | Set `PICO_SDK_PATH` and `PICO_TOOLCHAIN_PATH` to the real locations before configuring. |
| Blank terminal after `screen` opens | The banner and `ports` table print on every connection, so a blank screen means this `screen` is not talking to the board: you opened the wrong device, or another program (an old `screen`, a serial monitor) holds the port | Close other `screen` sessions (`screen -ls`). Check `ls /dev/tty.usbmodem*` and use the name it shows. Press Enter: a working console prints a `switch>` prompt. |
| Terminal opens but typed text does nothing or looks wrong | The board is not running this firmware (for example an older program) | Reflash `switchsim.uf2` and reconnect. |
| Every typed character appears twice | Both the firmware and the terminal are echoing (the firmware echoes what you type itself, because a USB serial terminal does not draw keystrokes) | Turn off local echo in the terminal program. `screen` does not echo locally, so doubled text there usually means two programs are attached to the same port. |
| Garbled characters | Another program is reading the same port, or you opened the wrong device. The `115200` figure does not matter for USB serial | Close other sessions, reopen `screen` on the right device. |
| Link never detected with an LED in | See the table in [wiring.md](wiring.md) (LED backwards, loose wire, blue or white LED needing a higher threshold) | Run `adc` and compare the numbers with the thresholds 3500 and 3650. |
