[← Back to docs](README.md) · [← Back to root](../README.md)

# Breadboard wiring guide

This guide shows how to build the three front-panel ports of the switch simulator on a breadboard. Each port is a fixed **slot**. The resistor and the ground wire stay in place. You only plug an LED in and pull it out, like plugging in a cable.

Sources for every number in this guide: `src/hal/port_hal_pico.c`, `include/config.h`, the Pico 2 datasheet (RP-008299-DS-2) and the RP2350 datasheet (RP-008373-DS-2). Where a number is calculated, the arithmetic is shown.

## 1. Parts list

Per port:

| Part | Qty |
| --- | --- |
| 220 ohm resistor | 1 |
| LED (red, yellow or green works best) | 1 (the one you plug and unplug) |
| Jumper wire, Pico pin to slot | 1 |
| Jumper wire, slot to Pico GND row | 1 |

Total for three ports:

| Part | Qty |
| --- | --- |
| Raspberry Pi Pico 2 (RP2350, non-wireless) with pin headers, already seated on the breadboard in the kit | 1 |
| Full-size breadboard (830 points, 63 rows) | 1 |
| 220 ohm resistors | 3 |
| LEDs | 3 (one spare is handy) |
| Jumper wires | 6 (2 per port: signal and ground) |
| USB cable | 1 |

There is no separate wire to a power rail. This layout uses no power rail at all. All of this is in the Freenove Basic Starter Kit for Raspberry Pi Pico 2.

## 2. The breadboard map

### How the breadboard is connected inside

The board is used in portrait: row 1 at the top, row 63 at the bottom.

- Each row has holes `a b c d e` on the left half and `f g h i j` on the right half.
- Holes `a-e` of one row are connected to each other. Holes `f-j` of one row are connected to each other.
- The two halves are **not** connected across the centre channel.
- The `- +` rails on the long sides are not used in this guide.

### Where the Pico sits

The kit ships with the Pico 2 already seated at the bottom of the breadboard, in rows 44 to 63. Its two pin rows are in columns `e` (left) and `j` (right). Because the pins fill those columns, holes `f g h i` of those rows are underneath the Pico and cannot be reached. There are no free holes beside column `j`. The only free holes next to the Pico are `a b c d` on the left half, and each of them is connected to the pin in column `e` of the same row.

### Turn the Pico around first

As delivered, the USB connector points toward the middle of the board (toward row 1) and pin 1 is at `e44`. That puts pins 21 to 40, the side with the ADC pins, in column `j`. Nothing can be connected there. The USB cable would also lie across the board.

Turn the Pico half a turn, back into the same holes, so the USB connector overhangs the end of the board at row 63:

1. Unplug the USB cable.
2. Lift the Pico gently. Rock it up a little from one end, then the other end, and repeat until it comes free. Pull evenly so the pins do not bend.
3. Turn it half a turn (180 degrees) in the air.
4. Press it back into the same holes (columns `e` and `j`, rows 44 to 63) with the USB end at row 63. Press evenly on both ends.

After the turn, column `e` holds pin 40 at row 63, counting up to pin 21 at row 44. So **row = pin + 23**. Column `j` holds pin 1 at row 63 up to pin 20 at row 44. You do not use column `j`.

A check that needs no letters: hold the board so the USB connector points toward you. The pins you use are in the left pin row, counted from the USB end: GND is the 3rd pin, GP28 the 7th, GP27 the 9th and GP26 the 10th. (Pin 40 is the 1st, so pin 38 is the 3rd, pin 34 the 7th, pin 32 the 9th, pin 31 the 10th.)

### Parts parked on the board

The kit parks two other parts on the board for shipping:

- An LED bar graph in the left half beside the Pico (about rows 53 to 62, columns `a-d`). It shares rows with the port and ground pins, so **remove it before wiring**.
- A buzzer in the left power rail near the bottom. This layout does not use that rail, so it can stay. Removing it is tidier.

### Pico pins and rows (after the turn)

| Pico pin | Name | Row (pin + 23) | Use |
| --- | --- | --- | --- |
| 40 | VBUS (5 V) | 63 | **Never use** |
| 39 | VSYS | 62 | Leave empty |
| 38 | GND | 61 | Ground for all three slots |
| 37 | 3V3_EN | 60 | Leave empty |
| 36 | 3V3 | 59 | Leave empty |
| 35 | ADC_VREF | 58 | Leave empty |
| 34 | GP28 / ADC2 | 57 | Port 3 |
| 33 | AGND | 56 | Leave empty |
| 32 | GP27 / ADC1 | 55 | Port 2 |
| 31 | GP26 / ADC0 | 54 | Port 1 |

