# Layer colours -- a colour for every key on every layer

## How it fits together

Nazg alone cannot light a key by layer: the board has to do it, so the feature has two halves that meet at
one command.

```
 Nazg (this repository)                        the keyboard (QMK / Vial firmware)
 ----------------------                        ----------------------------------
 Layer colours section  --- HID, id 0xB0 --->  layer colours module (layer_colours.c)
   paints, undo, copy      read / write          palette (16 colours) + a table:
                           palette and table     layer x LED -> palette index, kept in EEPROM
                                                 each frame: the active layer's colour on every LED
 .vil file ("nazg" object)
   saves and loads the colours  ---------------  (written to / read from the board by the same commands)

 Offline board (no keyboard)
   a virtual device answering the same commands from the .vil file; the LED map comes from the file,
   a QMK info.json or a pasted g_led_config (added by the offline board PR: offline-boards.md)
```

- **The firmware module is required.** A board without it answers `0xFF` to the probe and Nazg shows no Layer
  colours section; nothing else changes for that board.
- **The module lives in a QMK userspace, not in QMK or vial-qmk**, and is a copy a keymap includes
  (`layer_colours.c` / `.h` beside the keymap, built in through its `rules.mk`; see the two examples below). Proposing it to QMK or vial-qmk is a separate step, once the wire format below is settled.
