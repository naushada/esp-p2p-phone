# Hardware for real voice testing

Status: draft. Links and part numbers come from web searches on 2026-12-14; stock,
price and exact variants were **not** checked. Confirm each listing before ordering.
Items marked "no verified link" are generic parts: buy any that meets the spec.

Target chip: **ESP32-WROOM-32** (original ESP32: dual core, 520 KB SRAM, no PSRAM,
two I2S ports, Wi-Fi AP+STA). Build **two** units, one leader and one follower.

## Bill of materials (per unit; buy 2 sets)

| # | Part | Part number / spec | Link | Notes |
|---|---|---|---|---|
| 1 | ESP32 dev board (you have one: get a second) | ESP32-DevKitC with ESP32-WROOM-32E, or any WROOM-32 devkit | [Espressif ESP32-DevKitC](https://www.espressif.com/en/products/devkits/esp32-devkitc), [user guide](https://documentation.espressif.com/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide_v2.html) | Needs two units to test leader and follower |
| 2 | I2S MEMS microphone | INMP441 module | [Tindie (sonocotta)](https://www.tindie.com/products/sonocotta/inmp441-i2s-microphone-module/), [wiring guide](https://randomnerdtutorials.com/esp32-inmp441-i2s-microphone-arduino/) | Mostly clones: check the silkscreen pin names. L/R to GND = left channel. 3.3 V |
| 3 | I2S class-D amplifier | Adafruit 3006 (MAX98357A) | [adafruit.com/products/3006](https://www.adafruit.com/products/3006) | Supply 2.7-5.5 V. Do not connect a fresh 4xAA pack (up to about 6 V) directly: power it from the 3.3 V rail |
| 4 | Speaker | 4 or 8 ohm, 2-3 W, 28-50 mm full range | no verified link | Smaller than 40 mm sounds thin; a sealed enclosure helps |
| 5 | SPI LCD | ST7789 1.3" 240x240 IPS | Adafruit 4313: [adafruit.com/product/4313](https://www.adafruit.com/product/4313) (newer boards have an EYESPI connector and need a cable) | Cheaper alternative: a generic 7-pin ST7789 240x240 module (no verified link), easier on a breadboard |
| 6 | Push buttons | 2 x 12 mm momentary, 1 green (CALL), 1 red (END) | no verified link | Wired to GND; internal pull-ups |
| 7 | Battery holder | Adafruit 830, 4 x AA with on/off switch | [adafruit.com/products/830](https://www.adafruit.com/products/830) | Wire leads: connector type unclear in listings, check |
| 8 | 3.3 V buck regulator | Pololu D24V22F3 (item 2857), 3.3 V, 2.6 A, input 4-36 V | [pololu.com/product/2857](https://www.pololu.com/product/2857) | Not an LDO: from 6 V an LDO wastes about 0.7 W as heat. Peaks (Wi-Fi + amp) can exceed 1 A |
| 9 | AA cells | 4 x NiMH (4.8 V) or alkaline (6 V fresh) | any | NiMH is steadier; alkaline needs the buck regulator (item 8) |
| 10 | Bulk capacitor | 470-1000 uF, 10 V electrolytic, plus 100 nF ceramic | any | Across the 3.3 V rail, close to the ESP32, for Wi-Fi TX peaks |
| 11 | Battery divider | 120 k + 100 k resistors | any | For battery voltage on an ADC1 pin (see pin map) |
| 12 | Breadboard, jumper wires, micro-USB cables | | any | Use USB power for the first bench tests, batteries later |
| 13 | USB power meter (optional, recommended) | any USB-A inline meter | any | Measures real leader and follower current for DESIGN 9a battery sizing |

## Battery power kit (non-rechargeable AA, per unit)

The phone runs from ordinary AA cells; there is no charger and no rechargeable cell in the design. The ESP32 devkit has
no battery connector or battery-level circuit of its own, so these parts are needed on top of the devkit (they are the BOM
items 7 to 11 above, gathered here so the order is one list):

| Buy | Part | Why |
|---|---|---|
| 1 | 4 x AA battery holder with on/off switch (Adafruit 830) | The switch cuts the whole pack. Check the lead connector when it arrives |
| 4 | AA cells, alkaline (about 6 V fresh) or NiMH (4.8 V, steadier) | Not rechargeable in the phone: swap them |
| 1 | 3.3 V buck regulator, Pololu D24V22F3 (item 2857, input 4 to 36 V) | Turns the pack into 3.3 V. A linear regulator would waste about 0.7 W as heat from 6 V. It is a separate module: **it is not on the carrier board** |
| 1 each | 120 k and 100 k resistors, 100 nF ceramic capacitor | The battery-level divider on GPIO 34. **These are already on the carrier board** (`R1`, `R2`, `C1`); only needed as loose parts on a breadboard build |
| 1 | 470 to 1000 uF, 10 V electrolytic, plus 100 nF ceramic | Across the 3.3 V rail for Wi-Fi transmit peaks. **Already on the carrier board** (`C2`, `C3`); loose parts on a breadboard |

How it connects (nothing here has been tried on hardware):

- Pack plus goes to **two** places: the buck regulator's input, and the battery-level divider (`J8` BAT+ on the carrier board). Pack minus goes to the buck's ground and to `J8` GND. The carrier board does **not** carry pack power to the buck: it only measures the pack voltage.
- The buck's 3.3 V output goes to the board's 3V3 rail (`J9` on the carrier board, or the devkit's **3V3** pin on a breadboard). Never to 5V or VIN, and never with USB plugged in at the same time.
- Measure the buck's output with a meter **before** it touches the ESP32: it should read 3.3 V, not the pack voltage.
- The firmware reads a pack voltage of 4.0 V as 0 % and 6.0 V as 100 %. The buck's input range starts at 4 V (item 8), which matches the 0 % point.
- A 9 V battery is not supported.

**Open question: powering the devkit itself from the carrier board.** On the carrier board the devkit's 3V3 pin is a separate net
(`3V3_DEV`) joined to the board rail only through the jumper `JP1`. The carrier README says to remove `JP1` when the rail is fed from
`J9`, but with `JP1` removed nothing in the design feeds the devkit's own 3V3 pin, so the ESP32 would stay unpowered on battery. The
breadboard instructions below (devkit 3V3 pin fed straight from the buck) do not have this problem. Decide before ordering the board
whether battery operation fits `JP1` fitted with the buck on `J9` (USB never connected at the same time), or needs a change to
`hardware/carrier/design.py`. Not decided.

## Power option B: USB-C and one Li-ion cell (proposed, not decided, nothing built or tried)

Proposed on 2026-12-19, after looking at a finished USB-C powered product (the FNIRSI HS-02A soldering iron) as a model for a
production unit. **Option A, the 4 x AA kit above, stays the default and the bench build.** Option B is a second way to power
the same phone, to be chosen per unit. It reverses the "no charger, no rechargeable cell" rule above, so it needs your decision
before any money or board time is spent. Part numbers below are candidate families, **not checked** for stock, price or fit.

### What it replaces and what it keeps

| | Option A (AA) | Option B (USB-C, Li-ion) |
|---|---|---|
| Source | 4 x AA, 4.0 to 6.4 V | USB-C 5 V in, one 1S Li-ion or LiPo cell, about 3.0 to 4.2 V |
| To 3.3 V | Buck, input 4 V or more (Pololu D24V22F3) | Buck-boost, because the cell drops below 3.3 V plus dropout only near empty; or an LDO that gives up the last 15 to 20 % of capacity |
| Charging | None: swap cells | On board, from USB-C, **while the phone is in use** |
| Battery level | Divider on GPIO 34 (120 k / 100 k) | Same divider; about 1.9 V at the pin for 4.2 V, inside the ADC range. Only the firmware curve changes |
| Unchanged | LCD, mic, amp, buttons, pin map, I2S, the Wi-Fi radio | same |

### Parts to add (candidate families)

| Block | What it must do | Candidate |
|---|---|---|
| USB-C input | Receptacle with 5.1 k pull-down on each of CC1 and CC2 so a charger gives 5 V; ESD diodes on VBUS | Any 16-pin USB-C power receptacle |
| Charger with power path | Runs the load from USB while charging the cell, so a call does not heat the cell or confuse end-of-charge. Exposes charging and power-good status | BQ24074-class power-path charger. A bare TP4056 feeds load and cell from one node: avoid it for a phone used while charging |
| Cell protection | Over-discharge, over-current, short-circuit | Cell with a built-in protection board, or a protection IC with FETs on the board |
| Cell | 1000 to 2000 mAh, 1S | 18650 with holder, or a LiPo pouch with protection. Size and length are not chosen |
| 3.3 V rail | 3.3 V at 500 mA or more for Wi-Fi transmit peaks (risk table in PLAN.md) | A buck-boost in the TPS63xxx class. Keep the 470 to 1000 uF and 100 nF caps (`C2`, `C3`) |
| Charger status | Two inputs for firmware: charging, and USB power present | Two free GPIOs; **not chosen**. Keep clear of 0, 2, 12, 15, 6 to 11, 16, 17 and 34 |

### What to change at the board level

**Prototype on the devkit carrier (`hardware/carrier/`)**
- Do not design a charger onto the carrier yet. Use a ready-made "Li-ion charger plus 5 V boost" module, feeding the devkit's 5V/VIN pin, so the devkit's own regulator makes 3.3 V. That also removes the `JP1` problem above for this option (the devkit is fed through its own supply, USB not plugged in at the same time).
- Add headers for the two status inputs and a way to pick the power source per unit (a jumper or solder bridge).
- Regenerate the schematic and Gerbers with `hardware/build-hw.sh`, rerun ERC and DRC, and reread `hardware/ORDER-CHECKLIST.md`. Not done.

**Production board (not designed yet; the bare ESP32-WROOM-32E module above)**
- Everything in the parts table, soldered down: USB-C, power-path charger, protection, buck-boost, divider, the two status lines.
- USB-C can also carry flashing and provisioning if a USB-UART bridge is added (EN and GPIO 0 reset circuit as already listed in "Production hardware"). That is a choice, not a requirement.
- Antenna keep-out as the module datasheet says; cell and its wiring away from the antenna and the speaker magnet.
- A thermistor input on the charger if the cell has no protection board.

### Firmware changes this implies (not made)

- A Lua `power.source` setting (`"aa"` or `"liion"`), and a pack-voltage curve for each. Today the code reads 4.0 V as 0 % and 6.0 V as 100 % (`pins.h`, battery code): a Li-ion cell would read near 0 % and trigger the shutdown policy. A first guess for Li-ion is 3.3 V = 0 % and 4.2 V = 100 %, **to be replaced by a measured discharge curve**.
- Low-battery warning and shutdown thresholds per source.
- Read the two charger inputs and show "charging" on the status screen.
- Host tests for the new curve and the charging state, run in the container.

### Open questions (yours to decide)

1. **Safety and approvals.** A lithium cell in a product the docs flag as possibly a toy raises the bar (cell protection, battery standards, shipping). That is the main reason to keep AA as the default.
2. **Runtime.** The phone's Wi-Fi draws a lot. A 1500 mAh cell may give only a few hours of talk time; Phase 11 power measurements decide the cell size.
3. **Cell type.** 18650 with holder (swappable, bulkier) or a protected LiPo pouch (thin, glued in).
4. **Both options on one board, or two board variants?** One board with a jumper is more flexible and more crowded.

## Larger screens (later)

The text UI works on any SPI panel; a 2.4" to 2.8" 240x320 panel gives bigger characters with the same pins. A 3.2" or 3.5" 320x480 panel, or a graphical UI, is Phase 12 in [PLAN.md](PLAN.md): it starts with a cost and battery-life evaluation (a large backlight can take 100 to 200 mA) and may need an ESP32-S3 with PSRAM, because the classic WROOM-32 has no PSRAM for a full framebuffer. Do not buy for it yet.

## Stand / enclosure

- **First tests (recommended):** no case. Breadboard on the desk, speaker on a small tablet or phone stand (any) or propped on a book so the sound goes upwards, with the mic **at least 15 cm** from the speaker (see the echo risk below).
- **Desk-phone style case:** Hammond **1599T** series sloped-front ABS desktop enclosure, 220 x 140 mm, 41 mm (black RS 2291700, grey 2291701) or 46 mm (black RS 2291702): [RS Components listing](https://uk.rs-online.com/web/p/desktop-enclosures/2291700). The sloped front suits the LCD and the two buttons, it has PCB standoffs inside, and a removable rear panel for the battery holder. Confirm the Hammond part number and dimensions before ordering; you must drill holes for the LCD, buttons, speaker grille and mic.
- **Alternative:** a 3D-printed feature-phone-style stand. If you have a printer, I can add a parametric OpenSCAD model to the repo once the board layout is fixed.

### Front layout (frozen for now: layout E)

![Layout E, 1.3 inch screen](images/layout-e-st7789-1p3.svg)

Chosen on 2026-12-18, replacing layout D the same day after a smaller screen was proposed. It is a concept, not a drilling
template, and nothing is built. The face is about 100 x 92 mm:

- **Screen:** a 1.3" 240 x 240 IPS ST7789 module (the Adafruit 4313 size: board 35.8 mm square, visible area 26 x 26 mm), top left. The firmware supports it (`display.driver = "st7789"`); I did not see it draw on hardware in this session, and the shipped default stays the 2.8" ILI9341 until this is built. The module has no touch.
- **Speaker:** 40 mm round, top right, beside the screen.
- **Under them, one row:** CALL (green, GPIO 4) and END (red, GPIO 16). The mic port hole is in the bottom left corner, as far from the speaker as the face allows.
- **Rear panel:** holds the 4 x AA holder with its switch, with a small main board beside it (see the battery kit below).

What this layout costs, and what is still open:

- **Text size.** The firmware draws a 2x font (`kScale = 2` in `text_screen.h`). On a 26 mm window the letters would be about 1.5 mm tall (about 2.5 mm on the 2.8" screen). A 3x font gives about 2.3 mm and 15 characters per row. That is a code change, not made.
- **Echo.** The speaker and the mic are about 83 mm apart, against the 15 cm the echo note below asks for. A speakerphone with the mic near the speaker echoes and can howl, and echo cancellation is not in the plan.
- **The AA holder sets the size.** Its 63.5 mm width plus a 29 mm main board is 92.5 mm, in a 94 mm interior: almost no spare room. A different battery holder changes the face.
- **A custom main board.** The devkit carrier (100 x 90 mm) does not fit this face; the layout needs a small board with the ESP32 module soldered on (not designed; see "Production hardware"). Its 29 x 80 mm size is a guess.
- **A case.** About 100 x 92 mm of face and about 32 mm deep (the speaker's depth is not known). None has been looked up; the Hammond 1599T above is 220 x 140 mm.
- **Measure the parts in hand** (speaker diameter and height, the screen module, the devkit). The drawings use vendor sizes where found and estimates otherwise.

Layouts considered (all in `images/`, concept drawings, none built; each SVG is made by a short Python script in `images/src/`, run from the repository root, so a size can be changed and the drawing regenerated):

| Layout | Drawing | Why it was not chosen |
|---|---|---|
| A: speaker on the left, 2.8" screen | `layout-a-speaker-left.svg` | Wide face (220 x 140 mm); about 160 mm speaker to mic |
| B: speaker at the bottom | `layout-b-speaker-bottom.svg` | Same wide face; about 170 mm speaker to mic |
| C: speaker above the screen, mic below | `layout-c-speaker-above-screen.svg` | About 145 mm speaker to mic |
| D: narrow column, 2.8" screen | `layout-d-narrow-column.svg` | About 110 x 128 mm; only a 28 mm speaker fits; about 100 mm speaker to mic |
| D fit check with the devkit carrier | `fit-check-layout-d.svg` | About 56 mm deep |
| D fit check with a small module board | `fit-check-layout-d-module-board.svg` | About 34 mm deep; the board is not designed |

## Proposed pin map (ESP32-WROOM-32; please confirm before wiring)

Avoids flash pins (6-11), strapping pins (0, 2, 12, 15) and uses ADC1 only (ADC2 does not work while Wi-Fi is on).

| Function | GPIO |
|---|---|
| Mic (I2S0 RX): SCK / WS / SD | 26 / 25 / 33 |
| Amp (I2S1 TX): BCLK / LRC / DIN | 27 / 14 / 13 |
| LCD (VSPI): SCLK / MOSI / CS / DC / RST / backlight | 18 / 23 / 5 / 21 / 19 / 22 |
| Green CALL button / red END button | 4 / 16 |
| Battery voltage (ADC1, via 120 k / 100 k divider) | 34 |

Mic and speaker use separate I2S ports, so full-duplex audio needs no codec chip.

### Alternative LCD: 2.8" 240x320 ILI9341 module (red board, "2.8" TFT 240xRGBx320 V1.1")

Selected with Lua `display.driver = "ili9341"` (DESIGN 9a.1), which is the shipped default; set `"st7789"` for the 1.3" module. The firmware draws it in landscape, 320 across by 240 up, with the 14-pin header on the left (measured on this module, 2026-12-15). Same GPIOs as the table above; the module has a 14-pin header, printed on the back:

| Module Pin (LCD) | Connect to | Notes |
|---|---|---|
| VCC | 3V3 | The module has an on-board regulator, but drive it from 3.3 V so the logic levels match the ESP32 |
| GND | GND | |
| CS | GPIO 5 | |
| RESET | GPIO 19 | |
| DC | GPIO 21 | |
| SDI (MOSI) | GPIO 23 | |
| SCK | GPIO 18 | |
| LED | GPIO 22 | Backlight; the full-size panel draws more than the 1.3" one, so check the current and use a transistor if the GPIO sags |
| SDO (MISO) | not connected | Not needed to draw; reading it would be for controller ID only |
| T_CLK, T_CS, T_DIN, T_DO | GPIO 18, 17, 23, 35 (T_CLK and T_DIN are the same wires as SCK and SDI) | XPT2046 touch, `touch.enabled` (default false). **Works on a breadboard (2026-12-18):** a tap in the top half places a call, a hold gives the volume gesture. On 2026-12-15 the chip read all zeros, and again before a reseat on 2026-12-18: a poor jumper contact. Calibration is unmeasured |
| T_IRQ | not connected | Not used |

The microSD slot on the back (`SD_SCK`, `SD_MISO`, `SD_MOSI`, `SD_CS` pads) is unused. Backlight current is higher than the 20-60 mA assumed for the 1.3" panel in DESIGN 9a: measure it before sizing the battery.

## Complete wiring sheet (one unit; build both units the same)

Everything on one page, for the breadboard. Unplug USB before moving a wire. All parts run from the devkit's **3V3** pin and share one **GND**. "Used by firmware" means the GPIO is in `ports/esp32/components/phone/esp/pins.h` today; the touch pins are read only when Lua `touch.enabled` is true (default false; DESIGN 9a.1, PLAN Phase 10b).

### By ESP32 GPIO (sorted)

| GPIO | Goes to | Part pin | Used by firmware |
|---|---|---|---|
| 3V3 | LCD VCC, mic VDD, amp VIN | power | n/a |
| GND | LCD GND, mic GND and L/R, amp GND, both buttons, battery divider | ground | n/a |
| 4 | green CALL button (other leg to GND) | switch | yes, active low, internal pull-up |
| 5 | LCD | CS | yes |
| 13 | MAX98357A | DIN | yes (I2S1 data out) |
| 14 | MAX98357A | LRC | yes (I2S1 word select) |
| 16 (printed **RX2**) | red END button (other leg to GND) | switch | yes, active low, internal pull-up |
| 17 (printed **TX2**) | LCD touch | T_CS | yes, once `touch.enabled = true` |
| 18 | LCD **and** touch | SCK and T_CLK (same wire) | yes (shared SPI clock) |
| 19 | LCD | RESET | yes |
| 21 | LCD | DC | yes |
| 22 | LCD | LED (backlight) | yes |
| 23 | LCD **and** touch | SDI (MOSI) and T_DIN (same wire) | yes (shared SPI data) |
| 25 | INMP441 | WS | yes (I2S0 word select) |
| 26 | INMP441 | SCK | yes (I2S0 bit clock) |
| 27 | MAX98357A | BCLK | yes (I2S1 bit clock) |
| 33 | INMP441 | SD | yes (I2S0 data in) |
| 34 | battery divider midpoint | ADC1 | yes (input only). **On a bench with no divider, tie this pin to GND** (a jumper): a floating pin drifts, and the screen can show "Battery empty / Shutting down" |
| 35 | LCD touch | T_DO | yes, once `touch.enabled = true` (input only, which a data-out line needs) |

Not used, on purpose: 0, 2, 12, 15 (strapping pins), 6-11 (flash), 1 and 3 (USB serial), 36 and 39 (spare inputs).

### What has been proven on hardware (2026-12-18, board `phone-5a0d94` on a breadboard)

| Part | Wiring in the sheet above | State |
|---|---|---|
| LCD, 2.8" ILI9341 | GPIO 5, 19, 21, 22, 18, 23, 3V3, GND | **Works** (text screen) |
| Touch (XPT2046) | GPIO 17, 35, plus the shared 18 and 23 | **Works** (tap, hold); calibration unmeasured |
| Amp (MAX98357A) and an 8 ohm speaker | VIN 3V3, GND, DIN 13, BCLK 27, LRC 14; GAIN and SD left open; speaker on the green screw terminal, either wire to either screw | **Works**: a 440 Hz tone, the ring tone of a real incoming call and the call audio were heard. Needs the firmware to send mono on both I2S slots (`esp_audio.cpp`, fixed 2026-12-18) |
| Mic (INMP441) | VDD 3V3, GND, L/R GND, WS 25, SCK 26, SD 33 | **Fails**: the clock lines run (8000 samples/s) but SD reads stuck high. A test with VDD on GPIO 32 showed SD follows VDD with the mic alone on two wires, so the SD and VDD pads of the module are shorted. A close-up photo shows a thin metal strand between the two joints (likely left from soldering). Not removed or retested yet. Not a firmware fault |
| Buttons (GPIO 4, 16) | as above | Not tested (not wired on this bench; the UI was driven by touch and by the serial UI) |
| Battery divider (GPIO 34) | as above | Not tested; with the pin floating the screen showed "Battery empty": tie it to GND on a bench without the divider |

**INMP441 pin order (this round module).** The silkscreen is on the face with the solder joints and the sound-port slot:
from that face the left column reads SD, VDD, GND and the right column SCK, WS, L/R (top to bottom). This was read from a blurry photo, so confirm it against the silkscreen of your own module.
If the header plugs go on the other face, left and right are mirrored, so identify each pin by the label, not by its
position. Wiring SD to 3V3 by mistake gives a constant "all ones" reading: that happened on the bench before this note.

### LCD, 2.8" ILI9341 module (14-pin header; touch pins are on the same header)

| Module Pin (LCD) | Connect to | Notes |
|---|---|---|
| VCC | 3V3 | |
| GND | GND | |
| CS | GPIO 5 | |
| RESET | GPIO 19 | |
| DC | GPIO 21 | |
| SDI (MOSI) | GPIO 23 | shared with T_DIN |
| SCK | GPIO 18 | shared with T_CLK |
| LED | GPIO 22 | backlight; drive it through a transistor if the GPIO sags |
| SDO (MISO) | not connected | display read-back is not used |
| T_CLK | GPIO 18 | touch: same wire as SCK |
| T_CS | GPIO 17, printed **TX2** on the board | touch |
| T_DIN | GPIO 23 | touch: same wire as SDI |
| T_DO | GPIO 35 (`D35`) | touch |
| T_IRQ | not connected | optional: the touch is detected from the chip's pressure reading, so no wire is needed (GPIO 32 stays free) |

The stylus is just a pen for the resistive layer: it has no wire. With `touch = { enabled = true }` in `ui.lua` (default false) the firmware reads the layer: a touch in the top half of the screen is the CALL button, in the bottom half the END button, and holding it gives the volume gesture. Leave `enabled = false` until T_CS and T_DO (and the shared T_CLK, T_DIN) are connected; T_IRQ is optional and not used. The calibration is not measured yet (VERIFICATION.md will record it).

**Silkscreen names:** devkits print some GPIOs by function, not number: GPIO 17 is `TX2`, GPIO 16 is `RX2`. If a label is missing on your board, do not guess a pin: wrong ones (flash 6-11, strapping 0, 2, 12, 15) can stop the board booting.

### Microphone, INMP441

| INMP441 pin | Connect to |
|---|---|
| VDD | 3V3 |
| GND | GND |
| L/R | GND (selects the left channel) |
| WS | GPIO 25 |
| SCK | GPIO 26 |
| SD | GPIO 33 |

### Amplifier, MAX98357A (to the speaker)

| MAX98357A pin | Connect to | Notes |
|---|---|---|
| VIN | 3V3 | quieter than at 5 V; revisit if too quiet |
| GND | GND | |
| DIN | GPIO 13 | |
| BCLK | GPIO 27 | |
| LRC | GPIO 14 | |
| GAIN | not connected | 9 dB default |
| SD | not connected | amplifier stays on |
| OUT+ / OUT- | speaker, 4 to 8 ohm | |

### Buttons and battery

| Part | Wiring |
|---|---|
| CALL (green) | one leg to GPIO 4, the other to GND |
| END (red) | one leg to GPIO 16, the other to GND |
| Battery divider | pack plus, then 120 k, then the midpoint (to GPIO 34), then 100 k, then GND; add a 100 nF capacitor from the midpoint to GND. Not needed on USB-only bench power |

### Checks before power-up

1. Only one 3V3 source: the devkit's own pin, with USB the only supply.
2. GPIO 18 and 23 each carry two wires (LCD and touch) and nothing else.
3. No wire on 0, 2, 12, 15 or 6-11.
4. Backlight off or dim while you probe, if anything gets warm: the backlight is the biggest load on the LCD.

## Production hardware (direction, not designed yet)

The devkit-based carrier board below is a **bench and prototype** design: every module sits on a socket, and the devkit
keeps its own USB port. It is not the production board. The direction for a finished unit is a **custom PCB with an ESP32
module soldered on** (for example an ESP32-WROOM-32E), in a desk-phone-style case (the Hammond 1599T is the one the docs name, but the frozen
front layout above (about 100 x 92 mm) would use a smaller one; see "Stand / enclosure"). That board is not designed, and the Gerber files in `hardware/` do not cover it.

The firmware should carry over, because it uses GPIO numbers (`pins.h`) and the console UART, not devkit features. This is
expected, **not tested on a bare module**. What the new board has to provide:

| Need | Detail |
|---|---|
| A WROOM module, not a WROVER | A WROVER uses GPIO 16 and 17 for PSRAM, and 16 is the END button |
| Flash of at least 4 MB | The build is set for 4 MB (`CONFIG_ESPTOOLPY_FLASHSIZE_4MB`) with the custom `partitions.csv`. Check the exact variant's flash size before ordering |
| A serial port for flashing and provisioning | A header on TX0 and RX0 (the console UART, which the serial UI and `provision-pair.sh` use), plus access to **EN** and **GPIO 0**. The devkit's USB chip does the auto-reset; on a bare board that is a button pair, a jig or a reset circuit |
| The same pin map | Keep clear of the strapping pins (0, 2, 12, 15) and the flash pins (6 to 11) |
| Power from the buck into the module's 3V3 | The battery kit above; settle the `JP1` question first, since the module board has no devkit regulator. For a USB-C and Li-ion unit see "Power option B" above (proposed, not decided) |
| Factory provisioning | Per-pair Wi-Fi key and unit name written over the serial port; key handling per `docs/SECURITY.md` (not reviewed for a production line) |

Not covered here, and not decided: radio and product-safety approvals for the markets and for a toy, a battery compartment
suited to the audience, and an update path that does not need USB. `ports/esp32/sdkconfig.production` exists and has not been
reviewed for this.

Order of work: finish the bench bring-up on the devkit (mic, buttons, battery), then design the module board, then bring it
up again on its first prototype.

## Carrier board (replaces the breadboard)

A schematic and Gerber files for a plug-in carrier board (devkit, LCD, mic and amp on sockets, plus breakout headers, test points and a 3V3 jumper, 100 x 90 mm) are generated in [`hardware/`](../hardware/README.md) from the same pin map. They have passed KiCad ERC and DRC but are unbuilt and untested, and the README lists what to confirm (devkit row spacing, mic pin order) before ordering.

## Solder-free bench option (not tried)

Not built or tested. A way to avoid hand soldering on the bench, written 2026-12-19 from
search listings, not from a board in hand:

- Buy the mic (INMP441) and amp (MAX98357A) **with the header pins already soldered**.
  The listing must say so or show the pins. Plug them into the breadboard, or wire them
  with female-to-female Dupont wires. Pins only pushed into the holes, without solder,
  make an unreliable contact: do not use that for the mic.
- The speaker goes into the amp's screw terminal, as already done on the bench.
- Optional: a **30-pin ESP32 screw-terminal breakout board**, with the devkit plugged
  into its sockets and wires pushed into the terminals. Wago's pluggable connectors are
  not suitable: their pages list wire terminals soldered to a board, with 2.5 to 20 mm
  spacing, and nothing at 2.54 mm or for a 30-pin devkit.
- A drawing of the wiring is not kept in the repo yet.

Candidate breakouts (prices from listings; not checked on the live pages or for delivery to Pune):

| Seller | Listing | Price seen | Note |
|---|---|---|---|
| Vishaworld | [ESP32 Breakout Board 30Pin](https://vishaworld.com/products/esp32-breakout-board-30pin) | 200 (169.49 excluding GST) | Labelled screw terminals. |
| Vishaworld | [ESP32 GPIO Expansion Screw Terminal Module](https://vishaworld.com/products/esp32-gpio-expansion-screw-terminal-module) | 150 (127.12 excluding GST) | "30-pin / 38-pin, model dependent". 3.5 mm terminals. |
| Quartz Components | [ESP32 WROOM 30 Pin GPIO Expansion Board](https://quartzcomponents.com/collections/latest-products/products/esp32-wroom-30-pin-gpio-expansion-board-type-c-usb) | 110 excluding GST | Narrow 30-pin; the listing does not clearly show screw terminals. |
| Probots | [38-pin screw-terminal adapter](https://probots.co.in/esp32-38pin-gpio-expansion-board-screw-terminal-adapter.html) | 399 plus GST (out of stock) | Narrow 38-pin only: not a 30-pin match. |

**Before ordering, measure the row spacing of your devkit** (centre to centre between the
two pin rows). About 25.4 mm (1 inch) is the narrow 30-pin type, which is also what the
carrier board assumes. Several listings fit only one width. Terminals take wires only,
so the mic and amp still need pins and Dupont leads on their side.

## Wiring notes

New to soldering? See [SOLDERING.md](SOLDERING.md): tools, a practice routine, the
beep test before power-up, and an India shopping list.

- Common ground for everything. The 3.3 V buck feeds the devkit's 3V3 pin (not 5V/VIN while USB is also connected: use one source at a time).
- Amp supply from the 3.3 V rail for safety; it will be quieter than at 5 V. Revisit with a 5 V rail if it is too quiet. A 4 to 8 ohm speaker works; an 8 ohm one was used on the bench and was audible (loudness was not judged).
- Battery divider: 6.4 V fresh alkaline becomes about 2.9 V at the ADC pin, inside the ADC range.

## Bench wiring with starter-kit parts (USB powered)

For the first bring-up (docs/BUILD.md, section 6) with the parts of a starter kit: breadboard, jumper
wires, two push buttons, a potentiometer and a large electrolytic capacitor. Power the board from USB
only (BUILD.md 5.0). Unplug USB before you change any wire, and check the GPIO labels printed on your
board (pins are on the board edge: G4 and G16 on one header, G34 on the other) against the table.

| Part | Wiring | Notes |
|---|---|---|
| Green CALL button | one leg to **G4**, the opposite leg to **GND** | The firmware turns on the internal pull-up and debounces in software: no resistor. Pressing pulls the pin low. |
| Red END button | one leg to **G16**, the opposite leg to **GND** | Same. A four-leg push button connects the two legs on each side internally: wire two diagonally opposite legs. |
| Bulk capacitor, 470 to 1000 uF, rated 10 V or more | **+** (long leg) to **3V3**, the stripe (**-**) leg to **GND**, close to the board | Evens out the 300 to 500 mA Wi-Fi bursts. Wrong polarity can make an electrolytic burst: the stripe marks the negative leg. |
| Potentiometer (battery-sense test) | outer legs to **3V3** and **GND**, middle leg (wiper) to **G34** | Stands in for the battery divider (see below). Use the 3V3 pin only: never 5V, never a battery, or the pin is damaged. |

Do not connect the 9 V battery to anything on this board (BUILD.md and the power discussion): it needs
a step-down converter, and the battery-sense divider in the pin map is sized for a 6 V pack.

**Battery test with the potentiometer.** The firmware multiplies the voltage on G34 by 2.2 to get the pack
voltage and maps 4.0 V (empty) to 6.0 V (full) onto 0 to 100 %. Turn the pot from the top downwards while
watching the top-right of the screen (`scripts/phone_ui.py`, BUILD.md 5.6b), allowing a few seconds for
each change:

| Voltage at G34 | Shown | What happens |
|---|---|---|
| 2.73 V or more | `100%` | full |
| 2.3 V | about `53%` | |
| 2.0 V | about `20%` | the low-battery warning starts at 20 % |
| 1.85 V to 1.14 V | `0%` | **the shutdown policy fires**: the phone hangs up, sends QUIT, shows "Battery empty / Shutting down", and ignores the buttons until it restarts |
| below 1.14 V | `--%` | read as "no battery wired": no warning, no shutdown |

So turn the pot down slowly and stop above about 1.9 V unless you want to see the shutdown. Press EN
(reset) afterwards to restart.

If you use other resistors for a real divider later, the constant is `kBatteryDividerNum` and
`kBatteryDividerDen` in `ports/esp32/components/phone/esp/pins.h`.

## Echo risk

A speakerphone with the mic near the speaker echoes and can howl. Until acoustic echo cancellation exists (it is only a candidate, PLAN.md Phase 13): use low call volume, keep the mic away from and facing away from the speaker, or test with a small headset (speaker and mic worn) first. Echo cancellation would be measured first (Phase 13) and is RAM-hungry on a chip without PSRAM.
