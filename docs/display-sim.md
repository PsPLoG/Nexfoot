# Display emulator

Check screen designs on the PC without flashing the pedal. The emulator compiles
the real `md400_display.c` against host stubs and decodes its SPI traffic as the
ST7789 panel does, so each picture is exactly what the firmware would draw.

## Run it

Windows needs Visual Studio 2022 Build Tools (C++). macOS and Linux use `cc`.

```sh
python tools/display_sim.py                      # render every scenario once
python tools/display_sim.py perform play         # only these scenarios
python tools/display_sim.py --watch --serve 8765 # live gallery
```

With `--watch --serve`, open `http://127.0.0.1:8765/`. Each time you save
`md400_display.c`, a scenario or a stub, the emulator rebuilds, re-renders and
the page reloads itself. Images are in `tools/display_sim/build/`.

## Scenarios

`tools/display_sim/scenarios.c` holds one function per screen. Each scenario
boots the display, calls the same `md400_display_*` functions that
`ble_trans.c` calls, then runs the virtual clock so the 30 ms refresh timer
paints. Add a scenario when you add or change a screen. Battery, USB and charge
state are in `sim_board`; `sim_encoder_event()` sends MS32 encoder events.

| Scenario | Screen |
| --- | --- |
| `boot_animation` | Boot animation, 400 ms in |
| `perform` | Perform mode with CC, PC, pitch bend and note assignments |
| `perform_gt1000` | Perform mode with GT-1000 parameters |
| `pedal_mode` | Pedal foot mode |
| `play` | Play view |
| `edit_message`, `edit_gt1000`, `edit_preset` | Edit pages |
| `daw` | DAW view with four cards |
| `low_battery` | Battery 3.40 V, no USB, BLE off |
| `save_check` | Save check in the top bar |
| `charging` | Battery icon while charging |
| `theme_page`, `theme_page_top` | THEME settings page |
| `theme_colors`, `theme_minimal`, `theme_minimal_gt`, `theme_classic_gt`, `theme_dim` | Main page with theme colours, styles and brightness |

## Limits

- Only the display module runs. Values that `ble_trans.c` computes (presets,
  labels, message packing) are typed into the scenarios by hand.
- Timing is virtual: a scenario's `sim_run_ms()` advances timers instantly.
- Panel colour inversion is not modelled. The backlight pin and its PWM
  brightness are: the image is dimmed by the duty cycle.