### The slot table

The slots are in the left half (`a-e`) above the Pico, in rows 20 to 41. The Pico occupies rows 44 and down, so a slot never shares a row with a Pico pin.

| Port | Pico pin | Jumper | Resistor | LED long leg (anode) | LED short leg (cathode) | Ground jumper |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 31 (GP26), row 54 | `a54` to `a36` | `c36` to `c40` | `e40` | `e41` | `a41` to `a61` |
| 2 | 32 (GP27), row 55 | `a55` to `a28` | `c28` to `c32` | `e32` | `e33` | `a33` to `b61` |
| 3 | 34 (GP28), row 57 | `a57` to `a20` | `c20` to `c24` | `e24` | `e25` | `a25` to `c61` |

Row 61 is the Pico's GND (pin 38). Holes `a`, `b` and `c` of row 61 take the three ground jumpers.

How the electricity flows for port 1:

`pin 31 (e54) -> a54 -> jumper -> a36 -> resistor (c36 to c40) -> row 40 -> LED anode (e40) ... LED cathode (e41) -> row 41 -> a41 -> jumper -> a61 -> row 61 -> pin 38 (GND, e61)`

Why this layout is safe (short-circuit check):

- Each row `a-e` is one connected strip. The strips used are rows 20, 24, 25, 28, 32, 33, 36, 40, 41 (slots) and rows 54, 55, 57, 61 (Pico pins). All of them are different strips.
- Inside each slot there are two strips: the resistor end and jumper (rows 36, 28, 20 at the top, and rows 40, 32, 24 at the bottom of the resistor), and the cathode row (41, 33, 25). The resistor is the only link between the jumper strip and the anode strip. The LED is the only link between the anode strip and the cathode strip. The anode row and cathode row are neighbours but different strips.
- The three signal rows (54, 55, 57) are separated by row 56 (AGND). Keep `a56` empty so the port 2 and port 3 wires do not meet.
- Row 61 holds only GND: the Pico pin 38 and the three ground jumpers. No signal wire touches row 61.
- A jumper wire goes over the board in the air. It can cross another wire without any contact because the wire's plastic coat insulates it. Only the two ends of a wire matter.
- With the LED out, the signal path ends at the resistor and the anode row. Nothing is shorted.
- Pico pins 33, 35, 36, 37, 39 and 40 (rows 56, 58, 59, 60, 62, 63) have nothing wired to them.

### ASCII diagram

Not to scale. Only the left half is drawn (`a b c d e`). Column `e` is next to the centre channel. The Pico is at the bottom with its USB connector hanging off row 63. Wires are shown as `J` ends with arrows.

```
            a b c d e   | channel |   f g h i j
   row 20   J . R . .                 (empty right half)       port 3: jumper end a20, resistor top c20
   row 21   . . | . .
   row 22   . . | . .                 resistor runs down
   row 23   . . | . .                 column c
   row 24   . . R . L                 port 3: resistor bottom c24, LED long leg e24
   row 25   G . . . L                 port 3: LED short leg e25, ground jumper end a25
   row 28   J . R . .                 port 2: jumper end a28, resistor top c28
   row 32   . . R . L                 port 2: resistor bottom c32, LED long leg e32
   row 33   G . . . L                 port 2: LED short leg e33, ground jumper end a33
   row 36   J . R . .                 port 1: jumper end a36, resistor top c36
   row 40   . . R . L                 port 1: resistor bottom c40, LED long leg e40
   row 41   G . . . L                 port 1: LED short leg e41, ground jumper end a41
   ----------------------------------------------------------------------------
   row 44   . . . . [21]   ...        rows 44 to 53 hold Pico pins 21 to 30 (not used)
   row 54   J . . . [31]   ...        GP26  port 1 signal: wire a54 -> a36
   row 55   J . . . [32]   ...        GP27  port 2 signal: wire a55 -> a28
   row 56   . . . . [33]   ...        AGND  keep a56 empty
   row 57   J . . . [34]   ...        GP28  port 3 signal: wire a57 -> a20
   row 58   . . . . [35]   ...        ADC_VREF  unused
   row 59   . . . . [36]   ...        3V3  unused
   row 60   . . . . [37]   ...        3V3_EN  unused
   row 61   G G G . [38]   ...        GND  ground jumpers end in a61, b61, c61
   row 62   . . . . [39]   ...        VSYS  unused
   row 63   . . . . [40]   ...        VBUS  never use        [USB connector overhangs here]

   Legend: [n] Pico pin n in column e    J jumper end (signal)    G jumper end (ground)
           R resistor end    L LED leg (long leg in rows 40, 32, 24; short leg in rows 41, 33, 25)
           Ground wires: a41 -> a61, a33 -> b61, a25 -> c61
```

