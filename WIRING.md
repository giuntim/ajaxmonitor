# Wiring — AjaxMonitor on WeMos D1 (ESP8266)

Two external LEDs show the alarm status. Default firmware config (`ajaxmonitor.ino`):

| LED   | Board pin | ESP8266 GPIO | Logic        |
|-------|-----------|--------------|--------------|
| Green | D5        | GPIO14       | Active-high  |
| Red   | D6        | GPIO12       | Active-high  |

D5 and D6 are safe to use: no boot-strapping constraints on the ESP8266.

## Parts

- 1x green LED (5 mm)
- 1x red LED (5 mm)
- 2x resistor 220 Ω (anything between 220 Ω and 330 Ω is fine)

## Schematic (active-high, default)

Each LED is driven directly by its GPIO through a current-limiting resistor to GND.
The pin sources current only when the LED is ON.

```
              220 Ω
D5 (GPIO14) ──▭▭▭───►|───┐  GREEN LED (anode to D5, cathode to GND)
                     LED │
                         ┴ GND

              220 Ω
D6 (GPIO12) ──▭▭▭───►|───┐  RED LED (anode to D6, cathode to GND)
                     LED │
                         ┴ GND
```

Connections:

| From        | To               |
|-------------|------------------|
| D5          | 220 Ω → green LED anode (+) |
| Green LED cathode (−, flat side) | GND |
| D6          | 220 Ω → red LED anode (+)   |
| Red LED cathode (−, flat side)   | GND |

Power the D1 board via USB (5 V) as usual; the LEDs run on 3.3 V logic.

## Resistor value

ESP8266 GPIOs output 3.3 V and should source ≤ 12 mA per pin.
With a typical LED forward voltage of ~2 V:

```
I = (3.3 V − 2.0 V) / 220 Ω ≈ 6 mA   ✓ safe and bright enough
```

## Active-low wiring (optional)

If you prefer the LED between 3V3 and the pin (pin sinks current when ON):

```
3V3 ───►|───▭▭▭─── D5/D6
    LED   220 Ω
```

Then set the matching flag in `ajaxmonitor.ino`:

```cpp
#define GREEN_LED_ACTIVE_LOW true
#define RED_LED_ACTIVE_LOW true
```

Each LED's polarity can be configured independently. The rest of the firmware
only uses `setGreenLed()` / `setRedLed()` and is unaffected by the wiring choice.
