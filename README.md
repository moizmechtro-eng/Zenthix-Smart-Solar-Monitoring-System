# Zenthix · Single-axis solar tracker

**[Try the simulator](https://zenthix-solar-tracker.netlify.app/#workbench)** · [Team portfolio](https://zenthix-solar-tracker.netlify.app/team) · [Wiring diagram](assets/Zenthix-wiring.pdf) · [System and control flow](assets/Zenthix-system-and-flowcharts.pdf)

Move a lamp across the table and the panel follows it. Zenthix uses two light sensors, a small divider and an ESP32-S3 to aim a solar panel. An INA219 measures the panel output as it powers a white LED. The display and the local Wi-Fi dashboard show how the output changes as the panel tilts.

<p align="center">
  <img src="assets/workbench.png" width="630" alt="Simulated lamp at 48 degrees and a servo command of 46 degrees in the Zenthix workbench">
</p>

*The browser simulator pauses here with a 2° offset. The controller holds its position once the two sensor readings are close enough. This image shows a simulation.*

## Try it in a minute

1. Open the [workbench](https://zenthix-solar-tracker.netlify.app/#workbench) or open `web/index.html` after extracting the project.
2. Choose **Reset**, then **Restart** to clear the demonstration history. Leave the tracker in **Auto**.
3. Set the lamp to 90°. Watch the servo command stop at 75°. Move the lamp back to 48° and watch the readings settle.
4. Try **Cover the panel**, then uncover it. Switch on **Disconnect INA219**. A shaded panel can produce a valid zero. A missing meter leaves a gap.
5. Select **Export CSV** to inspect the readings. Label this file as simulation data.

For a preview of the screen the board serves, open `web/dashboard-preview.html`. It uses the model locally and needs no board or network connection.

## What runs where

| Component | What it does | Data source |
| --- | --- | --- |
| [ESP32-S3 firmware](firmware/SolarTracker/SolarTracker.ino) | Tracks over a 0–75° command range and serves a local dashboard | Physical sensors |
| [Embedded dashboard](firmware/SolarTracker/dashboard.h) | Reads `/api/status` from the board and exports a log | Physical sensors when connected |
| [Website](web/index.html) and [offline dashboard preview](web/dashboard-preview.html) | Let you repeat a lamp movement in a browser | Simulated values |
| [Earlier ThingSpeak example](examples/SolarTrackerThingSpeak/SolarTrackerThingSpeak.ino) | Demonstrates a separate 0–60° build with an upload path | Requires its own configuration and a verified channel entry |

The 75° build runs locally. Opening the public website does not connect it to your ESP32. The servo value is a command. Use an independent scale to measure the physical angle.

## Hardware and pins

| Connection | ESP32-S3 pin | Purpose |
| --- | --- | --- |
| Light sensors A and B | GPIO 4 and 5 | Read two 3.3 V dividers with 10 kΩ resistors |
| SG90 servo signal | GPIO 6 | Tilt the panel in one-degree steps |
| Green LED | GPIO 7 | Indicate measured generation through a 470 Ω resistor |
| SDA and SCL | GPIO 8 and 9 | Share the I²C bus between the INA219 and SH1106G OLED |
| White LED and 470 Ω resistor | Panel circuit | Put a small load on the panel for measurement |

Read the [assembly and wiring notes](docs/hardware.md) before powering the prototype. The [wiring sheet](assets/Zenthix-wiring.pdf) records the design. Check the physical build against it.

## Set up the board

1. In Arduino IDE, install ESP32 board support 3.x and select your ESP32-S3 board. Install Adafruit SH110X, Adafruit GFX and Adafruit BusIO.
2. Open `firmware/SolarTracker/SolarTracker.ino` with `dashboard.h` alongside it. Copy `secrets.example.h` to `secrets.h` in the same folder. Set a unique 8–63 character `AP_KEY` in your local copy. With the key blank, the board skips the access point.
3. Check the pins, wiring and free travel of the assembly. Verify and upload the sketch. Open the serial monitor at 115200 baud.
4. Join `SolarTracker-S3` using your local key. Visit [the dashboard](http://192.168.4.1/) or [the JSON reading](http://192.168.4.1/api/status) while connected. Use [display diagnostics](http://192.168.4.1/display) to check the OLED addresses.

Keep `secrets.h` out of Git and out of manual uploads. The earlier [ThingSpeak sketch](examples/SolarTrackerThingSpeak/) has its own settings and travel limit. See the [software notes](docs/software.md) before using it.

## Reproduce the experiment

From the root of this project, run the test with Node.js 18 or later. It uses only built-in modules and rewrites the two simulation CSVs in `tests/`.

```sh
node tests/test_model.js
```

| Same 20-second light sequence at 85% intensity | Simulated panel energy |
| --- | ---: |
| [Fixed panel at 0°](tests/fixed.csv) | 0.07209 mWh |
| [Automatic tracking](tests/automatic.csv) | 0.13957 mWh |
| Difference | **0.06748 mWh** |

This comparison covers one simulated sequence. The controller and motor use a separate supply, so the result cannot establish a net energy saving. See the [test method](docs/testing.md), [test output](tests/check-results.txt) and [blank physical test log](docs/bench-log-template.csv).

## Team

CE-100 ICT semester project · Department of Mechatronics Engineering · Air University, Islamabad  
Project supervisor · Engr. Umer Farooq

| Member | Contribution | Portfolio |
| --- | --- | --- |
| Abdul Moiz | ESP32 firmware, dashboard, website and browser model | [Software](https://zenthix-solar-tracker.netlify.app/abdul-moiz) |
| Noor Ul Huda | Sensor wiring, power distribution and electronics | [Hardware](https://zenthix-solar-tracker.netlify.app/noor-ul-huda) |
| Wisaal Hussain | Mechanical assembly, alignment and testing | [Assembly and tests](https://zenthix-solar-tracker.netlify.app/wisaal-hussain) |

Offline copies of the [team and individual portfolios](profile/team.html) are in `profile/`. The repository contains a classroom edition of the website with payment details removed. The font and icon notices are in [assets](assets/).