The diagram shows the idea. The table above is the exact hole list; follow the table.

## 3. Assembly

Do all of this with the USB cable **unplugged**.

1. **Remove the bar graph** (the LED bar in the left half, about rows 53 to 62). Optionally take out the buzzer too.
2. **Turn the Pico around**, as described above, so the USB connector overhangs row 63. Check that pin 38 (GND) is at row 61, pin 34 at row 57, pin 32 at row 55 and pin 31 at row 54.
3. **Port 1 slot.**
   1. Jumper from `a54` to `a36`.
   2. Resistor from `c36` to `c40`.
   3. Ground jumper from `a41` to `a61`.
4. **Port 2 slot.**
   1. Jumper from `a55` to `a28`.
   2. Resistor from `c28` to `c32`.
   3. Ground jumper from `a33` to `b61`.
5. **Port 3 slot.**
   1. Jumper from `a57` to `a20`.
   2. Resistor from `c20` to `c24`.
   3. Ground jumper from `a25` to `c61`.
6. **Look it over.** Rows 56, 58, 59, 60, 62 and 63 must have nothing wired to them. No wire goes to any power rail. The only wires in row 61 are the three ground jumpers.
7. **Plug in USB** and open the serial terminal.

### First-use check

The console command `adc` prints, for each port, the raw reading, the voltage and the classification. The ADC is 12 bit, so the full scale is 4095 for 3.3 V:

`raw = V / 3.3 * 4095`

The thresholds in `include/config.h`:

- `PORT_HAL_ADC_PRESENT_BELOW` = 3500. That is 3500 / 4095 * 3.3 = 2.82 V. A reading below this counts as "LED present".
- `PORT_HAL_ADC_ABSENT_ABOVE` = 3650. That is 3650 / 4095 * 3.3 = 2.94 V. A reading above this counts as "empty".
- Between 3500 and 3650 is the hysteresis band: the reading changes nothing.

Expected readings:

| Situation | Voltage at the pin | Raw reading |
| --- | --- | --- |
| Slot empty | about 3.3 V (pulled up) | ideally 4095, measured 3913 to 3962. It must be above 3650 |
| Red, yellow or green LED in (forward voltage 1.5 to 1.8 V) | 1.5 to 1.8 V | 1.5 / 3.3 * 4095 = 1861 up to 1.8 / 3.3 * 4095 = 2234 |
| Blue or white LED in (forward voltage up to about 2.6 V) | up to 2.6 V | 2.6 / 3.3 * 4095 = 3226 |
| LED in backwards | about 3.3 V | about 4095, same as empty |

These LED ranges come from the header comment in `port_hal_pico.c` (raw about 1900 to 3200). All of them are below 3500, so an LED is detected. Measured on my board with one of the kit's LEDs in port 1: 2123 to 2146 (about 1.71 V). An LED with a higher forward voltage read 3104 to 3112 (about 2.50 V) in port 3 and was detected.

Do this:

1. With all slots empty, run `adc`. Each port should read well above 3650 and be reported as an empty slot. On my board the three ports read 3913 to 3962 (about 3.17 V), a little under the ideal 4095.
2. Push an LED into slot 1 (long leg in row 40, short leg in row 41). Run `adc` again. Port 1 should read in the 1800 to 3300 range, and the terminal should narrate a link coming up after about 5 samples (5 x 20 ms = 100 ms).
3. Repeat for ports 2 and 3.

Note: the RP2350 datasheet (section 12.4.3) says the ADC input is capacitive. It places about 1 pF across the pin while sampling, and its effective impedance is over 100 kohm even at the maximum rate of 500 kS/s (Table 1438 lists the 100 kohm figure). This firmware samples each port only 50 times a second and throws away the first conversion after switching channels, so the ADC barely loads the pull-up. The empty reading may still be a little under 4095. What matters is that it stays above 3650. If it does not, see the troubleshooting table.

