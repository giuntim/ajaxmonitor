# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

@AGENTS.md

`.opencode/` (the skills, commands and references AGENTS.md points to) is gitignored, so it may be missing in a fresh clone.

## What this is

ESP8266 (WeMos D1) firmware that acts as a small SIA DC-09 receiver for an Ajax Hub 2 on the same LAN: it accepts events over TCP (SIA encryption disabled), replies with ACKs, tracks the alarm state and shows it on a green and a red LED.

## Commands

```sh
make test                  # host unit tests (g++ only, no board or Arduino core needed)
cp config.h.sample config.h  # required before building the firmware
pio run                    # build firmware
pio run -t upload          # flash
pio device monitor         # serial log, 115200 baud
```

There is no linter and no test filter: all tests are in one binary built from `test/test_all.cpp`. To run a single group, temporarily comment out the other `test_*()` calls in `main()`. New test functions must be added to `main()` by hand.

The sketch can also be built with the Arduino IDE, which is why `ajaxmonitor.ino` lives in the repo root; `platformio.ini` sets `src_dir = .` with a source filter to match.

## Architecture

All decision logic is in header-only, Arduino-free files so it can be tested on the host. Keep Arduino APIs out of `src/`; time is passed in as a `uint32_t nowMs`.

- `src/sia_protocol.h` (`sia::`): CRC, frame and event parsing, ACK building.
- `src/alarm_logic.h` (`alarm::`): SIA code classification, state updates, LED output as a pure function of state and time.
- `ajaxmonitor.ino`: WiFi, single-client TCP server, byte stream framing, GPIO. LED pins, polarity, blink intervals and the communication timeout are `#define`s here; network settings are in `config.h`.

Flow: TCP bytes → `handleFrame()` → `sia::parseFrame` → `sia::parseEvent` → `alarm::noteValidFrame` + `alarm::applyCode` → `sia::buildAckFor`. Separately, every `loop()` calls `updateLeds()`, which runs `displayState` → `computeLeds`.

### Protocol

Frame: `\n` + CRC (4 hex) + LEN (4 hex) + payload + `\r`. The CRC is CRC-16/ARC with init `0x0000`, computed on the payload only. ACKs are sent only when the CRC is valid and the event parses; otherwise the hub retransmits. The tests check ACKs byte for byte against real frames captured from the hub (listed in `PROJECT.md`).

### State rules that are easy to break

- `systemArmed` and `alarmActive` are independent. A restoral (`BB`, `FJ`, ...) clears only the alarm and never disarms; `OP` clears both.
- `BOOT` and `COMMUNICATION_LOST` are derived in `displayState()` and never overwrite the real state.
- Every valid frame refreshes `lastCommMs`, including `NULL`, `RP`, troubles and unknown codes.
- Code classification is deliberately asymmetric: unknown codes ending in `A` (except `AA`) count as alarms, but restorals are an explicit list with no generic fallback, because a false restoral would hide a real alarm.
- After 3 minutes in `COMMUNICATION_LOST` the board restarts (`restartIfStuck()`). The real state is carried across in RTC memory; without that an armed system would show as disarmed. New fields in `alarm::Status` that must survive go in `packStatus`/`unpackStatus`.
- Do not call `WiFi.reconnect()` in a tight loop: it aborts the attempt in progress.
- Compare times by unsigned subtraction so `millis()` overflow is handled. Blinking uses `millis()`, never `delay()`.
- Outside `setGreenLed()`/`setRedLed()`, no code should depend on LED polarity.

## Docs

- `PROJECT.md` holds the original requirements, including the authoritative LED semantics. `tasks/spec.md` lists boundaries: ask before changing the default TCP port or adding dependencies, OTA or MQTT/Home Assistant.
- Code comments, log messages, test names and most docs are in Italian (`WIRING.md` and `AGENTS.md` are in English).
