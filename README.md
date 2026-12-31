**English** | [简体中文](README_ZH.md)

# MicroTech Built-in Apps

This repository provides the LVGL built-in apps that ship with the MicroTech
firmware image. Each mounted Page owns an independent Screen; apps manage
their UI and foreground session through the App Manager lifecycle, read state
or issue operations through middleware services, and never own hardware
drivers directly.

ESP-Mosaico is the S31 reference product with a 480×480 AMOLED and
the S3 app set plus Camera. Wallpaper, Album, Files and
Recorder share one storage volume, the independent internal NAND volume at
`/media` on ESP-Mosaico and the removable SD card at `/sdcard` on other
products. The `DCIM` and recording layouts are the same on both.

## Directory Structure and Apps

- `common/` supplies UI primitives and optional layouts for S3/S31 AMOLED and
  P4 IPS. `app_ui_root_create()` creates a passive full-screen canvas with
  the caller's background. `app_ui_button_target_create()` and
  `app_ui_back_create()` provide a plain click target and a transparent
  52 px Back button. `app_ui_modal_create()` blocks touches behind custom
  dialogs. `app_ui_sheet_panel()` gives access to a standard sheet's content.
  `app_ui_round_ticks_create()` spaces ticks on a dial. The app chooses the
  inset, weights and colors.
  Overview, selection and status layouts from `app_ui_page_create_task()`
  scroll the heading with the content. Focus and dialog layouts keep the
  controls in one workspace. Dialogs include a close button. The heading and content
  let the root color show through. `app_ui_icon_button_create()` separates
  the touch target from its artwork and supplies a symbol fallback.
  Standard widgets use Warm Dark defaults, and an optional per-page palette
  colors the page and its sheets, buttons and toasts. `app_ui_page_set_palette()`
  applies it to a standard page and `app_ui_palette_bind()` to a custom root.
  Shared components include
  navigation/command rows, value rows and semantic status, retaining the async
  navigation API; grouped lists (`app_ui_group_*`, 1 px separators between
  rows), capsule buttons (`app_ui_button_set_kind` primary/secondary/danger),
  segmented control (`app_ui_chip_*`), status pill (`app_ui_add_pill`), in-page
  modal bottom sheet (`app_ui_sheet_*`), auto-dismissing transient toast
  (`app_ui_toast_show`) and the shared SVG icon set
  (`assets/ui_*.svg`, used through `app_ui_image` / `app_ui_icon_set_color` and
  the `image_id` variants of rows / actions /
  group rows). Size and spacing constants (4 px grid, 12/20/28/full radii, touch
  height) live in `app_ui_theme.h`. `app_ui_ime` adds a page-owned bottom
  keyboard host: Chinese pinyin uses the 4,011-character MIT 100ask dictionary
  through an app-owned T9 state machine, while English, number and symbol input
  use phone-style keyboard pages and password/text-field helpers. The English
  keyboard has a number row, three letter rows and a bottom punctuation/space/
  commit row; its symbol page is a scrollable long grid with a dedicated
  backspace key and extended common punctuation, math and currency symbols.
  The language switch is the bottom-left key where a phone places its language
  globe. The Chinese nine-key pad is phone-style: a context-sensitive left rail
  shows punctuation or ambiguous pinyin spellings, the main grid carries
  letter keys with their T9 digit hints, and long press enters the digit;
  the bottom row carries symbol, language, cursor, space, and commit controls.
  The composition strip shows only the selected pinyin spelling, never the T9
  digit sequence. The first row shows five candidates merged across
  matching spellings and an expand key. Expanding replaces the keypad
  with two more rows of six distinct candidates and a pager. Arrows stay
  at opposite ends, with the page number centered even on a partial page.
  The keyboard and candidate rows use the full page width; the app-manager
  pass-through
  edge-back gate classifies only a real inward gesture, so taps on edge
  functional keys remain ordinary key clicks. Showing the keyboard shrinks the
  page content through the existing page Flex layout; the component owns its
  styles because app_theme removes textarea/keyboard from the default theme
  mask. A textarea configuration's trailing `multiline` flag keeps the default
  single-line 60 px field when false and lets the caller size a multi-line
  field when true. `app_ui_ime_commit()` commits the active composition and
  returns false without hiding the keyboard when the commit fails. Call
  `app_ui_ime_destroy()` before `app_ui_page_destroy()`: it removes
  bound textarea and content callbacks before deleting the keyboard host.