No LED, no wiring? You can still test the software. `plug <port>` / `unplug <port>` simulates a port, and `auto <port>` hands control back to the real sensor.

## 4. How it works

### One pin, two modes

The same GPIO pin does two jobs, taking turns:

- **Sense mode (LED dark).** The pin is an input and drives nothing. The pad's internal pull-up resistor gently pulls the pin toward 3.3 V.
  - Slot empty: nothing loads the pin, so it sits at about 3.3 V.
  - LED in: the pull-up pushes a tiny current through the LED. An LED holds the voltage across it at its forward voltage, so the pin sits at about 1.5 to 1.8 V (red, yellow, green) or up to about 2.6 V (blue, white).
  - The pull-up resistance at 3.3 V is 32 to 86 kohm (RP2350 datasheet, Table 1436). So the sense current is at most (3.3 - 1.5) / 32 000 = 56 microamps, far too little to light the LED.
- **Drive mode (LED lit).** The pin is an output driven high (3.3 V). Current flows through the 220 ohm resistor and the LED. For a 1.8 V LED: (3.3 - 1.8) / 220 = 6.8 mA, about 7 mA.

### Why an ADC pin and not a plain digital read

A digital input only answers "1" or "0". It decides by comparing the voltage with fixed levels. The RP2350 datasheet gives an input low level of up to 0.8 V at 3.3 V supply (Table 1436), and the code comment quotes a high level of about 2.0 V. An LED's voltage, 1.5 to 2.6 V, lands in the grey zone between them. A digital read could give either answer, and could change with temperature or LED colour. The ADC measures the real voltage, so the firmware can choose its own thresholds with plenty of margin.

### Why the resistor

An LED has almost no resistance once it conducts. Without a resistor, the pin would try to push far more current than is safe. The 220 ohm resistor limits the current to a few milliamps. It is also why the pin is safe when an LED is dropped into the slot at any time.

### Why only GP26, GP27 and GP28

On the Pico 2, only GPIO26, GPIO27, GPIO28 (and GPIO29, which the board uses internally to measure VSYS/3) can be ADC inputs (Pico 2 datasheet, section 5.2). The other GPIO pins are digital only. These three are ADC0, ADC1 and ADC2. That is why the project has three ports.

### What you will see while the LED is lit

To notice an unplugged LED, the pin cannot stay driven high all the time. When it is high, an LED and an empty slot look the same (3.3 V). So every 20 ms (`PORT_HAL_SAMPLE_PERIOD_MS`), the firmware releases the pin back to sense mode, waits 50 microseconds (`PORT_HAL_SETTLE_US`), measures, and drives it high again. The LED is dark for only about 60 microseconds in each 20 ms. That is far too short to see.

### Activity blinks

When a frame passes through a port, the firmware blinks the port's LED. The pin is released for 60 ms (`PORT_HAL_BLINK_MS`) and then lit again. This is the "activity LED" you see on a real switch.

### Debouncing

Contacts bounce and readings jitter. One reading never flips a link. The state changes only after 5 readings in a row agree (`PORT_HAL_DEBOUNCE_SAMPLES`), which takes about 5 x 20 ms = 100 ms.

## 5. Troubleshooting

