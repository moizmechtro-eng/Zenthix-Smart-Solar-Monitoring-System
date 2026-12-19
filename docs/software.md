# Firmware and dashboard

[Project overview](../README.md) · [Control flow and power sampling](../assets/Zenthix-system-and-flowcharts.pdf) · [Main sketch](../firmware/SolarTracker/SolarTracker.ino)

## Why the motor stops

The controller averages eight readings per light sensor. It subtracts B and the calibration offset from A, then compares the magnitude of that difference with the larger of 90 counts and the integer part of (A + B) / 40.

At six seconds in the [simulated run](../tests/automatic.csv), A is 3,534 and B is 3,369. Their difference is 165 counts, below the tolerance of 172. The controller holds the 46° command even though the lamp is at 48°.

| Condition | Action |
| --- | --- |
| Startup | Hold the initial position for four seconds. |
| Both readings below 300 or both above 4,000 | Hold while the direction is unreliable. |
| Difference within tolerance | Report `Balanced` and keep the current command. |
| Difference outside tolerance | Take a 1° step. Use 30 ms between steps for errors above three times tolerance and 100 ms otherwise. |
| Next step beyond the allowed range | Hold at the boundary and show `Travel limit`. |

## From meter to screen

The controller polls the INA219 every 250 ms. Volts multiplied by milliamps give milliwatts. The firmware estimates energy from consecutive power samples and elapsed time. It omits forward current below 1.2 mA and skips gaps over 1.5 seconds. A failed read breaks the interval, so energy is not accumulated across missing data. The green LED switches on at 2.5 mA and off at 1.5 mA.

| Local route | Content |
| --- | --- |
| `/` | Dashboard embedded in `dashboard.h` |
| `/api/status` | `volts`, `mA`, `mW`, `mWh`, `a`, `b`, `angle`, `tracking`, `output` and `uptime` |
| `/display` | Results of the OLED and shared bus checks |

The board dashboard requests fresh data about once per second. The [browser preview](../web/dashboard-preview.html) substitutes a moving virtual lamp and stores a separate simulation history.

## Earlier 60° ThingSpeak example

Open [the earlier sketch](../examples/SolarTrackerThingSpeak/SolarTrackerThingSpeak.ino) as a separate Arduino project. Copy its own `secrets.example.h` to `secrets.h`. Supply a private AP key, the Wi-Fi network name and password, and your ThingSpeak channel write key locally. Check the pin map and travel limits for this revision.

The eight channel fields are voltage, current, power, energy, servo command, LDR A, LDR B and generation status. The sketch uses a queue so an upload can run separately from the tracking loop. Keep the channel write key out of screenshots and logs.

A local dashboard confirms local communication only. To document an upload, match the device reading with a channel entry ID, time and field value. This repository includes the upload code. A matching channel entry still needs to be recorded.

