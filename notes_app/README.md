**English** | [简体中文](README_ZH.md)

# notes_app

Built-in notes and to-do list, registered as App ID `notes` with launcher
order `16`. It ships in `mosaico_reference`, `s3_reference` and `p4_reference`.
The `minimal` product omits it.

## Pages and Data

- `root` uses a plus icon for “写笔记” and “加待办” when space is available.
  Tap a filter or swipe across the list to switch views. Each view remembers
  its scroll position. “待办” shows unfinished tasks. “全部” starts with
  pinned records, followed by unpinned unfinished tasks, notes and completed
  tasks. Each group sorts newer IDs first.
  Tap a row to open its editor. The first line is the title. Task status
  and any preview text share the second line. The ellipsis opens completion,
  pinning, type conversion and deletion actions. The menu and individual
  delete confirmation show the first two nonblank lines, keeping both ends
  of long lines. Clearing a saved note in the editor shows the saved preview
  when confirming deletion. The cleanup action below the list confirms before removing
  completed tasks and reports both removed and failed counts. Loading,
  empty, corrupt and failed reads have distinct states. The banner for
  corrupt files explains that the originals are preserved.
- `editor`: one multiline UTF-8 text area with the shared Chinese T9 input
  method. New drafts open with the keyboard ready. Existing records open at
  the start of the text. Tap the text to edit in place or the pencil icon to append.
  A swipe back or a scroll while reading leaves the keyboard closed.
  Tap the check mark to hide the keyboard. Hiding it or leaving commits the first
  pending candidate; no separate save action is needed. The IME bottom-right key is a labeled “换行” key (↵ on the
  English keyboards) that commits the pending composition and inserts a newline
  without hiding the keyboard; when the text holds 2048 UTF-8 bytes or the
  pending candidate would overflow the byte budget, it shows “已达到长度上限”
  instead of inserting. Subtitle states are
  空白草稿, 编辑中…, 保存中…, 已保存, 加载失败, 保存失败, 删除失败, and 加载中….
  Text changes debounce for 600 ms before saving; leaving the page flushes
  synchronously. Whitespace-only text is treated as empty: empty new drafts
  create no file, and clearing an existing record does not delete it
  immediately—leaving the editor opens a confirmation (“删除并返回” / “继续编辑”),
  and a screen-suspend pause preserves the stored record without deleting it.
  A switch to another editor intent while the old record is cleared uses the
  same confirmation before switching. On screen wake the editor normally
  reloads the saved record using its session ID. After a failed write, the
  Page retains the nonblank text, ID and flags in RAM across unmount and
  requests retention for this screen-off interval. If the text copy cannot
  be allocated, the editor declines the pause. On resume it restores the
  draft and the failure sheet. Load, save and delete errors offer “重试” and
  “放弃并返回” for existing records and new drafts. A successful retry closes
  the sheet and keeps the editor open.

## Persistence Contract

 Each record is a separate file managed by `app_storage` under `/data/apps` on
 device (or `<SIM_DATA_DIR>/apps` in the simulator). All load, write, delete
 and cleanup file I/O runs as a `chore_service` job; the LVGL worker, whose
 stack lives in PSRAM, never calls `app_storage` or flash operations. Page
 callbacks copy the payload into the job, poll the result from their timers,
 and only read the in-memory store after the worker finishes. The store is not
 internally locked: mutations run only on the single chore worker and reads
 only on the UI worker after the job result completes. Load and cleanup loops
 poll the job cancellation token between files and deletions. Loading reads
 each file once with a fixed 2052-byte buffer; CRC/format failures count as
 corrupt files while other read errors fail the load so the UI offers retry.
 Leaving the editor waits for the pending worker job so a storage error still
 keeps the page mounted with retry and discard actions. At most 64 records are
 retained in memory and each record holds 1 to 2048 UTF-8 bytes. Corrupt files
 are counted and left untouched; valid files beyond the retained 64 are also
 left untouched and block creating further records. Legal key files are
 tracked as used IDs up to 256; exceeding that bound fails the load instead of
 growing memory without limit.

Each record key is the eight-digit lowercase hexadecimal ID. Empty or
whitespace-only text is rejected and not persisted (legacy whitespace-only
files count as corrupt and are preserved); deletion requires the editor
confirmation or the list delete confirmation. Input that would exceed 2048
UTF-8 bytes is rejected without truncating the stored tail; the edit source is
trimmed at the cursor only for unexpected programmatic overflow. The payload is
`version=1`, normalized flags (`TODO`, `DONE`, `PINNED`; clearing `TODO`
clears `DONE`), a little-endian 16-bit text length, and the text. The storage
envelope is CRC-protected and replaced with an `fsync`ed temporary file plus
`rename`. After the editor shows “已保存”, the new content survives power loss;
input still inside a 600 ms debounce window is not promised to survive, while
the previous file remains valid.

## Verification

  Host tests in `layers/apps/tests/host` cover record CRUD, UTF-8, whitespace-only
  rejection and size limits, 64-record capacity including hidden valid files,
  corrupt-file ID preservation, load cancellation, flag normalization, sort
  order, reload, partial cleanup failure, and `notes_job` worker dispatch,
  pre-mutation initialization, wait and cancellation release. Simulator
  scenarios `notes_flow.json` and `notes_actions.json` cover Chinese entry,
  newlines, direct to-do creation, filtering, completion toggles, pinning, kind conversion, cleanup, delete
  confirmation and return to the list; `notes_pause.json` covers screen
  pause/unmount recovery of a new note session; `notes_clear_confirm.json`
  covers the empty-existing-note confirmation, cancel and delete-and-return;
  `notes_clear_pause.json` verifies a screen-suspend pause preserves the
  stored record; `notes_limit.json` covers a middle newline attempt on a
  2048-byte note, toast feedback and persisted tail preservation;
  `notes_limit_pending.json` covers a pending Chinese candidate that would
  overflow a 2047-byte note. `notes_save_failure_pause.json` covers a blocked
  write, a screen cycle and a successful “重试”. `sim/ci/review/spec.json`
  covers all three panel sizes, editor keyboard/commit states, pending-candidate limit, save retry,
  discard, cleanup, delete and pin results, load failure with retry, the delete
  confirmation and the 2048-byte newline limit state. `python3 sim/tools/notes_restart_test.py --build
 build/sim` runs the UI in two simulator processes against one data root and
 verifies text, to-do and pinned state after restart. Real device flash and
 physical power-loss behavior are not part of the host or simulator checks.
