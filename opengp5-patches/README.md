# Patches to OpenGP5

This fork builds on stock OpenGP5 (the `opengp5` submodule) plus these patches, applied by `build.sh`
(or `opengp5-patches/apply.sh` before running the simulator).

| Patch | What |
|---|---|
| `0001-fw_tuner_draw-hook.patch` | An optional `fw_tuner_draw(force, note, cents, dry)` a firmware may define to draw the tuner screen itself (a weak default keeps the platform's). NAM Loader uses it for the restyled tuner. Without the patch the firmware still builds; the platform's own tuner screen is shown. |
