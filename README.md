![Photo 1](assets/circuit_diagram.png)
![Photo 2](assets/circuit_soldering_part.jpeg)
![Photo 3](assets/frontpart.jpeg)
![Photo 4](assets/web_portal.png)
# ESP32 Smart Desk Clock (PlatformIO)

I built this desk clock on an **ESP32 DevKit V1** using **VS Code + PlatformIO** because I wanted a clean, flicker-free 4-digit clock on my desk that still has useful everyday features—NTP time sync, live temperature from OpenWeatherMap, 3 alarms, a 10-minute countdown timer, and a simple web portal to tweak settings without reflashing.

The trickiest part of the build wasn't the Wi-Fi code—it was keeping the **common-anode 7-segment display** steady while handling HTTP requests and buzzer beeps. Putting display multiplexing inside a FreeRTOS task pinned to **Core 1** solved the flicker.

---

## What It Does (Features)

- **Flicker-Free 4-Digit Display:** Multiplexes 4 common-anode digits on Core 1 so clock updates and web requests don't cause visible tearing.

- **NTP Time + Manual Fallback:** Pulls time from `pool.ntp.org` on boot; if internet/NTP is down, it keeps counting and lets you set hours/minutes from the web page.

- **Weather Check (`GPIO 4`):** Fetches current temperature (`°C`) for **city, country** [ as example city: Dhaka , country: BD]from OpenWeatherMap and shows it for 5 seconds when you press the Weather button.

- **Countdown Timer (`GPIO 16`):** Press once for 10 minutes; press again to add another 10 minutes.

- **3 Configurable Alarms:** Set 3 separate alarm times and enable/disable checkboxes from the browser.

- **Stop / Silence Button (`GPIO 21`):** Stops alarm/timer beeping, cancels an active timer, and jumps straight back to the clock.

- **Password-Protected Web Portal:** Open `http://clock.local` (or the ESP32's IP address from Serial Monitor) to set manual time and alarms.

---

## Parts Needed

- DOIT ESP32 DevKit V1
- 4-digit **common-anode** 7-segment display
- 40 × **220 Ω resistors** (one per segment line: `a, b, c, d, e, f, g, dp`)
- 3 × tactile pushbuttons (Weather, Timer, Stop)
- 1 × buzzer (`GPIO 2`)
- Jumper wires & breadboard/perfboard

---

## Wiring Guides (Step by Step)

### 1. How to Wire the 220 Ω Resistors on the 7-Segment Display
Because this is a **common-anode** display, the segment pins (`a–g` and `dp`) are driven **active LOW** (pulled to GND to light up), and each segment needs its own current-limiting resistor so brightness stays even across digits.

1. Place the 4-digit 7-segment display across the center valley of your breadboard/perfboard.
2. Put **one 220 Ω resistor on each of the 8 segment pins** (`a, b, c, d, e, f, g, dp`)—do **not** share a single resistor across multiple segments.
3. Wire the other side of those 8 resistors to the ESP32 segment GPIOs:
   - `a` → `GPIO 13`
   - `b` → `GPIO 12`
   - `c` → `GPIO 14`
   - `d` → `GPIO 27`
   - `e` → `GPIO 26`
   - `f` → `GPIO 25`
   - `g` → `GPIO 33`
   - `dp` → `GPIO 32`
4. Wire the 4 digit-select pins (`D1–D4`) to `GPIO 19, 18, 5, 17` (note: because common-anode digit lines carry current for all lit segments of a digit at once, use transistor/MOSFET high-side switching if your display looks dim or you want to protect GPIO current limits long-term).

### 2. How to Wire the 3 Pushbuttons (`INPUT_PULLUP`)
All three buttons use internal pull-ups (`INPUT_PULLUP`), which means **unpressed = HIGH** and **pressed = LOW**. No external pull-up resistor is required.

1. For each button (Weather, Timer, Stop), bridge two opposite legs across the breadboard center groove.
2. Connect **Leg A** to its ESP32 GPIO:
   - Weather → `GPIO 4`
   - Timer → `GPIO 16`
   - Stop → `GPIO 21`
3. Connect **Leg B** directly to **GND** (common ground with the ESP32).
4. Test each button in Serial Monitor—pressing should trigger the mode change immediately.

### 3. Buzzer Wiring
- Connect the buzzer signal pin to `GPIO 2` and ground to `GND` (use a driver transistor/module if your buzzer draws more current than a GPIO pin should supply).

---

## Pinout Summary

| Component | ESP32 GPIO | Notes |
| :--- | :--- | :--- |
| Segments (`a, b, c, d, e, f, g, dp`) | `13, 12, 14, 27, 26, 25, 33, 32` | 220 Ω resistor on **each** pin; active LOW |
| Digit Selects (`D1–D4`) | `19, 18, 5, 17` | Active HIGH multiplexing |
| Weather Button | `4` | `INPUT_PULLUP` to GND |
| Timer Button | `16` | `INPUT_PULLUP` to GND |
| Stop Button | `21` | `INPUT_PULLUP` to GND |
| Buzzer | `2` | Alarm & timer beeps |

---

## Folder Layout

```text
esp32-desk-clock/
├── src/
│   └── main.cpp
├── platformio.ini
├── .gitignore
└── README.md