- `home_app/` starts on “像素鱼缸” on first use and after a factory reset.
  Long press anywhere on a face, including the dial or a weather button, to open
  “主页风格”. A short tap on the battery opens “电池” in Settings. Drag the
  cards horizontally, and they snap to the closest face on
  release. Tap a side preview to center it. Tap the centered preview or “使用”
  to apply. Going back cancels the preview.
  The face and wallpaper filename survive restarts in `home_style`, independently
  of favorites. A factory reset clears both preferences.
  - “今日概览” shows a 60-tick ring that sweeps to the current second and drains
    at each minute boundary. The dial moves beside the time when weather or
    alerts need more room. The landscape and dial use daylight colors from
    06:00 to 17:59 local time and night colors otherwise. Tap the date for
    Calendar or the dial for Clock when those Apps are installed. Tap the
    weather summary for conditions and location details, “逐小时” for hourly
    forecasts or an active warning for the alert list. Cached and expired
    readings carry a timestamp when known.
  - “像素鱼缸” has four fish. Each tap drops three sinking pellets for the
    fish to chase. The tank holds up to four feeds at once.
  - “照片时钟” shows a built-in lighthouse. Tap to hide the readouts, then
    tap again or wait five seconds to restore them. In “主页风格”, tap “选图”
    for “默认壁纸” or a PNG or baseline JPEG directly under `DCIM/` on the
    shared storage volume. The source must match the screen exactly (368×448
    on S3, 480×480 on ESP-Mosaico, 320×480 on P4). Home reuses the decoded
    wallpaper on return and keeps it visible while reloading after a change
    on the same volume. It retries a transient
    read failure twice. If the storage volume is removed or the image is missing or
    invalid, the lighthouse appears. Home checks again when the volume is
    remounted or its contents change.
    A paired phone can set a wallpaper or restore the lighthouse. Home checks
    the photo at native size before saving. The new face appears immediately
    on an active Home screen or when Home next resumes. While the local style
    picker is open, the phone can upload a file and retry applying it later.
  - On every face, pull down from the middle of the top edge for the control
    center and timers. Swipe left for up to four favorite Apps, two per row.
    Swipe right from favorites to return. Two dots mark the current page.
    The pencil opens the picker, and a plus appears on an empty panel.
    Favorites follow `launcher_order` and skip Weather by default.
    HOME opens the full directory from a face and returns to the face from
    the Home subpages.
- `menu_app/` lists registered Apps in `launcher_order` with icons, names and a count.
  The grid uses four columns on the 480 px display and three on narrower displays.
  Hidden Apps, Home and the menu itself are excluded.
- `clock_app/` shows the local time, weekday, clock source, progress through
  the day and live summaries for countdown, stopwatch and focus. Countdown
  shows the time left on a ring. The stopwatch shows a 60-second scale
  and lap times. A vertical meter fills as each focus or rest period
  progresses. A central button starts or pauses the timer. The pencil opens duration or
  work/break presets. Custom duration uses successive hour and minute
  rollers. The bottom arrow returns from minutes to hours with the draft
  intact. Waking the display restores both the draft and the current step.
  The top-left close icon discards the draft at either step.
  The check mark applies the duration. Tap the flag beside Pause to record
  a lap. The page reads the lap count, last lap and fastest lap from
  `timer_service` when reopened. Reset in the options menu clears them.
- `recorder_app/` contains the recording home, playback library and details.
  During recording, the pause or resume control sits to the right of
  “停止并保存”. The progress bar tracks elapsed time
  against the 30-minute recording limit or the playback length. When
  recording ends, the page shows an “已保存 m:ss” receipt.
  When a command is rejected the status row gives the reason (insufficient
  free space, storage or audio unavailable, read/write failure); the
  auto-stop receipt at the 30-minute limit is "已保存 m:ss · 达到上限" (limit
  reached); the service entering ERROR does not lock the round button, and the
  next tap retries; capacity and the 30-minute limit are merged into one line
  of metadata. An unmounted volume shows "内置存储未挂载" on Mosaico or
  "存储卡未挂载" on the SD boards. The home page reads the index count and
  requests a fresh index after changes outside the app.
  Each playback library row pairs the duration with a short file identifier.
  Local recording times include seconds when available. Tap a row for a
  detail page with the full filename as its title, duration, size, recording
  time and playback controls. The delete confirmation repeats the filename.
  Successful deletion returns to
  the list. When the index generation or
  the content revision does not match, the list refuses the jump and the
  detail page hides play and delete and shows "内容已变化" (content has
  changed). Long-pressing any row in the list enters multi-select: the row-end
  arrow becomes a check mark. The bottom bar has a close icon, “全选” or
  “全不选”, and “删除 N”. Tapping or holding a row toggles selection, and
  clearing the selection exits. The list keeps the original rows and scroll
  position through selection, confirmation and deletion. A changed storage
  generation or content revision clears the selection and dismisses the prompt.
  One confirmation submits the selected targets to `recorder_service` as one
  batch. The page shows progress, reloads the list on completion and displays
  “已删除 N 个录音” or the reason for failure. Unmount cancels remaining removals.
- `calendar_app/`: Gregorian month calendar page, reading only `time_service`
  local time and quality; provides previous month / next month / today
  navigation, a read-only seven-column grid and a date summary (weekday, ISO
  week number, day of year). Tap the summary to open the day roller and
  confirm with the check mark. A red outline marks today, and a dark fill
  marks the selection. The cues can overlap. The page checks for a day
  change every second and fits a six-week month on one screen. Waking the display preserves the selected
  date. Tap Today to return to the current date.
- `calculator_app/`: single-page four-function calculator, a static page (no
  timer/subscription) with a fixed 5 x 4 keypad; the expression row and the
  result row are each single-line and right-aligned; the engine is the pure
  logic module `calculator_math`, supporting decimal point, ±, percent and
  backspace, evaluating left to right in operation order; divide-by-zero and
  overflow enter an error state and are reset by `C` or a digit key. The
  calculation survives screen rebuilds within the same page instance.
  Erasing the last digit leaves an explicit zero. With no right operand
  entered, equals repeats the left operand. Computed values retain their
  numeric precision independently of the formatted display.
- `level_app/` shows the IMU tilt on two axes. Concentric circles mark
  tilt magnitudes of 5° and 10°. Ticks around the rim mark direction in
  10° steps. Short `chore_service` tasks load and save the calibration
  offset across mounts. A factory reset restores the zero offset.
