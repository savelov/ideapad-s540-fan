# ideapad-s540-fan

Linux fan speed, total power and temperature sensor for the **Lenovo IdeaPad S540-14API (81NH)**.
A small read-only hwmon driver, modelled on
[tm1701-fan](https://github.com/savelov/tm1701-fan).

- **Fan 1 / Fan 2**: speed in steps of 100 RPM.
- **System total**: what the whole laptop uses, on battery and on the charger.
- **From charger**: in steps of 1 W, 0 on battery.
- **Into battery**: charging power.
- **Inside 1-3**: three temperatures apart from the CPU's; where the sensors sit
  is unknown.

`BAT1/power_now` averages over about a minute; these values do not.
None of them has been checked against a tachometer or a power meter.

## Install

    sudo apt install dkms lm-sensors
    sudo bash install.sh           # build, sign, load at every boot
    sudo bash install.sh remove    # undo

With Secure Boot on, the installer asks to enrol this PC's signing key once.

## GNOME top bar indicator

`gnome-extension/` holds an optional extension that shows total power (average
of three readings) and the faster fan, for example `8 W · 3100 RPM`, with the
other readings in its menu.

    mkdir -p ~/.local/share/gnome-shell/extensions
    cp -r gnome-extension/s540-power@savelov ~/.local/share/gnome-shell/extensions/

Log out and back in, then run `gnome-extensions enable s540-power@savelov`.
Tested on GNOME 50.

## How it works

The DSDT maps the embedded controller's state at `0xFF000800` (region `ECMM`).

| Offset | Meaning | Source |
|---|---|---|
| `0x104`, `0x12b` | Fan speed, 100 RPM | inferred |
| `0x125`, `0x14c` | Fan target speed, 100 RPM (not used) | inferred |
| `0x102`, `0x129` | Fan drive level (not used) | inferred |
| `0x1d3` | Power from the charger, W | inferred |
| `0xb6`, `0xb7`, `0xb2` | Temperatures, °C, location unknown | DSDT (`EST1`-`EST3`) |
| `0xa3` bit 7 | On the charger | DSDT (`ADPT`) |
| `0xc6` | Battery voltage, mV | DSDT (`BPV0`) |
| `0xd0` | Battery current, mA, signed | DSDT (`BPC0`) |

Why these offsets: the fan speeds settle at the target and follow the drive level
with a short delay. Charger power less battery charging gave about 7 W idle and
33 W under full CPU load; on battery the laptop used 8 W and 31 W.

The firmware's own fan field (`ERPM`, `0x06`) stays 0 here, so `yogafan`'s method
does not work. The driver never writes to the controller.

## Tested on

Version 0.4 on one S540-14API, BIOS AGCN30WW, Ubuntu 26.04, kernel 7.0.0-48, with
Secure Boot on: on battery, on the charger, and after suspend. It loads only when
the DMI data says `LENOVO` / `81NH`. Another BIOS version could use different
offsets.

## Tests and tools

`sh tests/run.sh [data/ec_scan.csv] [data/probe.log]` runs the driver's code on
recordings made by `tools/ec_scan.py` and `probe/run.sh` (not included here).

License: GPL-2.0
