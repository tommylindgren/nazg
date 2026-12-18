# Offline boards -- a saved layout opened with no keyboard

**Status, 2026-12-18: built and run through the real `App` with no window and no keyboard (a program
that opened a `.vil`, loaded it, wrote a key, saved, closed and opened the saved file); never used
with a real file dialog, on Windows or Linux, in a browser, or by anyone but its author.** Asked for
by a user who wanted to work on a keymap and its colours with the keyboard away.

## The idea

Every section talks to the board through one seam: `HidTransport`, under `DeviceChannel`
(transport/NazgDeviceChannel.h). So the way to work on a file with the sections that already exist
is a **keyboard in the program** that answers on that seam, from the file -- not a second code path in
each section. Keymap and Layout are then unchanged; they read and write through the same protocol
code they use on a board, and the loader, `via::WriteKeycode()` and the encoder commands run on it
as on firmware.

## The parts

- **`transport/NazgVirtualDevice.h`** -- a device that answers one report with one report. Attached to
  `HidTransport` under a path that begins `offline:`, opened, asked, asked in a series, written to
  and closed through the same calls as a device on the bus. It is **answered on the main thread**,
  inside `Submit()`, and handed to `Pump()` like any reply: no worker, no lock, and no change to the
  real devices' paths. A path that begins `offline:` and is not attached fails at once and is never
  asked of hidapi or WebHID. Both platforms' `Submit()` call `ServiceVirtual()` first.
- **`offline/NazgOfflineBoard.*`** -- the keyboard. It holds the keymap as raw keycodes, as a board
  stores them, and answers the VIA and Vial commands the loader and the keymap sections use:
  protocol version, layer count, a key by cell and the whole keymap buffer, layout options; the
  keyboard id, the definition, the knobs' turns, and the lock (always unlocked, with no keys). Anything
  else it answers as firmware without it does: VIA's `0xFF`, Vial's echo. Counts of tap dances,
  combos, overrides, alt repeat keys and macros are **zero**, so those sections are not offered, and
  `ToSavedLayout()` gives the file back with what changed -- **only** what changed, so a value Nazg
  could not read, left as the file had it, stays. Everything the board does not serve is kept in the
  file it was opened from and written back as it was.
- **`adapters/NazgXzStore.*`** -- a Vial board serves its definition XZ-compressed, and the loader
  inflates it, so the offline board must produce XZ. It is **stored**, not compressed: LZMA2's
  uncompressed chunks, one block, no check, the headers' and index's CRC-32 as the format asks. It
  inflates through minlzma (the loader's) and, checked once by hand, through Python's `lzma` module,
  which verifies every CRC; sizes from 1 byte to 200 000, the chunk edges included. A definition
  of 25 KB is some 800 pages of 32 bytes, answered in a few frames because a virtual device answers
  inside the call.
- **The file** -- `"nazg": {"definition": {...}}` in the `.vil`, the keyboard's definition as VIA
  reads it, next to the vendor and product ids Nazg already writes there. vial-gui reads only the
  keys it knows, so the file still opens there. **Save to file...** from an offline board writes it,
  and so a file opened with a definition the user chose becomes complete. **Save to file...** from a
  connected Vial board writes it too (the definition the loader downloaded, `BoardState::exportable`),
  which is how most files will get it; a VIA board's file does not, as those cannot be opened offline yet.
- **`App`** -- *Open a saved file...* on the keyboard list; a file with no definition waits behind a box that says what is missing and why
  (a keymap cannot be drawn without the keyboard's shape; vial-gui's files never hold it), and opens
  the file dialog -- the import dialog, a definition file -- only when its button is pressed, so a
  cancelled dialog can be asked again or given up; the board opens through the usual
  `LoadBoard()` under its own path; `BoardReport::isOffline` leaves out Lighting, Device and the
  matrix view; the header says *Offline: file* in the warning's colour, a star while it holds changes
  not saved; hotplug never takes it for unplugged; leaving with changes asks, and **Save** writes the
  file it was opened from; **Save to file...** asks where.

## Decisions (user, 2026-12-18)

- **Its own branch**, apart from the layer colours: two pull requests. So nothing here knows of the
  layer colours; once both are merged, a small change teaches the offline board to answer that command
  and to carry the LED map, and colouring works offline.
- **The keyboard's shape comes from the file, then the user's library, then a file the user names.**
  Built: the file's own, and a file the user names. **The library step is not built**: a vial-gui
  `.vil` carries no vendor and product ids to look the library up by, so it would help only files
  Nazg saved -- and those hold the definition.
- **The first step is the keymap, layers, knobs and layout options.** The rest of a file is kept,
  not served.

## Not known, to find out

- The file dialogs of every platform, and the web build -- `showLayoutOpenDialog` and
  `showImportDialog` are the existing hooks, called as they are for Load from file... and for the
  library's import, and tried by nobody here. The web build was not built.
- Whether a user expects *Open a saved file...* on a screen with keyboards listed: it is below the
  list, always.
- A file from a VIA board (uid -1, a definition chosen among candidates) is refused with a message.

## What it cost to find

- A stored XZ stream has to be exact to Python's reader before it is trusted: minlzma does not verify
  the block's checksum (`MINLZ_INTEGRITY_CHECKS` is off), so a wrong CRC is invisible to Nazg's own
  tests, and was checked outside them.
- `Pump()`'s limit of 64 passes a frame, a guard against coroutines that never settle, is reached by
  an honest long load on a virtual device; it is finished next frame, and says nothing while a
  virtual device is open.

## From the command line

`nazg <layout.vil> [--definition <file>]` (`Main.cpp`, `App::OpenFile()`): the file opens as soon as the
window is up, as if chosen on the list; with a definition named, that one draws the board -- also for a file
that holds its own -- and nothing is asked. `--help` and a wrong line (an unknown option, a definition with
no layout, two layouts) say how it is used and exit, before any window. Tried through the App with no window
(`OpenFile` with both, one, neither, a definition that is no definition, a layout that is not there); the
real program was run only for `--help` and the refused lines. Not done: opening a `.vil` from the
operating system (double-clicking it, Open With, dropping it on the window); a Windows path outside the
ANSI code page, which `argv` cannot carry.