- `compass_app/` is available on Mosaico only. It shows the clockwise bearing
  from magnetic north to the screen's top edge, tilt compensated with IMU
  acceleration and per-sensor corrections for the two magnetometers. First-use
  calibration covers the screen facing up and down while level, plus each
  of the four edges facing up with the screen vertical. Turn slowly about
  the vertical axis in each pose. The counter shows retained samples and
  the arc shows coverage across faces. The app keeps the requested pose
  visible during overload and identifies the sensor needing more samples.
  A failed fit displays the reason. The dial shows “单传感器” whenever only one
  magnetometer contributes to the current bearing. The app requests magnetometer sampling
  from `power_service` only while resumed. It displays the bearing and
  calibration progress from `compass_service` and hides the bearing when
  readings are invalid or disturbed.
- `camera_app/` on P4 and ESP-Mosaico provides a full-screen live preview on
  the `preview` route, 320 × 480 RGB565 on P4 and 480 × 480 on Mosaico.
  The page reads the connector label, supported controls and polling intervals
  from `camera_service_get_capabilities()`. Swipe inward from either edge to
  leave the viewfinder.
  When edge navigation is disabled, a Back button appears. RESUME starts a
  `camera_service` session. Its passive LVGL timer is created (paused)
  once after hardware availability is confirmed and before
  `camera_service_start`, and resumed only after start succeeds, borrowing
  frames without copying. Polling starts at 15 ms in each session. P4 keeps
  that interval. After the first frame, Mosaico waits 32 ms after a successful
  acquisition and retries every 4 ms if the next frame is still pending.
  On stream failure the timer pauses and releases the
  borrowed view without calling `camera_service_stop` in tick, showing Retry.
  `ESP_ERR_NOT_FOUND` on acquire keeps the current frame. Missing P4 hardware
  shows a power-cycle cable-check hint without Retry. Missing Mosaico camera
  shows “关机后将摄像头插入左侧 H2” without Retry. PAUSE pauses the timer,
  unbinds and drops the image cache, returns the borrowed view and stops the
  session, keeping session/retry state on failure. While the camera is in
  the foreground the screen stays on, with auto-dim/off suspended (manual
  screen-off remains available) and normal timeout behavior restored on exit.
  The shutter saves a PNG in `DCIM` on the mounted volume, 320 × 480 on the
  P4 SD card or 480 × 480 on Mosaico’s internal MicroTech volume. By default
  the app saves the visible preview. With flash on, it waits for a lit frame. In Mosaico
  preview, “补光 关” / “补光 开” toggles single-shot illumination and
  “镜像 关” / “镜像 开” toggles horizontal mirroring of both preview and
  capture. Both options start off in each session. The shutter stays disabled
  until the first frame after a mirror change, during capture or save, and
  when the volume is unavailable. The preview reports success or
  failure. Tap the last successful shot at bottom left
  to review it and return directly to the viewfinder. “相册” opens the
  independent album grid, including when the camera is missing.
- `album_app/` (S3, S31 and P4 reference products) displays a three-column grid
  of photos from the shared storage volume's top-level `DCIM` directory. Import PNG and
  baseline JPEG files there. Refresh rescans the directory. Tap a thumbnail
  to open the full-screen viewer. Swipe horizontally or use the arrows to
  cycle through photos, including past damaged images. Tap the image to
  toggle controls. The trash action uses `photo_service` to resolve the image
  path, then confirms the filename and sends the original generation and
  revision to `file_service` for deletion. The screen
  stays on while browsing. Manual screen-off preserves the selection on
  the same unchanged volume.
- `files_app/` provides paginated shared storage browsing and details. The
  browser title is the current directory path or name. The header offers
  refresh in the browser and a trash icon in details. The pager holds the up
  arrow below root, which opens the parent directory, and page arrows appear
  as needed. Rows wrap to show full file names and grow to fit the content.
  Tapping a directory opens it. The "当前目录详情" (current directory details) of a non-root
  directory supports explicitly deleting an empty directory. 16 entries per
  batch, and the previous batch is restored through a bounded re-enumeration;
  the directory, batch position and versioned selection are retained for the
  App lifetime and restored after returning from the detail page or remounting
  the screen. The page receives result copies into its own heap buffer, and
  selection and deletion bind the relative path, the mount generation and the
  content revision number; old rows cannot be selected during a read/page
  turn. Details show the full path, type, size and actual modification time;
  the delete confirmation shows the full relative path. Deletion is
  nonrecursive. Busy, stale, non-empty
  directory, permission, path too long and media failure are hinted
  separately.
  A new list request immediately invalidates the displayed batch, and the old
  rows are cleared by the poll timer after the tap callback returns; submit
  rejection and async failure also do not keep the old directory contents.
  With no mounted storage volume the hint points to storage management to
  remount, and busy versus media failure are hinted separately. The device status page treats
  both READY and BUSY as mounted, and BUSY keeps the warning color.
- `notes_app/` provides `root` and `editor` routes. The plus icon opens the
  creation menu. A gold edge marks pinned entries. Paper, peach and mint
  backgrounds distinguish notes, pending tasks and completed tasks.
  A row opens the editor. The second line also spells out task status. The ellipsis opens completion, pin, conversion and deletion
  actions. The menu and individual delete confirmation preview the first
  two nonblank lines. Each record has a file in the configured `app_storage` data root.
  The app retains up to 64 records of 1 to 2048 UTF-8 bytes, with normalized
  `TODO`, `DONE` and `PINNED` flags; whitespace-only text is rejected. Pinned
  records come first, followed by non-pinned incomplete to-dos, plain notes and
  completed to-dos, newest ID first within each group. Loading and storage
  failures show distinct loading/error states with retry; IO errors fail the
  load instead of being reported as corrupt files. Editor text auto-saves after
  600 ms of idle input, flushes on page pause, and keeps the page with a
  load/save/delete failure sheet offering retry or discard; empty drafts create
  no file, and clearing an existing record opens a delete confirmation on leave
  while a screen-suspend pause preserves it. The list supports completion
  toggles, pin/kind changes, confirmed deletion, and confirmed batch cleanup of
  completed to-dos that continues past partial failures. Corrupt files are
  counted and preserved. See [`notes_app/README.md`](notes_app/README.md).
