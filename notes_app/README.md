**English** | [简体中文](README_ZH.md)

# notes_app

Built-in notes and to-do list, registered as App ID `notes` with launcher
order `16`. It ships in `s3_reference` and `p4_reference`; `minimal` omits it.

## Pages and Data

- `root`: list ordered by pinned records first, then non-pinned incomplete
  to-dos, plain notes, and completed to-dos; within each group newer IDs come
  first. Rows toggle completion, open the record editor, or open the
  per-record action sheet (pin, convert between note and to-do, delete).
  Completed to-dos can be cleared after confirmation. Clearing continues after
  one item fails and reports both removed and failed counts.
- `editor`: one multiline UTF-8 text area with the shared Chinese T9 input
  method. Text changes debounce for 600 ms before saving; leaving the page
  flushes synchronously. Empty new drafts create no file, and clearing an
  existing record deletes its file when the page is left. The editor session
  (including a newly assigned ID) survives screen pause/unmount and remounts
  from the persisted record. A save failure keeps the editor mounted with
  retry and discard-and-return actions; retry stays in the editor and closes
  the sheet after a successful flush.
- The editor header's newline action commits the active input composition
  first. The IME confirm key only hides the keyboard.

## Persistence Contract

 Each record is a separate file managed by `app_storage` under `/data/apps` on
 device (or `<SIM_DATA_DIR>/apps` in the simulator). All load, write, delete
 and cleanup file I/O runs as a `chore_service` job; the LVGL worker, whose
 stack lives in PSRAM, never calls `app_storage` or flash operations. Page
 callbacks copy the payload into the job, poll the result from their timers,
 and only read the in-memory store after the worker finishes. Leaving the
 editor waits for the pending worker job so a storage error still keeps the
 page mounted with retry and discard actions. At most 64 records are retained
 in memory and each record holds 1 to 2048 UTF-8 bytes. Corrupt files are
 counted and left untouched; valid files beyond the retained 64 are also left
 untouched and block creating further records.

Each record key is the eight-digit lowercase hexadecimal ID. The payload is
`version=1`, normalized flags (`TODO`, `DONE`, `PINNED`; clearing `TODO`
clears `DONE`), a little-endian 16-bit text length, and the text. The storage
envelope is CRC-protected and replaced with an `fsync`ed temporary file plus
`rename`. After the editor shows “已保存”, the new content survives power loss;
input still inside a 600 ms debounce window is not promised to survive, while
the previous file remains valid.

## Verification

  Host tests in `layers/apps/tests/host` cover record CRUD, UTF-8 and size limits,
 64-record capacity including hidden valid files, corrupt-file ID preservation,
 flag normalization, sort order, reload, partial cleanup failure, and
 `notes_job` worker dispatch, pre-mutation initialization, wait and cancellation
 release. Simulator
 scenarios `notes_flow.json` and `notes_actions.json` cover Chinese entry,
 newlines, completion toggles, pinning, kind conversion, cleanup, delete
 confirmation and return to the list; `notes_pause.json` covers screen
 pause/unmount recovery of a new note session. `sim/ci/review/spec.json` covers both
 panel sizes, editor keyboard/commit states, save retry, discard, cleanup,
 delete and pin results. `python3 sim/tools/notes_restart_test.py --build
 build/sim` runs the UI in two simulator processes against one data root and
 verifies text, to-do and pinned state after restart. Real device flash and
 physical power-loss behavior are not part of the host or simulator checks.
