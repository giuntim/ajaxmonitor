# Implementation Plan: AjaxMonitor

## Overview
Firmware ESP8266 ricevitore SIA DC-09 per Ajax Hub 2: server TCP → parse frame → ACK → state machine → 2 LED. Logica pura in `src/*.h` testata su host; `ajaxmonitor.ino` solo per I/O hardware.

## Architecture Decisions
- Header-only `src/sia_protocol.h` e `src/alarm_logic.h` senza Arduino → stessi file compilati su ESP8266 e su host (g++). Niente mock.
- CRC-16/ARC init 0x0000 (verificato sui frame reali, non da documentazione).
- ACK derivato da seq+account del frame ricevuto; risposta solo se CRC valido ed evento parsabile.
- Display state derivato: `alarmActive → ALARM`, `armed → ARMED/NIGHT`, altrimenti `DISARMED`; nessun frame ancora ricevuto → `BOOT`; timeout 90 s → `COMMUNICATION_LOST`; entrambi senza toccare `systemArmed/alarmActive`.
- LED calcolati come funzione pura di (displayState, nowMs) → testabile senza hardware.

## Task List

### Phase 1: Protocollo SIA
- [x] Task 1: `src/sia_protocol.h` — CRC, parse frame, parse evento, build ACK
- [x] Task 2: `test/test_all.cpp` sezione protocollo — 6 frame reali + ACK attesi + parser `Nri1/XXnnn`

### Checkpoint: Protocollo
- [x] `make test` verde sulla sezione protocollo; ACK byte-identici agli esempi

### Phase 2: State machine + LED
- [x] Task 3: `src/alarm_logic.h` — `noteValidFrame`, `applyCode`, `displayState`, `computeLeds`
- [x] Task 4: test sezione stato/LED — CL/OP/NL, allarmi/restoral, RP/NULL/guasti, timeout 90 s, lampeggi con `millis()` anche con overflow

### Checkpoint: Logica completa
- [x] `make test` tutto verde

### Phase 3: Firmware
- [x] Task 5: `ajaxmonitor.ino` + `platformio.ini` + `Makefile` — WiFi, TCP server, loop senza `delay()` (tranne brevi pause nell'attesa del WiFi), LED fisici, log
- [x] Task 7: recupero dopo caduta WiFi — riconnessione ogni 30 s, nuovo client TCP sostituisce il vecchio, riavvio dopo 3 min in errore con stato conservato
- [ ] Task 6: verifica finale — `make test` + (se disponibile) `pio run`

### Checkpoint: Complete
- [ ] Tutti i success criteria della spec verificati; pronto per review (`/review`) e flash manuale

## Risks and Mitigations
| Risk | Impact | Mitigation |
|---|---|---|
| Framing TCP diverso (no `\n`/`\r`) | frame non riconosciuti | parser tollerante + accumulo fino a `\r` con fallback `\n` |
| CRC su set diverso di byte | ACK rifiutati dall'Hub | CRC verificato a priori sui 6 frame reali |
| Reconnect WiFi/client multipli | perdita eventi | loop riconnette WiFi, 1 client alla volta (il nuovo sostituisce il vecchio), buffer svuotato a ogni nuovo client, riavvio dopo 3 min in errore |
| `millis()` overflow | blink/timeout errati dopo ~49 gg | solo sottrazioni unsigned, test con overflow simulato |

## Resolved Questions
- Porta TCP: `LISTEN_PORT` in `config.h`, default `8125`; deve coincidere con quella impostata sull'Hub.
- Pin LED: verde `D5`, rosso `D6`, active-high (configurabili in testa a `ajaxmonitor.ino`, vedi `WIRING.md`).
- SSID/password: `#define` in `config.h`, ignorato da git; niente WiFiManager.
