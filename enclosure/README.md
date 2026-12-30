# Enclosure

## Final build: two identical boxes

The monitor uses two off-the-shelf IP65 ABS junction boxes of the same size (220 × 190 × 100 mm,
clear lid), mounted side by side on one backing plate in full shade:

- **Main box** (sealed): ESP32-S3 on its expansion board, I2C hub board, both INA219s, USB-A breakout,
  5 V and GND buses, fuse holder, Waveshare Solar Power Manager (C) with its three cells, silica gel.
  The OLED and the LED/buzzer board sit on the inside of the clear lid. One M12 breather vent.
- **Sensor box** (open to the air at the bottom): a partition splits it into a hood side (PMS7003 with
  its ports ducted to two holes, ZE07-CO over three holes) and a shield side (SHT40 + SGP41 board over
  mesh-covered holes).

Every opening is on the bottom face. The layout drawing, the hole table with drill sizes and the
mounting notes are in the "Two boxes" section of [`../wiring/wiring_guide.html`](../wiring/wiring_guide.html).
The parts are in the BOM.

## Old printed design (not used)

The files in this folder (`enclosure.scad`, `make_drawings.py`, `drawings/`, `renders/`, `stl/`) are
the first, 3D-printed design: a plate for the Waveshare (D) with a separate cell holder, a printed sensor
hood and a stacked-plate radiation shield. They are kept for reference only.