- **Two examples that work**, both splitkb boards, flashed one file per half:
  - Halcyon Elora: [`vial_layer_colours`](https://github.com/tommylindgren/qmk_userspace/tree/layer-lights/keyboards/splitkb/halcyon/elora/keymaps/vial_layer_colours)
    (branch `layer-lights`)
  - Aurora Sofle V2 with Liatris controllers: [`vial_liatris`](https://github.com/tommylindgren/qmk_userspace/tree/sofle-v2-liatris/keyboards/splitkb/aurora/sofle_v2/keymaps/vial_liatris)
    (branch `sofle-v2-liatris`; its `README.md` has the build options)
- **A split board needs `SPLIT_LAYER_STATE_ENABLE`** in the keymap's `config.h`, or the half without USB stays on
  layer 0. The Elora gets it from the Halcyon module code; the Sofle's keymap has to say it.
- **Where to read next:** the command and the storage below; saving in the `.vil`: vil-files.md; the offline
  board: offline-boards.md (added by the offline board PR).

**Status, 2026-12-27: working on two real boards** (an Elora and a Sofle V2: painted from Nazg, saved to and
loaded from a `.vil`, the layer following to the other half). Only boards from one vendor have been tried.
The notes below keep the order they were written in, so some say "never run" of what has run since.

**Written 2026-12-17, before either side existed.** The firmware is the userspace keymap `vial_layer_colours` (branch
`layer-lights`); Nazg's side is `adapters/layercolours` (tested against a scripted board, 39 checks,
the bytes the firmware's source gives), `ui/NazgLayerColoursSection.*`, and a new `KeyFill::Tint` in
the board renderer, a key's own colour. Asked for by a user with a
Halcyon Elora who wants it on a Vial keyboard. Neither
VIA, Vial nor VialRGB can do it: they set effects for the whole board, and VialRGB's direct mode
is a host-driven, temporary colour per LED. A key that lights up for the layer that is active is
firmware logic, so this is **a Nazg-specific command carried by a firmware module**, written
here before either side exists. Keychron's and the Leyden Jar's commands are the vendors' own;
this one is ours, which is why it is written down first.

## What was decided

- A colour for **every LED on every layer**, chosen by hand. **No inheritance**
  from the layer below: a transparent key is coloured like any other (user, 2026-12-17).
- **Underglow too**, per layer (user, 2026-12-17: yes if possible).
- **A palette of 16 colours**, each entry a colour; an LED holds the palette index.
  Four bits per LED.
- Edited in Nazg only; Vial's own UI knows nothing of it. Needs one flash of the board.

## The board it is first for: Halcyon Elora rev2

Read from splitkb's `qmk_userspace` at commit `2649a65`, keymap `vial_hlc_legacy` (UID
`91 C0 72 B1 EA 3F F0 BA`, matrix 12 x 7), the keymap the user's board matches:

- **74 LEDs**: `g_led_config` in `halcyon_overrides.c`. Index 0-5 left underglow, 6-36 left keys,
  37-42 right underglow, 43-73 right keys (flag 2 underglow, flag 4 key). Its first table is
  matrix position -> LED index, so the colour of a key is found from the same position as its
  keycode.
- **8 layers**: `DYNAMIC_KEYMAP_LAYER_COUNT 8`.
- **Two firmwares, one per half**: the module is a compile-time flag (`HLC_TFT_DISPLAY`,
  `HLC_CIRQUE_TRACKPAD`, ...). The user has the display on the left half, the Cirque on the right:
  two builds, each flashed to its half.
- **Layer state is synced to the other half** (`SPLIT_LAYER_STATE_ENABLE` in the module code), so
  each half can light its own LEDs from the active layer. The table has to be on both halves.

## Storage

| Part | Size |
|---|---|
| Palette: 16 entries x HSV (3 bytes) | 48 bytes |
| Table: 8 layers x 74 LEDs x 4 bits | 296 bytes |
| Header (version, enabled) | a few bytes |

**Where it lives (2026-12-17, built, compiled, not run).** Vial lays its areas out one after the
other -- keymap, encoders, QMK settings, tap dances, combos, key overrides, alt repeat -- and the
**macro buffer is last and takes whatever is left** (`DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE` runs to
`DYNAMIC_KEYMAP_EEPROM_MAX_ADDR`). Putting a new area *between* them would move the keymap under
the user's saved one. So the firmware lowers `DYNAMIC_KEYMAP_EEPROM_MAX_ADDR` by 512 bytes and the
table sits in those, after the macros: nothing that exists moves. The price is 512 bytes of macro
space, and a macro that reached the last 512 bytes would be cut; the user's macros are far
shorter. A 4-byte header (`'L' 'C'`, format, enabled) says whether the area was ever written; on
first start it is filled with the default palette, every LED the first colour, and **switched
off**, so a freshly flashed board behaves as before.

**Open: how much macro space is left** -- not counted; Nazg's Macros section shows it once the
firmware runs.

## The command

One top-level id, **`0xB0`**: VIA uses `0x01`-`0x15`, Vial `0xFE`, Keychron `0xA0`-`0xAB`
(keychron-commands.md). Not checked against any other vendor. It reaches the keyboard through
`raw_hid_receive_kb()`, which VIA calls for an id it does not handle (verified in vial-qmk's
`quantum/via.c`); the handler must not call `raw_hid_send()`, the same buffer goes back.

```
request   [0xB0] [sub-id] [ data ... ]        32 bytes, as every VIA report
reply     [0xB0] [sub-id] [status] [ data ... ]
```

A firmware without it answers **`0xFF` in byte 0** (`id_unhandled`), as for Keychron's ids -- that
is the probe, safe on any board, before anything else is asked.

Request data starts at byte 2, reply data after the status at byte 3. Status `0` is fine, `1`
bad arguments (nothing was changed). A reply to anything else the firmware does not know is
`0xFF` in byte 0.

| Sub-id | Request data | Reply data (after the status) |
|---|---|---|
| `0x00` Info | -- | format (1), layers, LEDs, palette size (16), enabled, matrix rows, matrix columns |
| `0x06` Read map | row | row, columns, then the LED index at each column of that row (`0xFF`: none) -- QMK's `g_led_config.matrix_co`, so Nazg need not know any board's LED order |
| `0x07` Read flags | first LED, count (1-24) | first, count, each LED's QMK flags (`2` underglow, `4` a key); an LED no matrix position names and flagged 2 is drawn as underglow |
| `0x01` Read palette | start, count (1-8) | start, count, count x (H, S, V) |
| `0x02` Write palette | start, count (1-8), count x (H, S, V) | start, count |
| `0x03` Read table | layer, first LED, count (1-24) | layer, first, count, count indexes |
| `0x04` Write table | layer, first LED, count (1-24), count indexes | layer, first, count |
| `0x05` Enable | 0 or 1: lit by layer, or the RGB effect as before | enabled |

A report is 32 bytes, so the palette (48 bytes) goes in two pieces of eight and the table, 74 LEDs
on a layer, in four of at most 24. Indexes travel one per byte; the firmware packs two to a byte.
Writes are stored at once, in Nazg's way: "written at once, read back". The reply to a write
carries the position, not the data: Nazg reads back to see what the firmware holds.

## What the firmware does

- On each frame, for each of its own LEDs, set the colour from `table[layer][led]`, where `layer`
  is the highest active layer including a default layer set by `DF()` (the user's board has
  `DF(0..2)`): `get_highest_layer(layer_state | default_layer_state)`. In
  `rgb_matrix_indicators_advanced_user()`, so the keys' own matrix effect underneath is replaced.
- **The half with USB forwards each write to the other half** with its own split transaction
  (`SPLIT_TRANSACTION_IDS_USER`, one id, the same pieces as the host's writes); both halves keep
  the whole table, so either can be the one with USB. When the halves meet again, the half with
  USB sends everything -- 35 messages, one per `housekeeping_task_user()` call, a piece that fails
  tried again. **Open:** a half unplugged during a write comes back with the older table and is
  made equal by the resync; but if *it* is then the one with USB before it has been resynced, the
  older table wins.
- Off the table's `enabled` flag, the board behaves as it does today.
- **Only what a layer paints lights** (user, 2026-12-18). There is no inheritance and no default colour: a
  layer nobody has painted is dark, because every LED starts at palette entry 14 (`LC_OFF_SLOT`, the default
  palette's black), and the keys of a layer that are not painted stay at it. Holding a layer key therefore shows
  what that layer does and nothing of the base layer's colours. Nazg's "Colour by keymap" follows it: a
  transparent key is dark, as is `KC_NO`; only what the layer itself puts on a key lights. (An earlier draft let
  the button copy the key below's colour into a transparent key; dropped for the reason above.)
  What lights is the user's to decide, in Nazg and not in the firmware or the button (user, 2026-12-18): any key
  can be painted on any layer, a transparent one too -- the user lights the thumb keys that hold a layer key,
  say, though they fall through -- and the firmware lights exactly what is painted, knowing nothing of what a
  key does. The button only starts the work.

## Nazg's side

- **Found by probing**: `BoardReport::hasLayerColours`, asked at load of **Vial boards only** -- no
  other firmware has been seen to answer an id it does not know by anything but `0xFF`, and a board that
  never answered would cost a timeout at every load. Widening it to VIA boards waits for a reason.
- **The section**, "Layer colours" in the Board group (`SectionKind::LayerColours`): the layer in the
  strip; the board drawn as Keymap draws it, each key's face the colour it will light on that layer
  (the keymap's own legends on it, so a key is found by what it does); a click paints a key with the
  chosen palette colour, written at once and read back. Underglow has no key: a small one for each
  such LED under the board, the first half on the left, the rest on the right -- **an assumption**, true of
  the Elora (six and six). The sixteen palette colours as swatches, the chosen one edited with hue,
  saturation and value sliders (shown while moved, stored when let go), Fill this layer, Copy the whole layer
  from another, and "Light the keys by layer", which switches the firmware's side on.
- **Painting by dragging, and a selection** (2026-12-18, asked for): a press on a key paints or selects it by the
  tool chosen, Paint or Select, and the keys the mouse is dragged across while the button stays down follow; a
  selection drag adds keys, or takes them off when the key first pressed was selected already. "Copy colours"
  puts the selected keys' colours on this layer onto the same keys of every other layer, or of one: each target
  layer written whole, its other keys as they were. The selection is of LEDs, so it holds when the layer changes.
  **Not tried with a mouse** -- the drag follows the board's per-frame hover, seen in no window yet.
- "Colour by keymap...": see model/NazgLayerColourScheme.h.
- **Saved with the layout** (2026-12-18, asked for): the colours go into a `.vil` Nazg saves, in its own `"nazg"`
  object (vil-files.md), and a load can take them, or leave them, with the rest or alone: the review's choice of
  parts, all by default (`LoadPart`, `OnlyParts()` in board/NazgSavedLayoutTransfer.h). A board is read for them
  where the firmware has the module, about forty requests more on an Elora. The writing is palette first, then
  each layer that differs, then the switch, each read back. Compared and written against a scripted board
  (`tests/SavedLayerColoursTest.cpp`), never a real one.
  **The review shows the colours before anything is written** (user, 2026-12-27: they could not be seen until
  imported, to decide whether to import them): with the Layer colours part ticked, the board draws the file's colours
  for the layer chosen -- each key painted as the LED under it, by the LED map the file carries, with the underglow
  under the board -- the keys whose colour would change lit like any other change, and a dot on each layer in the strip
  where some do. A choice, "Board shows", turns to the keyboard's own colours, for comparing. An LED that is off keeps
  the key's ordinary look, as in the section (`ui/NazgLayerColourPaint.h`, shared). Seen drawn in a throwaway program
  from a real file; not clicked through in the application.
  **Which layers to load** (user, 2026-12-27): under the parts, a toggle for each layer the file's colours change (a
  layer already equal is dimmed), "all" and "none", and a box for the palette (`ColourChoice`, `OnlyChosen()`). The board
  then shows the keyboard as it will be once loaded (`ColoursAfter()`), the layers loaded from the file and the rest as the
  keyboard has them. **The palette is every layer's**: loaded, it recolours a layer that is not loaded, which is named
  (`LayersChangedByPalette()`); left out, the layers loaded use the keyboard's own colours for the file's entries, and
  that is said. What is left out stays as the keyboard has it, so the keyboard stops matching the file: the review
  says to save it under a new name, not over the file, and says it again once written.
- **Undo and redo** (2026-12-18, asked for): each thing the user does is one step -- a stroke of the mouse
  however many keys it crosses, a fill, a copy of a layer or of the selection, Colour by keymap, a palette colour
  moved from the moment its slider is grabbed -- kept as the state it left (`model/NazgUndoStack.h`, 100 steps,
  in the section's memory: gone when the board is closed). Going back writes the board to match: the layers that
  differ, whole, and the palette. Ctrl+Z and Ctrl+Shift+Z (Cmd on a Mac); buttons beside Fill this layer. The
  switch "Light the keys by layer" is not a step. Tried only against the section's own state with no board, not
  with a mouse.
- **A key's own colour** is new to the renderer: `KeyFill::Tint` and `BoardKey::tint` (0xRRGGBB),
  `BoardColours::Tinted()` -- the face as given, the legend black or white by brightness. A command's
  header and band are coloured for the theme's faces, so the section clears them on a tinted key.
- The colour shown is QMK's `hsv_to_rgb` in integer arithmetic (`layercolours::ToRgb`), without the CIE
  brightness curve the board may add, so a key is close to what the LED shows, not exact.

## Not known, to find out on the board

- That the right LED lights for the right matrix position -- the table is read from the source,
  unseen.
- That one half's table and the other's stay equal across replugs and a swapped USB side.
- Whether painting every LED each frame costs the keyboard anything noticeable.
