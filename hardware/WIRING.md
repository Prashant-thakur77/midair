# Wiring

Low voltage only. The line is a model: the only energy source is a 24 V DC
bench supply with a current limit and a fuse on its output; the three-phase
"line" peaks at about 12 V. Nothing in this rig connects to mains. Keep the
ground plate on a tile.

Pin numbers below are the ones the firmware uses (`firmware/station/board.h`,
`firmware/farend/main.c`). The ADC channel for each pin comes from the
STM32H743 datasheet; check each against the NUCLEO-H743ZI2 user manual
(UM2407) before soldering. Photos of the finished rig go in `hardware/photos/`.

## Station box: NUCLEO-H743ZI2

| Signal | Nucleo pin | Connector | Goes to |
|---|---|---|---|
| IN1 / IN2 / IN3 (SPWM, 20 kHz) | PE9 / PE11 / PE13 (TIM1 CH1-3) | Zio D6 / D5 / D3 | DRV8313 IN1 / IN2 / IN3 |
| Driver enable | PF13 | Zio D7 | DRV8313 EN1, EN2, EN3 (tied) |
| Driver sleep | PF12 | Zio D8 | DRV8313 nSLEEP |
| Main contact ("breaker") | PD14 | Zio D10 | relay channel 1 input (high = closed) |
| Probe contact (through 100 ohm) | PD15 | Zio D9 | relay channel 2 input (high = closed) |
| Hardwired line from the Pi | PF14 (EXTI, pull-up) | Zio D4 | opto-coupler transistor (collector to PF14, emitter to GND) |
| Break wire | PF15 (EXTI, pull-up) | Zio D2 | thin enamelled loop to GND through the span clamp |
| Ia / Ib / Ic | PA3 / PC0 / PB1 (ADC1 INP15 / INP10 / INP5) | A0 / A1 / A3 | INA240A2 outputs (50 mOhm shunts) |
| I_plate (ground truth) | PA6 (ADC1 INP3) | Zio D12 | INA240A2 on the ground-plate return |
| Va / Vb / Vc | PF3 / PF5 / PF10 (ADC3 INP5 / INP4 / INP6) | morpho / A5 | 1:12 dividers into MCP6002 buffers biased at 1.65 V |
| Ethernet | on-board RJ45 (LAN8742A, RMII) | | process-bus switch |
| Serial | ST-LINK virtual COM (USART3, 115200) | USB | laptop: commands and the timing log |

LEDs: green LD1 = main contact closed, red LD3 = open, yellow LD2 = alarm
(TRIP dataset lost, hardwired line static, or never heard from the relay).

Power-up state: both contacts open and the source off, until the relay's TRIP
dataset gives a close permit.

## DRV8313 and the line

- VM = 24 V (fused, current-limited supply). OUT1..3 -> 1 mH inductor -> 10 uF film
  capacitor to the neutral rail per phase (cut-off about 1.6 kHz), so the line
  carries a 50 Hz sine, not the PWM.
- Main relay contacts in series with each phase after the filter; the probe relay
  bridges the main contacts through a 100 ohm resistor per phase.
- Shunts (50 mOhm) in each phase after the relays; one more in the ground-plate return.

## Hardwired trip line: Pi 5 -> station box

- Pi 5 GPIO17 -> 1 kOhm -> opto-coupler LED anode; LED cathode -> Pi GND.
- Opto transistor: collector -> Nucleo PF14 (internal pull-up), emitter -> Nucleo GND.
- `lockoutd --gpio 17` drives it. The line toggles: every 5 ms while the feeder
  may stay closed, every 20 ms while it must be open. No edges for 40 ms means
  the Pi is down or the wire is cut; in fire season the box then opens.
  Polarity does not matter, only the spacing of edges.

## Far-end node: W5500-EVB-Pico

| Signal | Pico pin | Goes to |
|---|---|---|
| Va / Vb / Vc | GP26 / GP27 / GP28 (ADC0-2) | 1:12 dividers into MCP6002 buffers biased at 1.65 V, at the end of the branch |
| W5500 SPI | GP16 MISO, GP17 CS, GP18 SCK, GP19 MOSI, GP20 RST | on the EVB board |
| Ethernet | on-board RJ45 | process-bus switch |
| Serial | UART0 GP0 TX / GP1 RX, 115200 | debug probe |

## Process bus

Pi 5 (eth0), station box, far-end node and the capture laptop on one
unmanaged gigabit switch. No IP configuration is needed: SV and GOOSE are
plain Ethernet frames.
