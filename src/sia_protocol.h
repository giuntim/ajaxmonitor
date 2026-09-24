// SIA DC-09 (Ajax Hub) — parsing frame, CRC e costruzione ACK.
// Header-only, senza dipendenze Arduino: compilabile sia su ESP8266 sia su host (g++).
// Verificato sui frame reali in PROJECT.md:
//   CRC = CRC-16/ARC, poly 0xA001, init 0x0000, calcolato sul payload (dopo il campo LEN).
//   Framing su TCP: '\n' + CRC(4 hex maiusc) + LEN(4 hex maiusc) + payload + '\r'.
#pragma once

#include <cstdint>
#include <cstddef>
#include <cctype>
#include <cstdio>
#include <string>

namespace sia {

// CRC-16/ARC (reflected, poly 0xA001), init 0x0000.
inline uint16_t crc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0x0000;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b)
      crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
  }
  return crc;
}

inline uint16_t crc16(const std::string& s) {
  return crc16(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

inline char hexChar(unsigned v) { return (char)(v < 10 ? '0' + v : 'A' + (v - 10)); }

// "501D" per "\"ACK\"0000R0L0#000[]"
inline std::string crcHex(const std::string& payload) {
  uint16_t c = crc16(payload);
  std::string out(4, '0');
  out[0] = hexChar((c >> 12) & 0xF);
  out[1] = hexChar((c >> 8) & 0xF);
  out[2] = hexChar((c >> 4) & 0xF);
  out[3] = hexChar(c & 0xF);
  return out;
}

inline bool isHex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

inline unsigned hexVal(const std::string& s) {
  unsigned v = 0;
  for (char c : s) {
    v <<= 4;
    if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
    else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
    else v |= (unsigned)(c - 'a' + 10);
  }
  return v;
}

inline std::string upper(std::string s) {
  for (char& c : s) c = (char)toupper((unsigned char)c);
  return s;
}

// Toglie framing/whitespace: salta \n, spazi iniziali; toglie \r, \n finali.
inline std::string trimFrame(const std::string& raw) {
  size_t a = 0;
  while (a < raw.size() && (raw[a] == '\n' || raw[a] == '\r' || raw[a] == ' ' || raw[a] == '\t')) ++a;
  size_t b = raw.size();
  while (b > a && (raw[b - 1] == '\n' || raw[b - 1] == '\r' || raw[b - 1] == ' ' || raw[b - 1] == '\t')) --b;
  return raw.substr(a, b - a);
}

// Parsa un frame SIA. Ritorna true se la struttura e` valida (CRC 4hex + LEN 4hex +
// payload di lunghezza coerente). crcOk dice se il CRC coincide (confronto
// case-insensitive). Se false nella struttura, payloadOut resta vuoto.
inline bool parseFrame(const std::string& raw, std::string& payloadOut, bool& crcOkOut) {
  payloadOut.clear();
  crcOkOut = false;
  std::string t = trimFrame(raw);
  if (t.size() < 8) return false;
  std::string crcField = t.substr(0, 4), lenField = t.substr(4, 4);
  for (char c : crcField) if (!isHex(c)) return false;
  for (char c : lenField) if (!isHex(c)) return false;
  std::string payload = t.substr(8);
  if (payload.size() != hexVal(lenField)) return false;  // LEN conta i byte del payload
  payloadOut = payload;
  crcOkOut = (upper(crcField) == crcHex(payload));
  return true;
}

// Evento estratto dal payload: seq (4 cifre), account, codice (2 lettere, "" per NULL).
struct Event {
  std::string seq;      // es. "0004"
  std::string account;  // es. "000"
  std::string code;     // es. "CL", "RP", "" per NULL/sconosciuto
  bool hasAccountBlock = false;  // payload contiene "[#"
  bool valid = false;            // seq trovata
};

inline bool parseEvent(const std::string& payload, Event& ev) {
  ev = Event{};
  size_t p = payload.find("\"SIA-DCS\"");
  if (p != std::string::npos && p + 9 + 4 <= payload.size()) {
    ev.seq = payload.substr(p + 9, 4);
  } else if ((p = payload.find("\"NULL\"")) != std::string::npos && p + 6 + 4 <= payload.size()) {
    ev.seq = payload.substr(p + 6, 4);
  } else {
    return false;
  }
  for (char c : ev.seq) if (c < '0' || c > '9') return false;

  size_t h = payload.find('#');
  if (h != std::string::npos) {
    for (size_t i = h + 1; i < payload.size() && ev.account.size() < 6; ++i) {
      char c = payload[i];
      if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
        ev.account += c;
      else break;
    }
  }
  ev.hasAccountBlock = (payload.find("[#") != std::string::npos);

  // Codice evento: due lettere dopo '/' che segue '|' (es. Nri1/CL502 -> CL).
  // Ignora volutamente il numero zona/utente dopo il codice.
  size_t bar = payload.find('|');
  size_t slash = (bar == std::string::npos) ? std::string::npos : payload.find('/', bar);
  if (slash != std::string::npos && slash + 2 < payload.size()) {
    char a = payload[slash + 1], b = payload[slash + 2];
    if (isupper((unsigned char)a) && isupper((unsigned char)b)) {
      ev.code += a;
      ev.code += b;
    }
  }
  ev.valid = true;
  return true;
}

// Payload ACK: "ACK"<seq>R0L0#<acct>[#<acct>] oppure [...] con [] se senza blocco account.
inline std::string buildAckPayload(const std::string& seq, const std::string& account, bool hasAccountBlock) {
  std::string acct = account.empty() ? std::string("000") : account;
  std::string p = "\"ACK\"" + seq + "R0L0#" + acct;
  p += hasAccountBlock ? "[#" + acct + "]" : "[]";
  return p;
}

// Frame completo pronto per TCP: \n + CRC + LEN + payload + \r (LEN 4 hex maiusc).
inline std::string buildFrame(const std::string& payload) {
  char len[5];
  snprintf(len, sizeof(len), "%04X", (unsigned)payload.size());
  return std::string("\n") + crcHex(payload) + len + payload + "\r";
}

// Convenienza: dal payload ricevuto all'ACK completo da inviare. Ritorna "" se non parsabile.
inline std::string buildAckFor(const std::string& payload) {
  Event ev;
  if (!parseEvent(payload, ev)) return "";
  return buildFrame(buildAckPayload(ev.seq, ev.account, ev.hasAccountBlock));
}

}  // namespace sia
