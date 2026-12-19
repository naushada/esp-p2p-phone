return {
  ui = { backlight_s = 10, press_ignore_ms = 1000, hold_ms = 600, hold_repeat_ms = 300 },
  -- Which LCD is fitted: "ili9341" (2.8" 240x320, shipped default), "st7789" (1.3" 240x240) or "none".
  -- If the key is omitted the firmware uses "st7789".
  -- Restart-only; an unknown name rejects the file. Geometry and colour inversion are per-driver defaults.
  display = { driver = "ili9341" },
  -- The stylus on the LCD's resistive touch layer acts as the CALL (top half) and END (bottom half)
  -- buttons. Needs the T_* wires (docs/HARDWARE.md). Restart-only.
  touch = { enabled = false },
  -- source = "aa" (4xAA pack, default) or "liion" (one 1S Li-ion cell, proposed: docs/HARDWARE.md option B).
  power = { source = "aa", warn_pct = 20, shutdown_pct = 5 },
}
