**English** | [简体中文](README_ZH.md)

# Apps Host Tests

These tests compile the production shared navigation helper, Settings factory
reset confirmation page, and Setup Wi-Fi adapter against small host fakes. They
cover RUN/BACK/OPEN_PAGE submission, gateway-owned ID copies, admission failure,
exactly-once completion, durable-reset request failure and retry, successful
request de-duplication, Wi-Fi session and operation filtering, callback delivery,
and retryable teardown. App UI host tests also cover CJK prose wrapping and
kinsoku breaks, constrained single-line label heights, add-only header actions,
pull-refresh attach/resume guards, toast replacement/dismissal, IME T9
composition/teardown behavior, weather alert freshness, alert severity/status/type localization for English and
Chinese API values, and the pairing-window state machine.

The suite also compiles each App's hardware-independent logic module on its own
(every `add_apps_host_test` target in this directory's `CMakeLists.txt`): tilt
angles and calibration, Gregorian calendar conversions, and calculator entry
editing, evaluation and display formatting. Add the new module there — the list
is a sample, not the registration point.

Run the normal profile from the repository root:

```sh
cmake -S layers/apps/tests/host -B /tmp/mt-apps-normal -G Ninja \
    -DAPPS_SANITIZER=none
cmake --build /tmp/mt-apps-normal
ctest --test-dir /tmp/mt-apps-normal --output-on-failure

```

`APPS_SANITIZER=address` or `thread` selects the sanitizer profile; use a
separate build directory for each.

These host checks do not replace ESP32-S3 UI, radio, or memory validation.
