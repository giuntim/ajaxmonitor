# Implementation Plan: AjaxMonitor

## Overview
Firmware ESP8266 ricevitore SIA DC-09 per Ajax Hub 2: server TCP → parse frame → ACK → state machine → 2 LED. Logica pura in `src/*.h` testata su host; `ajaxmonitor.ino` solo per I/O hardware.

## Architecture Decisions
- Header-only `src/sia_protocol.h` e `src/alarm_logic.h` senza Arduino → stessi file compilati su ESP8266 e su host (g++). Niente mock.
- CRC-16/ARC init 0x0000 (verificato sui frame reali, non da documentazione).
- ACK derivato da seq+account del frame ricevuto; risposta solo se CRC valido.
- Display state derivato: `alarmActive → ALARM`, `armed → ARMED/NIGHT`, altrimenti `DISARMED`; timeout 90 s → `COMMUNICATION_LOST` senza toccare `systemArmed/alarmActive`.
- LED calcolati come funzione pura di (displayState, nowMs) → testabile senza hardware.

## Task List

### Phase 1: Protocollo SIA
- [x] Task 1: `src/sia_protocol.h` — CRC, parse frame, parse evento, build ACK
- [x] Task 2: `test/test_all.cpp` sezione protocollo — 6 frame reali + ACK attesi + parser `Nri1/XXnnn`

### Checkpoint: Protocollo
- [ ] `make test` verde sulla sezione protocollo; ACK byte-identici agli esempi

### Phase 2: State machine + LED
- [ ] Task 3: `src/alarm_logic.h` — `applySiaCode`, `computeDisplayState`, `computeLeds`
- [ ] Task 4: test sezione stato/LED — CL/OP/NL, allarmi/restoral, RP/NULL/guasti, timeout 90 s, lampeggi con `millis()` anche con overflow

### Checkpoint: Logica completa
- [ ] `make test` tutto verde

### Phase 3: Firmware
- [ ] Task 5: `ajaxmonitor.ino` + `platformio.ini` + `Makefile` — WiFi, TCP server, loop senza `delay()`, LED fisici, log
- [ ] Task 6: verifica finale — `make test` + (se disponibile) `pio run`

### Checkpoint: Complete
- [ ] Tutti i success criteria della spec verificati; pronto per review (`/review`) e flash manuale

## Risks and Mitigations
| Risk | Impact | Mitigation |
|---|---|---|
| Framing TCP diverso (no `\n`/`\r`) | frame non riconosciuti | parser tollerante + accumulo fino a `\r` con fallback `\n` |
| CRC su set diverso di byte | ACK rifiutati dall'Hub | CRC verificato a priori sui 6 frame reali |
| Reconnect WiFi/client multipli | perdita eventi | loop riconnette WiFi, server accetta 1 client alla volta, buffer per client |
| `millis()` overflow | blink/timeout errati dopo ~49 gg | solo sottrazioni unsigned, test con overflow simulato |

## Open Questions
- Porta TCP configurata sull'Hub? (default firmware: 10000 — allineare)
- Pin LED finali e active-high/low reali?
- SSID/password: hardcoded o WiFiManager? (per ora `#define`, da non committare con valori reali)