| Symptom | Likely cause | What to do |
| --- | --- | --- |
| LED never detected; `adc` shows about 4095 with the LED in | LED in backwards. A diode conducts one way only, so the pin stays at 3.3 V and the LED never lights | Flip the LED. Long leg (anode) in the resistor's row (40, 32 or 24, hole `e`). Short leg, with the flat side of the lens, in the ground row (41, 33 or 25, hole `e`) |
| Nothing detected with a blue or white LED | Its forward voltage may be high enough to read above the present threshold | Run `adc` with the LED in. If the reading is not below 3500, raise `PORT_HAL_ADC_PRESENT_BELOW` (and keep `PORT_HAL_ADC_ABSENT_ABOVE` above the empty reading). Typical blue/white: about 3226 at 2.6 V. Rebuild and flash. Or use a red, yellow or green LED |
| Port flaps up and down | Readings sit inside or near the 3500 to 3650 band, or the LED legs are loose | Re-seat the LED. Run `adc` several times and watch the numbers. If the empty reading is close to 3650, or an LED reading is close to 3500, move the thresholds to give more margin |
| Empty slot reads below 3650 | Loose or wrong wire, a finger touching the resistor, or the ADC input loading the pull-up | Check the wiring against the table. Keep the LED out and your hands off. If it stays below 3650, lower `PORT_HAL_ADC_ABSENT_ABOVE` until it sits below the empty reading, and keep the present threshold lower still |
| LED lights dimly | Weak LED, or a resistor larger than 220 ohm (red-red-brown bands = 220 ohm) | Check the colour bands. Try another LED |
| Wrong port number lights | Signal jumper in the wrong row. Remember: after the turn, row = pin + 23 | Port 1 is row 54, port 2 is row 55, port 3 is row 57 |
| Detected on one port only | Loose jumper or a resistor leg not fully pressed in | Wiggle each wire and resistor and re-seat it. Check with `adc` |
| Two ports show the same reading | Two jumpers in the same strip, or a wire in `a56` | Use the table: a54, a55 and a57 are different rows. Keep a56 empty |
| More than one LED in a slot | Two LEDs in parallel or series change the clamp voltage and the current | One LED per slot. Two in series read about twice the forward voltage and can go above 3500 |
| No readings anywhere | Ground jumper missing or loose | Check the three ground jumpers into row 61 (`a61`, `b61`, `c61`). Check the Pico is seated and turned correctly |
| Nothing can be plugged in next to GP26-28 | The Pico is still in its delivered orientation, so the ADC pins are in column `j` with no free holes | Turn the Pico around (see "Turn the Pico around first") |
| Wires land on the wrong pins | The bar graph is still in rows 53 to 62, or the Pico is turned the wrong way | Remove the bar graph. Count from the USB end: GND 3rd, GP28 7th, GP27 9th, GP26 10th |

## 6. Safety notes

- **The Pico runs at 3.3 V logic.** The GPIO is powered from the on-board 3.3 V rail and is fixed at 3.3 V (Pico 2 datasheet, section 5.2).
- **Never connect 5 V or VBUS (pin 40) to a GPIO pin.** The ADC-capable pins GPIO26 to GPIO29 have an internal diode to the 3.3 V rail, so the input voltage must not exceed 3.3 V plus about 0.3 V (Pico 2 datasheet, section 5.2). 5 V is well above that.
- **Keep the 220 ohm resistor in series with every LED.** Never connect an LED straight from a pin to ground.
- **Current per pin.** In drive mode the pin supplies (3.3 - Vf) / 220. For a 1.8 V LED that is 6.8 mA. For a 2.6 V LED it is (3.3 - 2.6) / 220 = 3.2 mA. The firmware sets 8 mA drive strength. The limit for the sum of all GPIO output current is 100 mA (RP2350 datasheet, Table 1436, IIOVDD_MAX). Three LEDs at 7 mA are 21 mA, well below that.
- **If a wire accidentally shorts a pin to ground through only the resistor,** the current is 3.3 / 220 = 15 mA. That is more than a pin should carry for long, so fix a short quickly, but it will not break the board instantly.
- Do not hot-plug wires into pin rows while USB is connected. Pull the cable first.
- Use only GND (pin 38, row 61) for the return path. The AGND pin (33) is the analog ground reference; the datasheet allows tying it to digital ground, but this design leaves it alone.

## 7. About the internal pull-up and erratum RP2350-E9

The RP2350 datasheet describes erratum **RP2350-E9** in the Errata appendix (Appendix, "RP2350-E9": increased leakage current on Bank 0 GPIO when the pad input is enabled). It affects chip revision A2 and is listed as fixed in A3.

What it says, in short:

- When a GPIO pad is an input **with the input buffer enabled** and its voltage sits in the "undefined" region between the logic levels, it leaks extra current (typically about 120 microamps). That can hold the pad near 2.2 V.
- Because of this, the internal **pull-down** may not pull the pin low.
- The datasheet states that the pull-up still works: it pulls the pad to IOVDD and out of the problem region.
- Disabling the pad input enable removes the leakage.

Why this design is not affected:

- The firmware clears the input enable for the whole life of the program (`gpio_set_input_enabled(pin, false)`), because it reads the pin with the ADC and never digitally. The leakage only occurs with the input buffer on.
- The design uses the **pull-up**, not the pull-down. The datasheet says the pull-up still works under this erratum.
- The datasheet's own advice for ADC pins is also to clear the input enable (Section 12.4.3).

Pull-up resistance for reference: 32 to 86 kohm at 3.3 V (RP2350 datasheet, Section 14.9.4, Table 1436).
