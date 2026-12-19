# Wiring and assembly

[Back to the project](../README.md) · [Wiring sheet](../assets/Zenthix-wiring.pdf) · [System diagram](../assets/Zenthix-system-and-flowcharts.pdf)

The two light sensors steer the panel. The current meter checks how much power the panel supplies to its load. A meter fault can leave the motor moving even though the display has no valid power reading.

## Trace the connections with power off

| Part | Connection in the project design | What to check |
| --- | --- | --- |
| Two LDRs | Each LDR runs from 3.3 V to its sense point. Each 10 kΩ resistor connects that point to ground. GPIO 4 reads A and GPIO 5 reads B. | The divider between the sensors casts a different shadow on each side. |
| INA219 and OLED | The shared SDA line goes to GPIO 8 and SCL goes to GPIO 9. The design uses 3.3 V logic. | The INA219 responds at 0x40. The OLED uses 0x3C or 0x3D. The code probes 0x27 for diagnostics only. |
| Panel load | Panel positive goes to INA219 VIN+. VIN− feeds a 470 Ω resistor, then the white LED anode. The cathode returns to panel negative and common ground. | Confirm polarity and the 0.1 Ω shunt marking used in the calculation. |
| Indicator | GPIO 7 drives the green LED through a 470 Ω resistor to ground. | Its state follows measured current. The white LED runs from the panel. |
| Servo | GPIO 6 carries the command. The project supplies the servo from a separate 5 V USB branch and joins the grounds. | Match the actual servo leads. Check polarity of the 470 µF capacitor across the servo supply. |
| Controller | The ESP32-S3 has its own USB feed. | The design keeps positive supply outputs separate and uses a shared ground reference. |

## Fit the moving parts

1. Align both upright supports so the pivot sits at the same height on each side.
2. Support the panel near its balance point. Check the pivot before connecting the motor arm. Leave slack for the sensor leads and keep them clear of the arm.
3. Check the frame clearance before selecting travel limits. Reduce the software limit if the frame has less travel. Stop if anything binds.
4. For a centre check, the `CENTER_ONLY` setting holds a 37° command in the 75° sketch. Set it back to `false` for tracking. Check the turn direction with a small lamp movement before a wider sweep.
5. Put a pointer and a scale beside the pivot. Record both the requested angle and the measured angle in the [bench log](bench-log-template.csv).

The board, frame and power connections still need to be checked against the physical unit. The illustration on the website is a design aid.

