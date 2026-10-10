# Spec: AjaxMonitor — ricevitore SIA DC-09 su ESP8266

## Objective
Firmware ESP8266 che funge da mini-centrale di ricezione SIA DC-09 per un Ajax Hub 2 (4G) Jeweller sulla stessa LAN (cifratura SIA disabilitata).
Riceve gli eventi via TCP, risponde con ACK corretti (CRC-16/ARC init 0x0000, verificato sui frame reali), mantiene lo stato dell'antifurto e lo mostra con 2 LED.

Tabella LED (da PROJECT.md):
- Disinserito → verde fisso, rosso spento
- Inserito totale/notte → verde spento, rosso lampeggiante (500 ms, `millis()`, no `delay()`)
- Allarme attivo → verde spento, rosso fisso
- Comunicazione persa (90 s senza frame validi) → verde e rosso lampeggianti alternati
- Boot (nessun frame ancora ricevuto) → verde lampeggiante, rosso spento; si esce al primo frame SIA valido (qualunque, anche NULL/RP) oppure per timeout → comunicazione persa

Success criteria (testabili su host con g++):
- CRC dei 6 frame reali di PROJECT.md verificato (es. `"ACK"0000R0L0#000[]` → 0x501D).
- ACK generato byte-identico agli esempi (`82F00017"ACK"0004R0L0#000[#000]`, ecc.).
- Parser estrae `CL/OP/NL/BA/BB/...` da `Nri1/CL502` ignorando il numero zona/utente.
- `BB` azzera `alarmActive` ma NON disinserisce (`systemArmed` resta true → rosso lampeggiante).
- `OP` disinserisce E azzera l'allarme; `RP`/`NULL`/guasti toccano solo il timestamp.
- Dopo 90 s senza frame → `COMMUNICATION_LOST`; al primo frame valido → ritorno allo stato reale.
- Lampeggio senza `delay()`, solo `millis()` (con gestione overflow via sottrazione unsigned).

## Tech Stack
- Firmware: Arduino C++ per ESP8266 (ESP8266WiFi), compatibile Arduino IDE (.ino) + PlatformIO.
- Logica pura (protocollo + state machine) in header-only `src/*.h` senza dipendenze Arduino → testabile su host.
- Test host: g++ (C++17), harness minimale senza dipendenze esterne.

## Commands
- Test logica: `make test` (compila `test/test_all.cpp` con g++ e lo esegue)
- Build firmware ESP8266: `pio run` (richiede PlatformIO + core ESP8266)
- Check rapido protocollo: `python3 tools/check_crc.py` (opzionale, solo debug)

## Project Structure
```
src/ajaxmonitor.ino      → setup()/loop(), WiFi, TCP server, LED fisici, log seriale
src/config.h             → credenziali WiFi locali (ignorato da git, vedi config.h.sample)
src/config.h.sample      → template versionato per config.h
src/sia_protocol.h   → CRC-16/ARC, parse frame, parse evento, build ACK (no Arduino)
src/alarm_logic.h    → enum AlarmState, AlarmStatus, applySiaCode, computeLeds (no Arduino)
platformio.ini       → build ESP8266 (Arduino framework)
Makefile             → target `test`
test/test_all.cpp    → test host (frame reali PROJECT.md + state machine + LED)
tasks/spec.md        → questo file
tasks/plan.md        → piano implementativo
tasks/todo.md        → task checklist
```

## Code Style
- `#define` di configurazione in testa a `ajaxmonitor.ino` (pin, active-low, intervalli, WiFi, porta).
- Astrazione LED: `setGreenLed(bool)/setRedLed(bool)` con flag `*_ACTIVE_LOW`; il resto del codice non conosce la logica elettrica.
- Stato separato: `systemArmed` + `alarmActive` (+ `nightMode`); `COMMUNICATION_LOST` solo display, mai cancella lo stato reale.
- Funzioni piccole, niente `delay()` nel loop; buffer TCP accumulato fino a `\r`.
```cpp
#define GREEN_LED_PIN D5
#define GREEN_LED_ACTIVE_LOW false
void setGreenLed(bool on) {
  digitalWrite(GREEN_LED_PIN, on ^ GREEN_LED_ACTIVE_LOW ? HIGH : LOW);
}
```

## Testing Strategy
- Framework: nessun framework esterno; `test/test_all.cpp` con macro CHECK, eseguito da `make test`.
- Livelli: solo unit test su logica pura (protocollo + state machine + LED). Niente E2E hardware.
- Copertura: tutti i codici PROJECT.md (CL/OP/NL/BA/BB/FA/FJ/PA/PR/TA/TR/UA/UR/RP/AT/AR/YX/YZ/NULL), i 6 frame reali con CRC+ACK, timeout/comms-loss, lampeggi.
- Convenzione: ogni comportamento PROJECT.md ha almeno un CHECK dedicato e nominato.

## Boundaries
- Always: rispondere ACK solo a frame con CRC valido; aggiornare `lastCommunicationMillis` su OGNI frame valido (NULL/RP compresi); non usare `delay()`.
- Ask first: cambio porta TCP default, aggiunta dipendenze (es. WiFiManager), OTA, MQTT/Home Assistant.
- Never: committare `config.h` o password reali (il file e` in `.gitignore`, usare `config.h.sample` come template); modificare la semantica LED di PROJECT.md; trattare `BB` come `OP`; far uscire `COMMUNICATION_LOST` cancellando lo stato reale.

## ASSUNZIONI (da PROJECT.md troncato a riga 390 + parti implicite)
1. Framing TCP: `\n` + CRC(4hex) + LEN(4hex) + payload + `\r` (standard SIA DC-09); il parser tollera anche frame senza `\n`/`\r`.
2. CRC = CRC-16/ARC (poly 0xA001, init 0x0000) calcolato sul payload — verificato su tutti e 6 i frame reali.
3. ACK: `"ACK"<seq>R0L0#<acct>[#<acct>]` se l'incoming contiene `[#`, altrimenti `[]`; poi CRC+LEN+framing.
4. `OP` azzera anche `alarmActive` (disinserimento chiude l'allarme); `CL`/`NL` non toccano `alarmActive`; restorals non toccano `systemArmed`.
5. Guasti `AT/AR/YX/YZ` (+ altri `X*`/`Y*`): solo log, nessun cambio stato/display.
6. Fallback generici: secondo carattere `A` → allarme; secondo carattere `R` (dopo i casi precedenti) → restoral. `ARMED` e `NIGHT` distinti internamente (`ARMED_NIGHT`), stesso LED.
7. Pin default `D5`/`D6`, porta TCP default `10000` (in `config.h`), rete in DHCP di default (`USE_DHCP 1`) oppure IP statico (`STATIC_IP/NETMASK/GATEWAY/DNS`); WiFi/credenziali da `config.h` (non versionato, vedi `config.h.sample`).
→ Correggimi ora o procedo con queste.
