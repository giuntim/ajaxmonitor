# AjaxMonitor

Firmware per ESP8266 (WeMos D1) che funge da mini-centrale di ricezione **SIA DC-09**
per un antifurto **Ajax Hub 2 (4G) Jeweller** sulla stessa LAN.

L'Hub Ajax invia gli eventi a IP/porta TCP locali (con cifratura SIA disabilitata);
il firmware li riceve, risponde con gli ACK corretti, mantiene lo stato
dell'antifurto e lo mostra con due LED o con un LED a 2 colori.

Tutti i dettagli del progetto sono disponibili in un [Post sul mio blog](https://mauriziogiunti.it/indicatore-di-allarme-inserito-per-antifurto-ajax).


## Stato dei LED

| Stato                   | LED verde              | LED rosso              |
|-------------------------|------------------------|------------------------|
| Boot (nessun segnale)   | lampeggiante           | spento                 |
| Disinserito             | acceso fisso           | spento                 |
| Inserito totale / notte | spento                 | lampeggiante (500 ms)  |
| Allarme attivo          | spento                 | acceso fisso           |
| Comunicazione persa     | lampeggiante alternato | lampeggiante alternato |

- Dopo 90 s senza frame SIA validi → comunicazione persa (i due LED lampeggiano
  alternati). Al primo frame valido si torna allo stato reale, mai cancellato.
- Al boot il verde lampeggia finché non arriva il primo segnale (qualunque frame
  valido, anche `NULL`/`RP`) oppure scade il timeout.
- Dopo altri 3 minuti in comunicazione persa la scheda si riavvia e ripete la
  ricerca del WiFi (anche se il WiFi funziona ma l'Hub non trasmette). Lo stato
  dell'antifurto viene conservato; dopo il riavvio il verde lampeggia come al boot.
- Tutti i lampeggi usano `millis()`, mai `delay()`.

## Hardware

- WeMos D1 / D1 mini (ESP8266) + 2 LED con resistenze da 220 Ω.
- Schema completo dei collegamenti: [WIRING.md](WIRING.md) (verde su D5, rosso su D6).

![Wiring](https://mauriziogiunti.it/bl-content/uploads/pages/b3efa66a5e05adc838342b169ea32b87/Schema-Ajax-Monitor-jpg.jpg)


## Configurazione

```sh
cp config.h.sample config.h
```

e imposta in `config.h`:

| Chiave           | Significato                                              |
|------------------|----------------------------------------------------------|
| `WIFI_SSID`      | Nome rete WiFi                                           |
| `WIFI_PASSWORD`  | Password WiFi                                            |
| `LISTEN_PORT`    | Porta TCP (uguale a quella impostata sull'Hub, es. 8125) |
| `USE_DHCP`       | `1` = DHCP, `0` = IP statico                             |
| `STATIC_IP`      | IP fisso (solo se `USE_DHCP 0`)                          |
| `STATIC_NETMASK` | Netmask                                                  |
| `STATIC_GATEWAY` | Gateway                                                  |
| `STATIC_DNS`     | DNS                                                      |

`config.h` è ignorato da git: le credenziali non vengono mai committate.
Se l'IP statico non è valido, il firmware ripiega in DHCP (con avviso su seriale).

## Compilazione e flash

**Arduino IDE:** apri `ajaxmonitor.ino`, seleziona la scheda
"LOLIN(WEMOS) D1 R2 & mini", compila e carica.

**PlatformIO:**

```sh
pio run -t upload
pio device monitor   # log a 115200 baud
```

## Lato Ajax Hub

Nelle impostazioni di monitoraggio SIA dell'Hub:

- protocollo SIA DC-09, indirizzo = IP del D1, porta = `LISTEN_PORT`;
- cifratura SIA **disabilitata** (stessa LAN);
- gli heartbeat periodici (`NULL`/`RP`) mantengono attiva la comunicazione.

## Dettagli protocollo

- Framing TCP: `\n` + CRC (4 hex) + LEN (4 hex) + payload + `\r`.
- CRC = CRC-16/ARC (init `0x0000`), verificato sui frame reali dell'Hub.
- L'ACK viene inviato **solo** se il CRC è valido; in caso contrario il frame
  viene ignorato e il mittente ritrasmette.
- Codici gestiti: `CL`/`OP`/`NL` (inserito/disinserito/notte),
  `BA`/`FA`/`PA`/`TA`/`UA` + ripristini `BB`/`FJ`/`PR`/`TR`/`UR`
  (il ripristino azzera l'allarme ma non disinserisce), heartbeat `RP`,
  guasti `AT`/`AR`/`YX`/`YZ` (solo log).

## Test

La logica (protocollo + stati + LED) è in header puri (`src/`) e testata su host:

```sh
make test   # g++, 134 checks: frame reali, ACK, stati, timeout, lampeggi
```

## Struttura

```
ajaxmonitor.ino    → setup/loop, WiFi, server TCP, LED fisici
src/sia_protocol.h → CRC, parse frame/evento, costruzione ACK
src/alarm_logic.h  → stati allarme + decisione LED
config.h.sample    → template configurazione (config.h è locale)
test/test_all.cpp  → unit test host
tasks/             → spec, piano, task list
PROJECT.md         → requisiti originali (italiano)
WIRING.md          → schema collegamenti (inglese)
LICENCE.md         → Licenza (MIT)
```