- `diagnostics_app/`: hardware self-test page, opened from the five-tap entry
  on the settings page. The audio row shows “占用中” whenever `audio_service`
  has a live lease. Mosaico shows both magnetometers, a vibration self-test,
  gesture counts, cell readings, time and measured mean current by power
  state, and standby wake and failure counts. The LED test appears only
  on V1.0. The `HIDDEN` flag keeps it out
  of the normal app catalog.
- `settings_app/` groups “显示与电源”, “电池”, “声音” and “按键设置”, followed
  by “Wi-Fi”, “蓝牙”, optional “连接向导”, then “设备状态” and “关于与维护”.
  Mosaico uses “声音与触感” for the same `sound` route. Its vibration switch
  retains the selected “轻”, “中” or “强” intensity while disabled.
  “显示与电源” provides “抬腕亮屏” and “翻转熄屏”. Gold and blue meters show
  brightness and volume on the respective pages.
  The “电池” row shows the battery level with charging or saver status.
  Both this row and the battery card in “设备状态” open the battery overview.
  “电池用量” shows a 24-hour trend and seven days of screen and foreground
  app time. Tap a daily bar for details. “电池详情” shows Mosaico cell voltage,
  signed current and power magnitude, or PMU readings on supported boards.
  Mosaico shows the gauge's 65 mAh design capacity separately from the
  learned full capacity. If the design capacity is missing or differs,
  “未匹配” appears and capacity, cycle count, health and time estimates
  are unavailable. “省电与提醒” offers automatic saving
  at 10%, 15%, 20% or 30% (default 20%). Low-battery alerts at 20% and 5%
  and foreground time tracking start enabled. Full-charge alerts start
  disabled. Disabling tracking or clearing history requires confirmation.
  “按键设置” opens a two-page flow. Choose “AI 键” or “BOOT 键” on Mosaico,
  “主页键” or “电源键” on S3/P4, then bind its “单击”, “双击” and “长按” rows from a picker of
  “无操作”, “系统主页”, “返回上一级”, “控制中心”, “最近任务”, “开关屏幕”,
  “亮度 ±”, “音量 ±”, “切换静音” and “电源菜单”; unsupported audio actions are disabled and
  explained, the current value is marked “已选”, a selection saves immediately
  through App Manager and persists in NVS, and “恢复默认” asks for confirmation
  before restoring the default bindings. The device page shows “联网方式” as “Wi-Fi”, “手机共享” or “离线” and
  links to storage and local time. The time page and Clock identify phone
  synchronization as “手机校时”.
  Settings provides screen-off and supported standby delays, power details,
  connection management, runtime firmware information, a separate storage
  page and a factory reset confirmation page. The storage page shows mount
  status, total and free space, and current activity. It offers remount,
  refresh, safe unmount and confirmed format or recovery. Busy volumes block
  destructive operations. On Mosaico, “内置存储” offers “初始化内置存储”.
  Only “清除并初始化” confirms erasing the entire NAND and creating a new volume.
  Tap the level summary on the display or sound
  page for the shared system editor. Short relative drags make fine changes,
  longer drags increase the rate and a changed release commits once.
  Releasing outside the pad cancels the preview. Speaker mute leaves the volume
  intact. Without an audio path the controls are disabled and the level is
  “--”. An in-page bottom sheet confirms forgetting a network or unbinding.
  Factory reset preserves photos and recordings. The confirmation page blocks
  duplicate requests while saving and allows a retry after failure. Once the
  request is saved, the page shows that it takes effect on the next boot,
  even if the device cannot restart immediately. The Wi-Fi page also opens
  a credential page from the plus icon or an unsaved scan result. The eye
  icon controls password visibility. The refresh icon scans for networks.
  SSID/password entry uses `app_ui_ime`, validates the connectivity-manager
  SSID/password policy, and submits through
  `connectivity_manager_request_connect()`. Settings, Setup and Weather share this
  credential page in `common/`. Settings, Setup and the shared credential page
  use `connectivity_manager_decode_status()` for Wi-Fi status events.
  A screen rebuild restores the SSID and
  editing field. Leaving the foreground clears the password. The active
  IPv4 link, nearby networks and other
  saved networks are grouped without repeating an SSID/security pair. Saved
  rows offer direct connection, password replacement for personal networks
  and confirmed removal. Clearing every entry has a separate confirmation.
  Both Wi-Fi pages distinguish unsaved link credentials from a failed default
  network or switch update. The network list keeps the unsaved-link warning
  until the matching credentials are saved or the link is lost.
  The page distinguishes retry and shutdown countdowns. A failed scan labels
  retained results as the previous scan. Switch, connection or removal, and
  scan requests have UI wait limits of 15, 30 and 40 seconds respectively.
  The credential page subscribes while foregrounded, matches terminal events
  by operation ID and polls every 500 ms as a fallback. It rejects a new
  connection if the result subscription is unavailable. The form is locked
  during connection and cancellation; the user can still back out. If the
  saved network list is full, the warning points to removal in Settings.
  A replacement target immediately clears the old password. If the cancellation
  queue is full, the page retries on the timer and waits for admission or the
  old operation's terminal before allowing a new connection.
