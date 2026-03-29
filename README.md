# ANWO AC Remote for Flipper Zero

Flipper Zero app to control ANWO split air conditioners (and other Gree-protocol ACs) via infrared.

ANWO is a Chilean AC brand that uses Gree IR protocol internally. This app generates Gree protocol signals on-the-fly — no captured remote needed.

## Controls

| Button | Action |
|--------|--------|
| Up/Down | Temperature (16–30°C) |
| Left | Cycle mode (Cool, Heat, Dry, Fan, Auto) |
| Right | Cycle fan speed (Auto, Low, Med, High) |
| OK | Send IR signal |
| Long OK | Toggle power ON/OFF |
| Back | Exit |

## Compatible Models

Tested on ANWO GES12E. Should work with any AC that uses the Gree IR protocol, including units sold under Gree, Tosot, Daichi, and other OEM brands.

## Build

Requires [ufbt](https://github.com/flipperdevices/flipperzero-ufbt):

```
ufbt
ufbt launch   # build + install + run on connected Flipper
```

Tested with Momentum firmware. For official firmware, run `ufbt update --channel release` first.
