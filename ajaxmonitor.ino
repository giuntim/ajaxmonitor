// AjaxMonitor — ricevitore SIA DC-09 per Ajax Hub 2 su ESP8266.
// L'Hub invia gli eventi a IP:porta locali (cifratura SIA disabilitata, stessa LAN).
// Questo firmware: server TCP -> parse frame SIA -> ACK -> stato -> 2 LED.
//
// Cablaggio: LED verde su GREEN_LED_PIN, LED rosso su RED_LED_PIN (con resistenza).
// Logica active-high/low configurabile sotto; il resto del codice usa solo
// setGreenLed()/setRedLed() e non conosce la logica elettrica.

#include <ESP8266WiFi.h>
#include "src/sia_protocol.h"
#include "src/alarm_logic.h"

// ---------- Configurazione ----------
// WiFi, porta TCP e indirizzo IP in config.h (non versionato, vedi config.h.sample).
#include "config.h"
#ifndef WIFI_SSID
#error "config.h mancante: copia config.h.sample in config.h e impostalo"
#endif
#ifndef USE_DHCP
#error "config.h obsoleto: ricopialo da config.h.sample (manca USE_DHCP)"
#endif
#if !USE_DHCP
#ifndef STATIC_IP
#error "USE_DHCP=0 ma STATIC_* non definiti: aggiorna config.h da config.h.sample"
#endif
#endif

#define GREEN_LED_PIN D5
#define RED_LED_PIN D6
#define GREEN_LED_ACTIVE_LOW false
#define RED_LED_ACTIVE_LOW false

#define ARM_BLINK_INTERVAL 500       // ms, lampeggio rosso ad antifurto inserito
#define COMM_BLINK_INTERVAL 500      // ms, entrambi i LED in COMMUNICATION_LOST (sincronizzati)
#define COMMUNICATION_TIMEOUT 90000  // ms senza frame validi -> comunicazione persa
#define RESTART_DELAY 180000         // ms in comunicazione persa -> riavvio della scheda
#define WIFI_RETRY_INTERVAL 30000    // ms tra due tentativi di riconnessione WiFi
#define RTC_STATUS_OFFSET 32         // parola RTC per lo stato (le prime 32 sono usate dall'OTA)
// ------------------------------------

WiFiServer siaServer(LISTEN_PORT);
WiFiClient siaClient;
std::string rxBuffer;

alarm::Status alarmStatus;

void setGreenLed(bool on) {
  digitalWrite(GREEN_LED_PIN, (on ^ GREEN_LED_ACTIVE_LOW) ? HIGH : LOW);
}

void setRedLed(bool on) {
  digitalWrite(RED_LED_PIN, (on ^ RED_LED_ACTIVE_LOW) ? HIGH : LOW);
}

const char* stateName(alarm::State s) {
  switch (s) {
    case alarm::State::BOOT: return "BOOT";
    case alarm::State::DISARMED: return "DISARMED";
    case alarm::State::ARMED: return "ARMED";
    case alarm::State::ARMED_NIGHT: return "NIGHT";
    case alarm::State::ALARM: return "ALARM";
    case alarm::State::COMMUNICATION_LOST: return "COMM_LOST";
  }
  return "?";
}

void updateLeds() {
  alarm::State d = alarm::displayState(alarmStatus, (uint32_t)millis(), COMMUNICATION_TIMEOUT);
  uint32_t interval = (d == alarm::State::COMMUNICATION_LOST) ? COMM_BLINK_INTERVAL : ARM_BLINK_INTERVAL;
  alarm::Leds out = alarm::computeLeds(d, (uint32_t)millis(), interval);
  setGreenLed(out.greenOn);
  setRedLed(out.redOn);
}

// Riavvia la scheda se la comunicazione e` persa da troppo tempo. Lo stato reale
// passa per la RTC: senza, un impianto inserito risulterebbe disinserito (verde).
void restartIfStuck() {
  if (!alarm::shouldRestart(alarmStatus, (uint32_t)millis(), COMMUNICATION_TIMEOUT, RESTART_DELAY)) return;
  Serial.println("[SYS] comunicazione persa da troppo tempo, riavvio");
  uint32_t saved = alarm::packStatus(alarmStatus);
  ESP.rtcUserMemoryWrite(RTC_STATUS_OFFSET, &saved, sizeof(saved));
  Serial.flush();
  ESP.restart();
}

// Recupera lo stato salvato da restartIfStuck() e lo cancella: vale per un solo riavvio.
void restoreStatus() {
  uint32_t saved = 0;
  if (!ESP.rtcUserMemoryRead(RTC_STATUS_OFFSET, &saved, sizeof(saved))) return;
  if (!alarm::unpackStatus(saved, alarmStatus)) return;
  Serial.printf("[SYS] stato ripristinato: armed=%d alarm=%d\n", alarmStatus.systemArmed, alarmStatus.alarmActive);
  saved = 0;
  ESP.rtcUserMemoryWrite(RTC_STATUS_OFFSET, &saved, sizeof(saved));
}

