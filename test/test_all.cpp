// Test host (g++, nessuna dipendenza): protocollo SIA + state machine + LED.
// Esecuzione: make test
#include <cstdio>
#include <string>
#include "src/sia_protocol.h"
#include "src/alarm_logic.h"

static int failures = 0, checks = 0;
#define CHECK(cond, name) do { ++checks; if (!(cond)) { ++failures; printf("FAIL: %s (riga %d)\n", name, __LINE__); } } while (0)
#define CHECK_EQ(a, b, name) do { ++checks; if (!((a) == (b))) { ++failures; printf("FAIL: %s (riga %d)\n", name, __LINE__); } } while (0)

using std::string;

static void test_crc_e_len() {
  // CRC noti dai frame reali di PROJECT.md
  CHECK_EQ(sia::crcHex("\"ACK\"0000R0L0#000[]"), string("501D"), "crc ACK NULL");
  CHECK_EQ(sia::crcHex("\"ACK\"0003R0L0#000[#000]"), string("80B7"), "crc ACK RP");
  CHECK_EQ(sia::crcHex("\"ACK\"0004R0L0#000[#000]"), string("82F0"), "crc ACK CL");
  CHECK_EQ(sia::crcHex("\"NULL\"0000L0#000[]_17:08:25,09-24-2026"), string("3DB8"), "crc NULL");
  CHECK_EQ(sia::crcHex("\"SIA-DCS\"0003L0#000[#000|Nri0/RP0000]_17:09:24,09-24-2026"), string("5613"), "crc RP");
  CHECK_EQ(sia::crcHex("\"SIA-DCS\"0004L0#000[#000|Nri1/CL502]_17:10:09,09-24-2026"), string("3587"), "crc CL");
}

static void test_frame_reali_e_ack() {
  struct Case { const char* rx; const char* ackAtteso; const char* code; const char* seq; };
  const Case casi[] = {
    {"3DB80026\"NULL\"0000L0#000[]_17:08:25,09-24-2026",
     "\n501D0013\"ACK\"0000R0L0#000[]\r", "", "0000"},
    {"56130039\"SIA-DCS\"0003L0#000[#000|Nri0/RP0000]_17:09:24,09-24-2026",
     "\n80B70017\"ACK\"0003R0L0#000[#000]\r", "RP", "0003"},
    {"35870038\"SIA-DCS\"0004L0#000[#000|Nri1/CL502]_17:10:09,09-24-2026",
     "\n82F00017\"ACK\"0004R0L0#000[#000]\r", "CL", "0004"},
    {"8FD10038\"SIA-DCS\"0005L0#000[#000|Nri1/OP502]_17:10:15,09-24-2026",
     "\n82310017\"ACK\"0005R0L0#000[#000]\r", "OP", "0005"},
    {"78390038\"SIA-DCS\"0006L0#000[#000|Nri1/NL502]_17:10:24,09-24-2026",
     "\n83720017\"ACK\"0006R0L0#000[#000]\r", "NL", "0006"},
    {"A65D0038\"SIA-DCS\"0007L0#000[#000|Nri1/OP502]_17:10:33,09-24-2026",
     "\n83B30017\"ACK\"0007R0L0#000[#000]\r", "OP", "0007"},
  };
  for (const auto& c : casi) {
    string payload; bool crcOk = false;
    CHECK(sia::parseFrame(c.rx, payload, crcOk), "parse struttura frame reale");
    CHECK(crcOk, "crc ok frame reale");
    sia::Event ev;
    CHECK(sia::parseEvent(payload, ev), "parse evento frame reale");
    CHECK_EQ(ev.code, string(c.code), "codice evento frame reale");
    CHECK_EQ(ev.seq, string(c.seq), "seq frame reale");
    CHECK_EQ(sia::buildAckFor(payload), string(c.ackAtteso), "ACK byte-identico");
    // tolleranza framing \n..\r
    string framed = string("\n") + c.rx + "\r";
    string p2; bool ok2 = false;
    CHECK(sia::parseFrame(framed, p2, ok2) && ok2 && p2 == payload, "frame con framing tollerato");
  }
}

