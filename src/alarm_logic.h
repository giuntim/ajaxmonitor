// State machine antifurto + decisione LED. Header-only, senza Arduino (tempi in uint32_t,
// compatibili con millis() su ESP8266 e con overflow gestito per sottrazione unsigned).
#pragma once

#include <cstdint>
#include <string>

namespace alarm {

enum class State { BOOT, DISARMED, ARMED, ARMED_NIGHT, ALARM, COMMUNICATION_LOST };

struct Status {
  bool systemArmed = false;
  bool alarmActive = false;
  bool nightMode = false;
  bool gotFirstFrame = false;  // true dal primo frame SIA valido (anche NULL/RP)
  uint32_t lastCommMs = 0;  // aggiornata su OGNI frame SIA valido (NULL/RP inclusi)
};

struct Leds {
  bool greenOn = false;
  bool redOn = false;
  bool operator==(const Leds& o) const { return greenOn == o.greenOn && redOn == o.redOn; }
};

// --- Classificazione codici SIA (2 lettere) ---
inline bool isDisarm(const std::string& c) { return c == "OP"; }
inline bool isArm(const std::string& c) { return c == "CL"; }
inline bool isNight(const std::string& c) { return c == "NL"; }
inline bool isHeartbeat(const std::string& c) { return c.empty() || c == "RP"; }

// Guasti: solo log, nessun effetto su stato/display (PROJECT.md). Solo codici noti:
// futuri indicatori andranno aggiunti qui.
inline bool isTrouble(const std::string& c) {
  return c == "AT" || c == "AR" || c == "YX" || c == "YZ";
}

// Allarmi noti + fallback "chiaramente Alarm": seconda lettera 'A' (BA,FA,PA,TA,UA,...).
// Il fallback e` volutamente solo in direzione fail-visible (mostra allarme).
inline bool isAlarm(const std::string& c) {
  if (c.size() != 2) return false;
  if (c == "BA" || c == "FA" || c == "PA" || c == "TA" || c == "UA" || c == "EA" ||
      c == "HA" || c == "LA" || c == "MA" || c == "QA" || c == "SA" || c == "WA" ||
      c == "ZA" || c == "CA" || c == "GA" || c == "JA" || c == "KA")
    return true;
  return c[1] == 'A' && c != "AA";
}

// Ripristini: SOLO codici noti (niente fallback generico: un falso ripristino
// nasconderebbe un allarme reale). BB non disinserisce: tocca solo alarmActive.
inline bool isRestoral(const std::string& c) {
  return c == "BB" || c == "FJ" || c == "PR" || c == "TR" || c == "UR" || c == "BR" ||
         c == "FR" || c == "HR";
}

// Da chiamare alla ricezione di qualunque frame SIA valido (CRC ok), compresi
// NULL/RP/guasti: la comm-loss dipende dai frame, non solo da CL/OP.
// Il primo frame fa anche uscire dallo stato BOOT.
inline void noteValidFrame(Status& s, uint32_t nowMs) {
  s.lastCommMs = nowMs;
  s.gotFirstFrame = true;
}

// Applica un codice evento ("" = NULL). Non tocca lastCommMs: usare noteValidFrame.
inline void applyCode(Status& s, const std::string& code) {
  if (isArm(code)) {
    s.systemArmed = true;
    s.nightMode = false;
  } else if (isNight(code)) {
    s.systemArmed = true;
    s.nightMode = true;
  } else if (isDisarm(code)) {
    s.systemArmed = false;
    s.nightMode = false;
    s.alarmActive = false;  // disinserire chiude l'allarme attivo
  } else if (isHeartbeat(code) || isTrouble(code)) {
    // nessun cambio di stato (timestamp gia` aggiornato da noteValidFrame)
  } else if (isAlarm(code)) {
    s.alarmActive = true;
  } else if (isRestoral(code)) {
    s.alarmActive = false;  // resta armato se lo era: NON diventa DISARMED
  }
  // codici sconosciuti: nessun cambio (fail-safe, solo timestamp)
}

// Stato di visualizzazione. COMMUNICATION_LOST e BOOT sono derivati e non
// cancellano lo stato reale. BOOT = nessun frame ancora ricevuto (dopo il boot
// o un reset), mostrato finche' non arriva il primo frame valido o scade il timeout.
inline State displayState(const Status& s, uint32_t nowMs, uint32_t timeoutMs) {
  if ((uint32_t)(nowMs - s.lastCommMs) > timeoutMs) return State::COMMUNICATION_LOST;
  if (!s.gotFirstFrame) return State::BOOT;
  if (s.alarmActive) return State::ALARM;
  if (s.systemArmed) return s.nightMode ? State::ARMED_NIGHT : State::ARMED;
  return State::DISARMED;
}

// true se la comunicazione e` persa da oltre restartDelayMs (cioe` dopo il timeout):
// ultima risorsa per ripartire con una nuova ricerca del WiFi.
inline bool shouldRestart(const Status& s, uint32_t nowMs, uint32_t timeoutMs, uint32_t restartDelayMs) {
  return (uint32_t)(nowMs - s.lastCommMs) > timeoutMs + restartDelayMs;
}

// Stato reale in una parola da 32 bit, per conservarlo nella RTC durante il riavvio:
// firma (24 bit) + flag negati (4 bit) + flag (4 bit).
const uint32_t SAVED_MAGIC = 0x41A5C3;

inline uint32_t packStatus(const Status& s) {
  uint32_t flags = (s.systemArmed ? 1u : 0u) | (s.alarmActive ? 2u : 0u) | (s.nightMode ? 4u : 0u);
  return (SAVED_MAGIC << 8) | ((~flags & 0xFu) << 4) | flags;
}

// Ritorna false (senza toccare s) se la parola non e` uno stato salvato valido.
// gotFirstFrame non viene ripristinato: si riparte da BOOT fino al primo frame.
inline bool unpackStatus(uint32_t word, Status& s) {
  uint32_t flags = word & 0xFu;
  if ((word >> 8) != SAVED_MAGIC || flags > 7u || ((word >> 4) & 0xFu) != (~flags & 0xFu)) return false;
  s.systemArmed = (flags & 1u) != 0;
  s.alarmActive = (flags & 2u) != 0;
  s.nightMode = (flags & 4u) != 0;
  return true;
}

// LED come funzione pura di (stato, nowMs): niente delay(), solo millis().
// Lampeggi con fase on/off 50%; in COMMUNICATION_LOST i due LED lampeggiano
// alternati (uno acceso, l'altro spento) con la stessa frequenza.
inline Leds computeLeds(State d, uint32_t nowMs, uint32_t blinkIntervalMs) {
  bool phase = (nowMs / blinkIntervalMs) % 2 == 0;
  switch (d) {
    case State::BOOT: return {phase, false};  // verde lampeggiante, rosso spento
    case State::DISARMED: return {true, false};
    case State::ALARM: return {false, true};
    case State::ARMED:
    case State::ARMED_NIGHT: return {false, phase};
    case State::COMMUNICATION_LOST: return {phase, !phase};
  }
  return {false, false};
}

}  // namespace alarm