- With `MT_PRODUCT_HAS_BT_HEADSET`, “蓝牙耳机” in Bluetooth settings
  shows saved headsets and nearby devices. Leaving the page stops discovery.
  The management sheet offers connect, disconnect, and confirmed removal.
  Bluetooth settings show a phone pairing reminder when `repair_needed` is set.
- The Bluetooth pairing action and the setup binding page asynchronously
  enable Bluetooth, wait for readiness, then open a single pairing window.
  Leaving cancels the pending action or closes its window. Bluetooth stays
  enabled. Viewing ordinary settings preserves the switch state. Compare the
  six digits on both screens before confirming. For bound phones, Settings
  shows “正在验证” before authentication, “正在恢复” during recovery and
  “已连接” after authentication. Phone setup waits for the control channel
  to be ready before prompting the user to send Wi-Fi settings.
- Home and Weather show city and district, then the available locality or
  region, then “当前位置”. A previous phone reading is marked “上次” and
  supplies no alerts or forecasts.
- `setup_app/`: a `HIDDEN` first-use wizard. “手机配网” opens a 120-second
  BLE pairing window for an unbound device and holds the display awake while
  pairing. A bound phone can send Wi-Fi settings without pairing again.
  “在设备上配网” scans nearby networks and allows manual SSID entry without a
  phone. Scan results belong to the page's request; a failed rescan labels
  any retained results as previous. Binding or saving a profile alone does
  not finish setup. A phone CONNECT can confirm the same network again.
  If it falls back to another network, retry the requested SSID or return
  and choose “使用当前网络”. Reopening the wizard treats an existing link as
  the current network, not a new fallback. The selected network must have an
  IPv4 address and persisted credentials. A radio startup failure offers a
  new scan. An unavailable Wi-Fi service prompts a restart instead.
  “进入主页” records completion; “稍后设置” records deferral. Both skip the
  wizard on later boots. If saving fails, retry or use “仅本次进入主页”.
  Opening “连接向导” from Settings returns there instead of replacing it with
  Home. Switches, disconnection and removal remain in Settings.
  External operation terminals refresh the current network snapshot. Only
  the matching operation ID completes a local request; a late completion
  cannot replace newer link facts.
- `weather_app/`: tap the observation, the next four available hours or the
  weekly range to open the corresponding forecast tab (“实况”, “逐小时” or
  “7 天”). The hourly
  preview shows the highest precipitation probability among the displayed
  hours and a bar below each temperature for that hour's probability. A tinted
  warning row identifies active alerts. The list and details use the alert
  title. Swipe between tabs or tap their labels. The hourly chart covers up to 24 readings. Daily ranges share
  one temperature scale. Alert severity,
  status, and type names accept both English API values and localized Chinese
  values; known English vocabulary is mapped to Chinese while non-ASCII Chinese
  values pass through unchanged. Home and Weather use the same
  `weather_service` summary for the active count and next status change.
  The list initially shows active warnings first. Time changes update the
  labels in place, including “未生效”, “已结束” and “已解除”. Details show the
  validity period and protective advice before the description.
  The location, status and refresh button scroll with the cards. Long names
  use up to two lines, breaking between city and district
  when both fit individually. When only a shorter name fits,
  the full location appears at the end of the forecast. Temperature sizing
  uses the rendered width, including the sign and degree symbol.
  Pull down or tap refresh to request an update. When offline
  without a reading, enable phone sharing or open Wi-Fi settings and return directly to Weather.
  With a reading, the offline header shows the cache or expiry label and
  the last known update time. The date appears when the local day changes.
  The root page groups the data source and update time with humidity,
  precipitation and wind speed. It labels cached or expired observations
  and highlights reused locations. Other service errors take precedence over the timestamp. Forecasts and
  alerts identify cached, expired and truncated data.
  The sky behind the temperature and translucent panels follows the current
  condition. Explicit day and night codes take precedence over the local
  clock. Cached and expired readings mute the sky. A previous location or
  missing observation uses a neutral gradient. Forecasts and alerts use a
  darker version of the same sky. The App reads `weather_service` snapshots
  and local time from `time_service` and performs no network, JSON or cache I/O.