static void test_parser_eventi() {
  sia::Event ev;
  CHECK(sia::parseEvent("\"SIA-DCS\"0008L0#000[#000|Nri1/BA502]_00:00:00,01-01-2026", ev) && ev.code == "BA", "BA502 -> BA");
  CHECK(sia::parseEvent("\"SIA-DCS\"0008L0#000[#000|Nri12/BB7]_00:00:00,01-01-2026", ev) && ev.code == "BB", "zona/utente variabili ignorati");
  CHECK(sia::parseEvent("\"SIA-DCS\"0008L0#000[#000|Nri1/OP3]_00:00:00,01-01-2026", ev) && ev.code == "OP", "OP3 -> OP");
  string p; bool ok = true;
  CHECK(!sia::parseFrame("DEAD0026\"NULL\"0000L0#000[]_17:08:25,09-24-2026", p, ok) || !ok, "crc errato rilevato");
  CHECK(!sia::parseFrame("ZZZZ", p, ok), "frame corto rifiutato");
  CHECK(!sia::parseFrame("3DB80099\"NULL\"0000L0#000[]_17:08:25,09-24-2026", p, ok), "LEN incoerente rifiutata");
}

static void feed(alarm::Status& s, const char* code, uint32_t now) {
  alarm::noteValidFrame(s, now);
  alarm::applyCode(s, code);
}

static void test_stati() {
  using namespace alarm;
  const uint32_t T = 90000;
  Status s; s.lastCommMs = 0;
  CHECK(displayState(s, 1000, T) == State::BOOT, "boot -> BOOT in attesa del primo frame");
  CHECK((computeLeds(State::BOOT, 0, 500) == Leds{true, false}), "BOOT: verde lampeggia, rosso spento");
  CHECK((computeLeds(State::BOOT, 500, 500) == Leds{false, false}), "BOOT fase off");
  feed(s, "RP", 1500);  // primo segnale (heartbeat): esce dal BOOT senza cambiare stato
  CHECK(displayState(s, 1500, T) == State::DISARMED, "primo frame -> stato reale (DISARMED)");
  CHECK((computeLeds(State::DISARMED, 0, 500) == Leds{true, false}), "led DISARMED");

  feed(s, "CL", 2000);
  CHECK(s.systemArmed && !s.alarmActive, "CL arma");
  CHECK(displayState(s, 2000, T) == State::ARMED, "display ARMED");
  CHECK((computeLeds(State::ARMED, 0, 500) == Leds{false, true}), "ARMED fase on");
  CHECK((computeLeds(State::ARMED, 500, 500) == Leds{false, false}), "ARMED fase off");

  feed(s, "NL", 3000);
  CHECK(displayState(s, 3000, T) == State::ARMED_NIGHT, "NL distinto internamente");
  CHECK_EQ(computeLeds(State::ARMED_NIGHT, 100, 500).redOn, computeLeds(State::ARMED, 100, 500).redOn, "NIGHT come ARMED sui LED");

  feed(s, "BA", 4000);
  CHECK(displayState(s, 4000, T) == State::ALARM, "BA -> ALARM rosso fisso");
  CHECK((computeLeds(State::ALARM, 0, 500) == Leds{false, true}), "led ALARM");

  feed(s, "BB", 5000);
  CHECK(!s.alarmActive && s.systemArmed, "BB azzera allarme ma resta armato");
  CHECK(displayState(s, 5000, T) == State::ARMED_NIGHT, "dopo BB -> rosso lampeggiante, NON verde");

  for (const char* a : {"FA", "PA", "TA", "UA"}) {
    feed(s, a, 6000);
    CHECK(displayState(s, 6000, T) == State::ALARM, "allarme attivo");
    feed(s, "RP", 6100);
    CHECK(displayState(s, 6100, T) == State::ALARM, "RP non cancella allarme");
  }
  feed(s, "FJ", 6200); CHECK(!s.alarmActive, "FJ ripristina");
  feed(s, "PA", 6300); feed(s, "PR", 6400); CHECK(!s.alarmActive && s.systemArmed, "PR ripristina senza disarmare");
  feed(s, "TA", 6500); feed(s, "TR", 6600); CHECK(!s.alarmActive, "TR ripristina");
  feed(s, "UA", 6700); feed(s, "UR", 6800); CHECK(!s.alarmActive, "UR ripristina");

  feed(s, "OP", 7000);
  CHECK(!s.systemArmed && !s.alarmActive, "OP disinserisce e chiude allarme");
  CHECK(displayState(s, 7000, T) == State::DISARMED, "dopo OP -> verde fisso");

  feed(s, "BA", 8000); feed(s, "OP", 8100);
  CHECK(displayState(s, 8100, T) == State::DISARMED, "OP dopo BA chiude allarme");

  feed(s, "RP", 9000);
  CHECK(displayState(s, 9000, T) == State::DISARMED, "RP non cambia stato");
  bool armed = s.systemArmed, al = s.alarmActive;
  feed(s, "AT", 9100); feed(s, "AR", 9200); feed(s, "YX", 9300); feed(s, "YZ", 9400);
  CHECK(s.systemArmed == armed && s.alarmActive == al, "guasti non cambiano stato");
  feed(s, "", 9500);
  CHECK(displayState(s, 9500, T) == State::DISARMED, "NULL solo timestamp");
}

