# Build instructions

## Desktop simulation (SDL2)

Requires SDL2. On macOS: `brew install sdl2`

```bash
cmake -B build && cmake --build build
./build/hot_plate_sim --scale=2 --speed=5   # 2× pixels, 5× sim speed
./build/hot_plate_sim --help                # full key mapping
```

## Firmware (ESP-IDF / ESP32-C3)

Requires [ESP-IDF v5.x](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/get-started/).

```bash
cd firmware
idf.py set-target esp32c3
idf.py build
```

Flash to hardware:

```bash
idf.py -p /dev/ttyUSB0 flash monitor
```

### Stub sensors (default)

`sdkconfig.defaults` enables `CONFIG_HOTPLATE_STUB_SENSORS=y`, which replaces the real SPI
thermocouple reads with the same software thermal model used by the SDL sim. The full control
loop runs and emits UART telemetry. Useful for QEMU and bench testing without hardware.

To build for real hardware, remove that line from `sdkconfig.defaults` or toggle it off via:

```bash
idf.py menuconfig   # Hot Plate → Stub sensors
```

## QEMU emulation

Requires [espressif/qemu](https://github.com/espressif/qemu) (`qemu-system-riscv32` with ESP32-C3 support).

```bash
cd firmware
idf.py build
idf.py merge-bin -o build/flash.bin
qemu-system-riscv32 -nographic -machine esp32c3 \
  -drive file=build/flash.bin,if=mtd,format=raw
```

With stub sensors enabled the control loop runs fully. UART output appears on stdout:

```
I (500) main: phase=PREHEAT    T1= 38.2  T2= 37.8  SP= 42.5  pwr= 85%  t=5s
```

Press `Ctrl-A X` to quit QEMU.