- `music_app/` has eight routes for startup, playback, playlists, the sidebar,
  queue, lyrics, sign-in methods and QR login. The startup route reads the
  service snapshot before mounting so the first frame can show the player
  or login page directly. Pending requests show the current wait reason.
  Errors offer retry. Music declares
  `APP_MANAGER_APP_FLAG_TRANSIENT_ROOT` so a cold start from the control-center
  card opens only the player. The two login routes are transient, so Back from
  QR login still returns to channel selection. If Music was backgrounded during
  startup or login, opening the player from the card retires those entry pages
  in the same navigation. Back returns to the previous App. With no track,
  the player opens all playlists or goes directly to daily recommendations
  and liked songs when available. During playback, tap the cover or title for
  full track details and the three-line preview for lyrics. The cover is
  120 px on S3 and 96 px on P4. A 76 px play/pause button sits between
  52 px track controls with volume and more options at the ends of the row.
  Queue position and elapsed time are read-only. The top-right button
  opens the catalog. The volume icon reflects speaker mute and opens the
  system editor. The button below the artist shows the current mode with
  an icon and a label. Tap it to cycle through sequential playback, repeat
  all, repeat one and shuffle in place. The ellipsis offers the queue and
  stop actions. Stopping clears the queue after
  confirmation. Returning to the catalog or login closes any open track
  details, playback options or stop confirmation. Recoverable failures offer retry.
  The sidebar is a long scrolling page that shows the current signed-in account
  avatar and display name, and includes personal radio, daily recommendation,
  liked playlist, self-created and available collected playlists, and confirmed
  logout. Tap a playlist cover to play from the first track or a row to
  start at that song. The playlist uses 10-track pages with adjacent
  prefetch. The queue uses 20-track pages with a live summary, track selection and
  confirmed removal. A fixed footer provides page numbers and direction
  buttons only for multi-page lists. Lyrics reuses seven rows, wraps long lines and
  follows the current line. Paging or scrolling pauses following without
  pausing playback. Tap "回到当前" to resume following; a new track also
  restores it. Login is split into channel
  selection and a dedicated non-scrolling QR page with stable channel identity,
  a centred code, an expired-code refresh overlay and retry for service
  failures. A loaded credential is shown as validating rather than logged in,
  and a credential-storage failure is distinct from session expiry. On confirmed
  expiry the App opens the login-method page and removes old music pages through
  one serial, retryable cleanup sequence, so back cannot reveal stale account
  screens. Reopening the QR page for an expired session starts the code request
  immediately. The App
  consumes `music_service` snapshots only and performs no network, JSON,
  image-decode or audio I/O; playback, login and queue state live in the
  middleware service. The system editor applies the product volume via
  `audio_service`. `music_service` builds the queue from one playlist, exposes
  queue snapshots and supports queue switch/remove; collected playlists come
  from the account catalog, and the whole collected section is hidden when
  `collected_ok` is false. Seeking, buffered ranges and downloads are absent.
- `flybirds_app/`: tap the field or the play icon to start through the opening
  shown at rest. The score overlays the playing field. `flybirds_game` centres the first gap, limits
  subsequent height changes to 64 px and increases speed from 80 to 120 px/s
  over the first 20 points. Restarts advance the course generator. The header shows the
  best score before launch and the live score during flight. The result shows
  a new record or the cause of the crash. Music and effects can be changed
  before launch, during pause or after a run. The simulation uses elapsed
  foreground time, excluding pauses and capped at 100 ms per update.
  `flybirds_synth` synthesizes 8 bars of chiptune music and four sound
  effects on 16 kHz stereo, and `flybirds_audio` mixes on a single-writer task
  and then writes to `audio_service`; the audio task does not call LVGL, takes
  an exclusive PLAYBACK lease first, stays silent while externally occupied
  and retries every 2 s in the foreground, and does not contend with other
  writers for DMA; the high score and the music/sound-effect switches are
  stored in a versioned `flybirds_pref` Blob and cleared by factory reset.
  The writer's completion signal precedes synth/PCM reuse; a failed close or
  lease release keeps the handle, and later open/close retries. The page's
  PAUSE pauses ticks only after audio close succeeds, and a failed navigation
  can still continue the game. Restart resets the score immediately.
  With no music and no active sound effect,
  phases advance in batches at sequencer boundaries and zero PCM is output;
  silence does not change the beat, the lease or the supply period; an invalid
  preference Blob size uses the defaults, and actual storage errors continue to
  be reported.
- `tests/host/`: host tests and minimal dependency fakes for shared
  navigation, the weather icon mapping table, the factory reset confirmation
  page, the Setup Wi-Fi adapter, the Wi-Fi credential validation/connection
  flow, apps persistence, and each app's pure logic modules (`*_math`); the
  authoritative test target list is `add_apps_host_test` in that directory's
  `CMakeLists.txt`.

Each App declares its read-only assets individually in `resource_manifest.cmake`.
Images live in `assets/` as SVGs with a `viewBox` and explicit colors. The build
uses `tools/asset_pipeline/svg2png.py` to rasterize each export uniformly and
the pinned `LVGLImage.py` to produce uncompressed BIN files for `res`.
`shape-rendering="crispEdges"` selects nearest-neighbor sampling for pixel art.

A record has the form `source|output|semantic ID|width|height|kind[|policy[|parameters]]`.
Six-field SVG and PNG records retain their original dimensions. Fonts are
copied unchanged. For SVGs, `cmake/mt_image_sizes.cmake` resolves the following
policies before generating the image table and staging the files.

| Policy | Export |
| --- | --- |
| `FIT` | Multiply both design dimensions by `min(panel width / 368, panel height / 448)` and round to the nearest pixel. A comma-separated list adds square design sizes. |
| `LAUNCHER` | Apply `FIT` and include the 42-unit grouped row and 52-unit shortcut picker exports. |
| `FIXED` | Keep the declared pixel box, as for the 30 × 24 Flybirds collision sprites. |
| `WIDTH` | Fill the panel width and derive the height from the design ratio. |
| `COVER` | Center-crop to a specified native canvas. Large backgrounds are split into strips of at most 64 KiB each. |
| `SLICE` | Select an atlas region by canvas width, left offset and horizontal mirror flag. |

`WIDTH` and `COVER` accept `RGB565` for opaque backgrounds. Other images use
`RGB565A8`. Home supplies separate full-screen and carousel artwork. Its fish
bodies and tails are exported in both directions. Animation moves those
parts at native size. Weather uses 40 design units for Home and forecast rows
and 32 for the overview. The vendor sources are QWeather Icons `N-fill.svg`
files (MIT, `weather_app/assets/qweather-icons-LICENSE.txt`).