static void test_comm_lost() {
  using namespace alarm;
  const uint32_t T = 90000;
  Status s; s.lastCommMs = 0;
  feed(s, "CL", 1000);
  CHECK(displayState(s, 1000 + T, T) == State::ARMED, "al limite ancora ARMED");
  CHECK(displayState(s, 1000 + T + 1, T) == State::COMMUNICATION_LOST, "oltre 90s -> COMMUNICATION_LOST");
  Leds a = computeLeds(State::COMMUNICATION_LOST, 0, 500);
  Leds b = computeLeds(State::COMMUNICATION_LOST, 500, 500);
  CHECK(a.greenOn && !a.redOn, "comm-lost: fase verde on / rosso off");
  CHECK(!b.greenOn && b.redOn, "comm-lost: fase verde off / rosso on (alternati)");
  CHECK(s.systemArmed, "comm-lost non cancella stato reale");
  feed(s, "RP", 1000 + T + 5000);
  CHECK(displayState(s, 1000 + T + 5000, T) == State::ARMED, "ripristino -> stato reale precedente");
  // overflow millis(): lastComm vicino a UINT32_MAX
  Status s2; s2.systemArmed = true; s2.gotFirstFrame = true; s2.lastCommMs = 0xFFFFFF00u;
  CHECK(displayState(s2, 0x00000100u, T) == State::ARMED, "overflow gestito (512ms < 90s)");
  CHECK(displayState(s2, 0xFFFFFF00u + T + 1, T) == State::COMMUNICATION_LOST, "timeout dopo overflow");
  // mai ricevuto nulla: BOOT fino al timeout, poi COMMUNICATION_LOST
  Status nb; nb.lastCommMs = 0;
  CHECK(displayState(nb, T, T) == State::BOOT, "senza frame, al limite ancora BOOT");
  CHECK(displayState(nb, T + 1, T) == State::COMMUNICATION_LOST, "timeout senza frame -> COMM_LOST");
}

static void test_riavvio_e_ripristino() {
  using namespace alarm;
  const uint32_t T = 90000, R = 180000;
  Status s;
  feed(s, "CL", 1000);
  CHECK(!shouldRestart(s, 1000 + T + 1, T, R), "appena in errore: nessun riavvio");
  CHECK(!shouldRestart(s, 1000 + T + R, T, R), "errore da 3 min esatti: ancora nessun riavvio");
  CHECK(shouldRestart(s, 1000 + T + R + 1, T, R), "errore da oltre 3 min -> riavvio");
  feed(s, "RP", 1000 + T + R);
  CHECK(!shouldRestart(s, 1000 + T + R + 1, T, R), "frame valido annulla il riavvio");
  Status o; o.lastCommMs = 0xFFFFFF00u;
  CHECK(!shouldRestart(o, 0x100u, T, R), "riavvio: overflow millis() gestito");
  CHECK(shouldRestart(o, 0xFFFFFF00u + T + R + 1, T, R), "riavvio dopo overflow");

  // Lo stato reale sopravvive al riavvio per tutte le combinazioni.
  for (int i = 0; i < 8; ++i) {
    Status a; a.systemArmed = i & 1; a.alarmActive = i & 2; a.nightMode = i & 4;
    a.gotFirstFrame = true;
    Status b;
    CHECK(unpackStatus(packStatus(a), b), "stato salvato riconosciuto");
    CHECK(b.systemArmed == a.systemArmed && b.alarmActive == a.alarmActive && b.nightMode == a.nightMode,
          "stato ripristinato identico");
    CHECK(!b.gotFirstFrame, "dopo il riavvio si riparte da BOOT");
  }
  Status n;
  for (uint32_t w : {0u, 0xFFFFFFFFu, 0xDEADBEEFu, packStatus(s) ^ 0x8u, packStatus(s) ^ 0x100u})
    CHECK(!unpackStatus(w, n) && !n.systemArmed && !n.alarmActive, "RTC non valida ignorata");
  Status r;
  CHECK(unpackStatus(packStatus(s), r), "ripristino armato");
  feed(r, "", 500);
  CHECK(displayState(r, 500, T) == State::ARMED, "armato prima del riavvio -> ARMED al primo heartbeat, non verde");
}

int main() {
  test_crc_e_len();
  test_frame_reali_e_ack();
  test_parser_eventi();
  test_stati();
  test_comm_lost();
  test_riavvio_e_ripristino();
  printf(checks && !failures ? "OK: %d checks passati\n" : "KO: %d failures su %d checks\n", failures ? failures : checks, checks);
  return failures ? 1 : 0;
}
