# Firmware

Two boards, both written in C11 and sharing the relay's SV and GOOSE codec
(`qnx/common/sv.c`, `goose.c`, `ber.c`), so a frame is encoded by the same
code on every device.

| Board | Directory | Image | Role |
|---|---|---|---|
| NUCLEO-H743ZI2 (Cortex-M7) | `station/` | `build-fw/station/station.bin` | sine source, merging unit (SV at 4 kHz), breaker IED (GOOSE TRIP in, BKR out), independent timing |
| W5500-EVB-Pico (RP2040, Cortex-M0+) | `farend/` | `build-fw/farend/farend.uf2` | far-end voltage presence (GOOSE VPRES every 4 ms and on change) |

Every decision either board makes lives in a file with no hardware access,
built and tested on the host by `ctest` (`tests/host/test_fw.c`) and
`pytest` (`tests/py/test_farend_fw.py`):

- `station/st_logic.c`: when to open, close and probe; TAL supervision; the
  hardwired-line decoder; the timing record.
- `farend/fe_logic.c`: half-cycle RMS and the presence rule, the same rule as
  the simulator's far-end model (compared half cycle by half cycle on random
  three-phase voltages, including dead and back-fed open phases).
- `farend/w5500.c`: the W5500 MACRAW driver, tested against a fake chip.

## Build

    scripts/fetch-fw-deps.sh   # Arm GNU Toolchain 14.2, CMSIS, STM32H7 HAL, Pico SDK 2.1 (pinned, checksummed) into .deps/
    scripts/build-fw.sh

## Flash

- Station box: copy `station.bin` to the `NOD_H743ZI2` USB drive the ST-LINK presents.
- Far-end node: hold BOOTSEL while plugging in, copy `farend.uf2` to `RPI-RP2`.

## Serial commands (115200 8N1)

Station box: `status`, `amp <0-1000>` (source amplitude, 1/1000), `freq <mHz>`,
`fire <0|1>` (fire season), `hw <0|1>` (hardwired line wired), `feeder <1-8>`,
`cal <ch> <gain_q16>`, `zero <ch>` (offset from the current reading, inputs at 0).

Far-end node: `status`, `feeder <1-8>`, `node <0-3>`, `phases <mask>`,
`vnom <mV RMS>`, `zero`.

## The timing record

After a break the station box prints one line on its own clock (TIM5, 1 MHz):

    {"timing":{"break_to_trip_rx_us":...,"trip_rx_to_open_us":...,"open_to_izero_us":...,"break_to_izero_us":...,"stnum":...,"reason":1}}

`reason` 1 = GOOSE TRIP, 2 = hardwired line, 3 = relay lost in fire season.
These are the physical end-to-end numbers: measured by a device that is not the relay.

## Not yet run on hardware

Both images build; neither has been flashed. Pin and ADC-channel choices,
PHY start-up, ADC calibration constants and the SPWM amplitude need a bench
check (`docs/PROGRESS.md` 9.5).