`app_image_ids.h` defines the semantic IDs. `app_ui_image()` selects the
requested design size and falls back to the primary export, then an LVGL
symbol. A 72-unit App icon is 72 px on S3 and 63 px on P4. Menu and Home center
it in a 72 × 60 px window. The task switcher centers it in a 52 px window.
The image is drawn at native size and touch areas keep their layout dimensions.
`tests/resources/test_icon_fit.py` checks the visible ink against these windows
and the smaller exports. Run `python3 tools/agent/mt.py py resources` from the
project root after changing an asset, manifest or ID.

The shared UI icon set lives in `common/assets/`, is registered by
`common/resource_manifest.cmake` into the `APP_IMAGE_UI_*` semantic segment,
is committed with a neutral INK final color, and is recolored at runtime via
`lv_obj_set_style_image_recolor`; `app_ui_image()` falls back to an LVGL symbol
when the image is missing. Setup uses the shared check icon for success.

The standard heading shows Back when a destination exists and either edge
navigation is disabled or setup owns an exclusive flow. Back and actions
added by `app_ui_page_set_action()` use 28-unit icons inside 52 × 52 px
targets. Each visible button takes a position in the row. The title and
subtitle wrap in the remaining space. Pages can toggle the visibility of
mutually exclusive actions.

`app_ui_group_add_switch()` uses one touch target for the label, gap and
switch. The row changes the switch state on an accepted click and sends
`LV_EVENT_VALUE_CHANGED` once. A drag onto the knob leaves the state intact.

Pull-to-refresh is configured by `app_ui_pull_refresh_attach()` in MOUNT and
enabled by `app_ui_pull_refresh_resume()` in RESUME. Dragging down on
`content` or a clickable root moves the heading and content together up to
56 px while the weather sky stays fixed. The hint appears when a line of text
fits. Releasing at 25 px or more fires the refresh callback
and keeps “正在刷新…” visible until the 140 ms return animation starts via
`app_ui_pull_refresh_set_refreshing(false)` (or the 8 s fallback). The weather
root page bubbles drags from its cards to the content so a pull at the top
can call `weather_service_request_refresh()`. Taps open the corresponding
pages. The Wi-Fi settings page reuses the scan request and leaves drags on
clickable network rows to normal scrolling. Pages call
`app_ui_pull_refresh_pause()` in PAUSE and `app_ui_pull_refresh_resume()` in
RESUME so no gesture handler or fallback timer survives a successful PAUSE.
`app_ui_page_create_home()` has no separate content layer (root == content),
so pull-to-refresh ignores that page and leaves the state zeroed and detached.
Start below the top 24 px to refresh. A downward drag from the middle of
the top edge opens the control center, leaving 76 px at each corner for
page controls.

Each app describes its typed ops and private memory size with a plain `const`
Page definition, and explicitly binds `page_id`, the definition and the route
`user_data` in the App-private route table. App descriptors
(`APP_MANAGER_APP_EXPORT`, its `APP_MANAGER_APP_EXPORT_META` variant, and
`APP_MANAGER_APP_EXPORT_META_CARD` when the App also provides a control-center
card) go into the `.app_manager_apps` link section; the `apps` component uses
`WHOLE_ARCHIVE`, and the App Manager linker script keeps and discovers that
section. A control-card provider is App-owned: it mounts only beneath the host
passed by the control center, implements `is_active` from a service snapshot,
and releases all card state in `unmount`. The Music, Clock and Recorder Apps use
this for live playback, timer and recording summaries. Each row opens its
source. Playback and timer controls live on their respective pages. When adding an app, implement the lifecycle ops in a separate
directory, add one entry to `app_catalog.cmake` and declare its sources,
includes, services and capabilities in that App's `app.cmake`; the active
product manifest decides whether the App is compiled, linked and packaged.
Do not use recursive globs. `tests/docs/test_app_registration.py` verifies
that every source is catalogued and that consumers use the product expansion.

Pages declare only the lifecycle phases they actually need; there is no need to
write empty callbacks for unused phases. For example, a static page needs only
`.mount` and `.unmount`; add `.resume` and `.pause` when foreground refresh is
needed; add `.start` or `.stop` only when state must be retained across mount
cycles. New apps use typed ops; raw handlers exist only for compatibility with
old pages.

Page UI is created and destroyed only in `ONMOUNT/ONUNMOUNT`, and the root
object must be attached to the Page Screen. LVGL timers may be created in
MOUNT, but a newly created timer must be paused immediately; only ONRESUME may
activate it, and ONPAUSE must pause or delete it. Event subscriptions, workers
and service sessions start and stop only in `ONRESUME/ONPAUSE`; a failed
cleanup must keep the resource handle and allow a lifecycle retry.
Every page's private state is constrained to
`APP_MANAGER_PAGE_STATE_BYTES` by a static assertion. All product pages use
typed Page ops, and alert details receive a value-copied alert key through a
Typed Blob; new pages follow the same lifecycle boundary.

When a Weather page returns to the foreground it subscribes to
`WEATHER_SERVICE_MSG` first and then acquires the current immutable snapshot,
and on pause it unsubscribes first and then releases; events only trigger a
re-fetch by generation and do not copy the hourly, daily or alert arrays.
MOUNT only builds widgets from passive state. Snapshot acquisition is a
foreground resource and therefore happens only in RESUME or a UI-dispatched
event, never in a render helper called by MOUNT. UNMOUNT still releases any
retained lease defensively because rollback and failed-STOP paths can bypass a
normal PAUSE. Alert details
read the alert key from the START/NEWINTENT arguments of a versioned Typed
Blob and do not depend on a mutable global shared across pages. The detail
page's temporary formatting buffer lives on the UI worker task stack. Weather
icons reference mmap descriptors by semantic ID and fall back to LVGL symbols.
Each mounted weather or alert view owns a separate RGB565 sky buffer in
PSRAM. A one-second timer runs on the foreground page to track time changes,
including when the image allocation fails. A change of condition, day or night phase, or freshness repaints the
buffer. UNMOUNT removes the image before releasing its pixels. If allocation
fails, the page keeps its solid background. `weather_theme_test` checks scene
selection and text contrast.