#if !USE_DHCP
// Applica l'IP statico da config.h (prima di WiFi.begin).
// Se un indirizzo non e` valido si resta in DHCP (fail-safe).
void applyStaticIp() {
  IPAddress ip, gateway, netmask, dns;
  bool ok = ip.fromString(STATIC_IP) && gateway.fromString(STATIC_GATEWAY) &&
            netmask.fromString(STATIC_NETMASK) && dns.fromString(STATIC_DNS);
  if (!ok) {
    Serial.println("[WiFi] IP statico non valido in config.h, uso DHCP");
    return;
  }
  if (!WiFi.config(ip, gateway, netmask, dns)) {
    Serial.println("[WiFi] WiFi.config fallito, uso DHCP");
  } else {
    Serial.printf("[WiFi] IP statico %s gw %s\n", STATIC_IP, STATIC_GATEWAY);
  }
}
#endif

// Gestisce un frame completo (senza \n/\r). Risponde ACK solo se CRC valido.
void handleFrame(const std::string& frame) {
  std::string payload;
  bool crcOk = false;
  if (!sia::parseFrame(frame, payload, crcOk)) {
    Serial.println("[SIA] frame malformato, ignorato");
    return;
  }
  if (!crcOk) {
    Serial.println("[SIA] CRC errato, nessun ACK (il mittente ritrasmettera`)");
    return;
  }
  sia::Event ev;
  if (!sia::parseEvent(payload, ev)) {
    Serial.println("[SIA] evento non parsabile, nessun ACK");
    return;
  }

  // Qualunque frame valido = comunicazione attiva (NULL/RP/guasti inclusi).
  alarm::noteValidFrame(alarmStatus, (uint32_t)millis());
  alarm::applyCode(alarmStatus, ev.code);

  std::string ack = sia::buildAckFor(payload);
  if (siaClient.connected() && ack.length() > 0) {
    siaClient.print(ack.c_str());  // include gia` \n...\r
  }

  Serial.printf("[SIA] seq=%s acct=%s code=%s armed=%d alarm=%d display=%s\n",
                ev.seq.c_str(), ev.account.c_str(), ev.code.c_str(),
                alarmStatus.systemArmed, alarmStatus.alarmActive,
                stateName(alarm::displayState(alarmStatus, (uint32_t)millis(), COMMUNICATION_TIMEOUT)));
}

void setup() {
  Serial.begin(115200);
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  setGreenLed(false);
  setRedLed(false);

  restoreStatus();
  alarmStatus.lastCommMs = (uint32_t)millis();  // boot: BOOT (verde lampeggiante) fino al primo frame

  WiFi.mode(WIFI_STA);
#if !USE_DHCP
  applyStaticIp();
#endif
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("[WiFi] connessione a %s...\n", WIFI_SSID);
  while (WiFi.status() != WL_CONNECTED) {
    updateLeds();
    restartIfStuck();
    delay(50);
  }
  Serial.printf("\n[WiFi] connesso, IP=%s porta=%d\n", WiFi.localIP().toString().c_str(), LISTEN_PORT);
  siaServer.begin();
  siaServer.setNoDelay(true);
}

void loop() {
  static bool wifiDown = false;
  static uint32_t lastRetryMs = 0;

  updateLeds();
  restartIfStuck();

  // Riconnessione WiFi. reconnect() interrompe il tentativo in corso: va richiamato
  // di rado, altrimenti la connessione non fa mai in tempo a completarsi.
  if (WiFi.status() != WL_CONNECTED) {
    uint32_t now = (uint32_t)millis();
    if (!wifiDown) {
      wifiDown = true;
      lastRetryMs = now;  // il primo tentativo lo fa da solo l'SDK (auto-reconnect)
      siaClient.stop();   // il socket non sopravvive alla caduta del WiFi
      rxBuffer.clear();
      Serial.println("[WiFi] disconnesso, attendo la riconnessione...");
    } else if ((uint32_t)(now - lastRetryMs) > WIFI_RETRY_INTERVAL) {
      lastRetryMs = now;
      Serial.println("[WiFi] nuovo tentativo di riconnessione");
      WiFi.reconnect();
    }
    delay(10);
    return;
  }
  if (wifiDown) {
    wifiDown = false;
    Serial.printf("[WiFi] riconnesso, IP=%s\n", WiFi.localIP().toString().c_str());
  }

  // Un nuovo client sostituisce quello attuale: se l'Hub si riconnette, il vecchio
  // socket puo` risultare "connesso" per sempre e bloccare la ricezione.
  if (!siaClient || !siaClient.connected() || (siaServer.hasClient() && !siaClient.available())) {
    siaClient.stop();
    siaClient = siaServer.available();
    if (siaClient) {
      rxBuffer.clear();
      Serial.println("[TCP] client connesso");
    }
  }

  if (siaClient && siaClient.connected()) {
    while (siaClient.available()) {
      char c = (char)siaClient.read();
      if (c == '\r') {
        // Fine frame SIA. Ignora righe vuote (es. solo \n).
        std::string t = sia::trimFrame(rxBuffer);
        rxBuffer.clear();
        if (!t.empty()) handleFrame(t);
      } else if (c == '\n') {
        // Inizio frame: scarta eventuale spazzatura precedente.
        if (!rxBuffer.empty() && !sia::trimFrame(rxBuffer).empty()) {
          // Frame senza \r finale: prova comunque a gestirlo.
          handleFrame(rxBuffer);
        }
        rxBuffer.clear();
      } else {
        rxBuffer += c;
        if (rxBuffer.size() > 512) {
          Serial.println("[TCP] buffer overflow, scartato");
          rxBuffer.clear();
        }
      }
    }
  }
}