The recording app writes 16 kHz/16-bit/dual-channel WAV through
`recorder_service`. Recording, playback, deletion and the `.part` to `.wav`
finalize are all executed asynchronously by the service worker, and the page
only submits commands and reads generation snapshots; when the service is
unavailable or the finalize fails, the page stays visible and allows a retry.
The file page keeps the latest index published by the service in an
independent heap buffer (at most 32 entries), takes the row title from that
row's modification time, and on tap hands the complete row metadata to the
App-scope pending selection (`recorder_app_select`/`copy_selection`: a 192-byte
path exceeds the 88-byte Typed Blob payload), then opens the detail page
instead of re-querying by index. That selection is cleared when the App stops
or the deletion succeeds; MOUNT only copies it without consuming it: screen-off
does PAUSE + UNMOUNT and screen-on remounts the same Page, so the detail page
must still resolve the original recording and keep reflecting the playback
state.
After a storage or index generation change, the list refuses to open that row
and hints "列表已变化" (list has changed), and the detail page hides play and
delete and hints "内容已变化" (content has changed); even with the same path it
will not switch to a replacement file. The row list is rebuilt by a 250 ms poll
timer after the callback returns, and the row metadata copies are released on
unmount. Both deletion dialogs retain each original target. The service stops
playback when needed. The detail page shows “删除中” after admission and
returns to the library only when the same `operation_id` completes with
`last_error == ESP_OK`. On failure the page shows the mapped reason.
The level uses IMU acceleration to compute the pitch and roll angles, and
calibration reads and writes complete through `chore_service` short tasks,
whose result the page only consumes; the calibration is persisted by the Apps
storage helper, and `apps_factory_reset_persisted_state()` deletes it and
reloads a zero offset. Compass calibration is likewise read and saved through
`chore_service` as one versioned `compass_cal` record, which factory reset erases.
The diagnostics page is opened from the five-tap entry
in settings and does not appear in the normal app catalog.

## ESP-IDF Integration

This repository depends on the App Manager and the MicroTech middleware. Add
the relevant component directories to the project root `CMakeLists.txt`:

```cmake
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/layers/app_manager"
    "${CMAKE_CURRENT_LIST_DIR}/layers/middleware/components"
    "${CMAKE_CURRENT_LIST_DIR}/layers/apps"
)
```

Declare `PRIV_REQUIRES apps` in the firmware entry component so that the
built-in app archive participates in the final link. The project must also
provide `app_core`, `app_theme`, `event_bus`, `chore_service`,
`connectivity_manager`, `device_link_service`, `factory_reset_service`,
`time_service`, `timer_service`, `power_service`, `battery_service`, `imu_service`,
`audio_service`, `sd_storage_service`, `recorder_service`, `weather_service`,
`music_service`, `photo_service`, `camera_service`, `compass_service`,
`onboarding_service`, `nv_storage`, `freertos`, `heap`, `fatfs`,
`esp_app_format`, `esp_hw_support`, `mt_log` and LVGL; the authoritative
dependency list is the root `CMakeLists.txt`. The components require ESP-IDF
5.1 or later, with external RAM task stack support enabled.

## Host Tests

Run from this layer directory:

```sh
cmake -S tests/host -B /tmp/mt-apps-host -G Ninja \
    -DAPPS_SANITIZER=none
cmake --build /tmp/mt-apps-host
ctest --test-dir /tmp/mt-apps-host --output-on-failure
```

`APPS_SANITIZER` also supports `address` (ASan/UBSan) and `thread` (TSan). The
current host tests verify RUN/BACK/OPEN_PAGE requests, unified command pool
admission failure, ID value copying, completion exactly once, the weather icon
mapping table covering all main and small image resources with no dead
resources, failure retry and duplicate-success prevention of the factory reset
confirmation page, level calibration save/load and factory reset clearing, the
flybirds physics/scoring/collision and the synth silence/mix boundaries, audio
stream ownership and stop failure retry, factory reset clearing of the flybirds
preference and of the two calibration keys, and saved network operation
filtering, snapshot callbacks and cancel cleanup; they do not replace
on-device UI, Numeric Comparison confirmation, BLE, wireless and memory
verification on the ESP32-S3.

Failure-recovery tests for the audio, storage and clock worker adapters, and
cross-layer lifecycle tests for product pages, live in the main project's
`tests/integration/` and run the normal, ASan/UBSan and TSan configurations
through `CROSS_LAYER_SANITIZER`.

## Design and Change Boundaries

Page resources must correspond to the App Manager lifecycle, and a stable
background page must not retain LVGL objects, timers, event subscriptions or
page workers; a failed release must be reported and leave a retryable state.
Wi-Fi connections and system SNTP may exist across pages and are owned by
`connectivity_manager` and `time_service` respectively. The UI worker only
posts audio, file and RTC commands and reads thread-safe snapshots; it never
executes PCM, file I/O or RTC I2C directly. Follow the main project's
`doc/code-style.md`; do not modify ESP-IDF, `managed_components/` or middleware
implementations to work around problems in this layer.

## License

This project is licensed under the [MIT License](LICENSE).
