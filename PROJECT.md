
Devo sviluppare un firmware Arduino/C++ per una scheda ESP8266 che deve funzionare come ricevitore TCP locale per un antifurto Ajax Hub 2 (4G) Jeweller.

L'Hub Ajax è configurato per inviare gli eventi a un IP locale e a una porta TCP specifica. La cifratura SIA è disabilitata perché ESP8266 e Hub si trovano sulla stessa rete LAN.

L'ESP8266 deve comportarsi come una piccola centrale di ricezione SIA DC-09, ricevere gli eventi Ajax via TCP, rispondere correttamente agli ACK e mantenere lo stato dell'antifurto.

## OBIETTIVO

Collegare due LED all'ESP8266:

* LED verde
* LED rosso

Il significato dei LED deve essere:

| Stato                     | LED verde    | LED rosso    |
| ------------------------- | ------------ | ------------ |
| Antifurto disinserito     | acceso fisso | spento       |
| Antifurto inserito totale | spento       | lampeggiante |
| Antifurto inserito notte  | spento       | lampeggiante |
| Allarme attivo            | spento       | fisso |
| Comunicazione persa       | lampeggiante alternato | lampeggiante alternato |
| In attesa primo segnale   | lampeggiante | spento       |

Quando la comunicazione con Ajax è persa, i due LED devono lampeggiare alternati (quando uno è acceso, l'altro è spento) e con la stessa frequenza.

## HARDWARE

ESP8266 con Wi-Fi.

Due LED esterni.

Definire i pin all'inizio del programma:

```cpp
#define GREEN_LED_PIN ...
#define RED_LED_PIN ...
```

Deve essere possibile configurare separatamente la logica active-high/active-low:

```cpp
#define GREEN_LED_ACTIVE_LOW false
#define RED_LED_ACTIVE_LOW false
```

Creare funzioni astratte per pilotare i LED, ad esempio:

```cpp
void setGreenLed(bool on);
void setRedLed(bool on);
```

In questo modo il resto del programma non deve conoscere la logica elettrica dei LED.

## STATI

Definire almeno questi stati:

```cpp
enum AlarmState {
    BOOT,
    DISARMED,
    ARMED,
    ALARM,
    COMMUNICATION_LOST
};
```

`COMMUNICATION_LOST` deve essere considerato uno stato di visualizzazione derivato dalla perdita di comunicazione e NON deve cancellare lo stato reale dell'antifurto.

È quindi opportuno mantenere separatamente:

```cpp
AlarmState alarmState;
AlarmState stateBeforeCommunicationLoss;
```

oppure una struttura equivalente.

Quando la comunicazione viene ripristinata, il sistema deve tornare automaticamente a visualizzare lo stato reale dell'antifurto.

Lo stesso principio vale per `BOOT`: all'accensione, finché non si riceve il primo frame SIA valido, il LED verde lampeggia e il rosso resta spento. Qualunque frame valido (compresi `NULL` e `RP`) fa uscire da questo stato; se scade il timeout senza aver ricevuto nulla, si passa a `COMMUNICATION_LOST`.

## COMPORTAMENTO LED

### DISARMED

Quando l'ultimo stato conosciuto dell'antifurto è disinserito:

* LED verde ON fisso
* LED rosso OFF

### ARMED

Quando l'antifurto è inserito, sia in modalità totale sia in modalità notte:

* LED verde OFF
* LED rosso lampeggiante

Usare `millis()`, NON `delay()`.

Configurare la frequenza:

```cpp
#define ARM_BLINK_INTERVAL 500
```

### ALARM

Quando è presente un allarme attivo:

* LED verde OFF
* LED rosso ON fisso

Gli eventi che devono portare allo stato `ALARM` sono:

```text
BA = Burglary Alarm
FA = Fire Alarm
PA = Panic Alarm
TA = Tamper Alarm
UA = Duress / codice coazione
```

Considerare come allarme attivo anche eventuali altri codici di allarme che siano chiaramente classificati come "Alarm" nel protocollo SIA.

NON confondere gli eventi di allarme con i relativi eventi di ripristino.

### BOOT

All'accensione, finché non si riceve il primo frame SIA valido:

* LED verde lampeggiante
* LED rosso OFF

Qualunque frame valido (compresi `NULL` e `RP`) fa uscire da questo stato e mostra lo stato reale. Se scade il timeout senza aver ricevuto nulla, si passa a `COMMUNICATION_LOST`.

### RIPRISTINO ALLARME

I seguenti codici indicano il ripristino del relativo allarme:

```text
BB = Burglary Restoral
FJ = Fire Restoral
PR = Panic Restoral
TR = Tamper Restoral
UR = Duress Restoral
```

Quando arriva un evento di ripristino, NON assumere automaticamente che l'antifurto sia disinserito.

Il ripristino significa che la condizione di allarme è cessata, ma il sistema potrebbe essere ancora armato.

Pertanto il firmware deve mantenere separati:

```cpp
bool alarmActive;
bool systemArmed;
```

oppure una struttura equivalente.

Esempio:

```text
CL → systemArmed = true
NL → systemArmed = true
OP → systemArmed = false

BA → alarmActive = true
BB → alarmActive = false
```

La visualizzazione deve poi essere determinata dalla combinazione dei due stati:

```text
alarmActive == true
    → rosso fisso

alarmActive == false && systemArmed == true
    → rosso lampeggiante

alarmActive == false && systemArmed == false
    → verde fisso
```

Questo è importante: un evento `BB` non deve necessariamente produrre direttamente `DISARMED`.

## EVENTI SIA NOTI

Questi sono i codici che ho identificato e che devono essere implementati.

### Inserimento / disinserimento

```text
CL = Closing / Arm
OP = Opening / Disarm
```

Quindi:

```text
CL → systemArmed = true
OP → systemArmed = false
```

### Modalità notte

```text
NL = Night mode
```

Quindi:

```text
NL → systemArmed = true
```

Ai fini dei LED, modalità notte e inserimento totale hanno lo stesso comportamento:

```text
verde OFF
rosso lampeggiante
```

È comunque preferibile mantenere internamente, se possibile, una distinzione tra `ARMED` e `NIGHT`, anche se entrambi vengono visualizzati nello stesso modo.

### Allarmi

```text
BA = Burglary Alarm
BB = Burglary Restoral

FA = Fire Alarm
FJ = Fire Restoral

PA = Panic Alarm
PR = Panic Restoral

TA = Tamper Alarm
TR = Tamper Restoral

UA = Duress
UR = Duress Restoral
```

### Diagnostica / heartbeat

```text
RP = Periodic Test Report
```

`RP` è un test periodico / segnale di vita.

Quando arriva `RP`:

* considerare la comunicazione con Ajax attiva;
* aggiornare il timestamp dell'ultimo messaggio valido;
* NON modificare `systemArmed`;
* NON modificare `alarmActive`.

### Guasti

```text
AT = Battery Trouble
AR = Battery Trouble Restoral

YX = AC Power Failure
YZ = AC Power Restoral
```

Per il momento questi eventi NON devono modificare la visualizzazione principale dei LED.

Devono però essere riconosciuti e registrati nei log.

Predisporre il codice in modo che in futuro possano essere aggiunti altri indicatori o comportamenti.

## COMUNICAZIONE PERSA

Configurare:

```cpp
#define COMMUNICATION_TIMEOUT 90000
```

Se per 90 secondi non viene ricevuto alcun frame SIA valido:

```text
COMMUNICATION_LOST
```

Visualizzazione:

```text
LED verde → lampeggiante
LED rosso → lampeggiante
```

I due LED devono lampeggiare alternati (quando uno è acceso, l'altro è spento) e con la stessa frequenza.

Quando arriva un nuovo messaggio SIA valido:

```text
COMMUNICATION_LOST → stato reale precedente
```

Aggiornare quindi:

```cpp
lastCommunicationMillis = millis();
```

alla ricezione di qualsiasi frame SIA valido, compresi:

* `NULL`
* `RP`
* eventi `CL`
* eventi `OP`
* eventi `NL`
* eventi di allarme
* eventi di ripristino
* eventi di guasto

La perdita di comunicazione deve essere determinata dalla ricezione di frame validi, non esclusivamente dagli eventi `CL`/`OP`.

## MESSAGGI SIA REALI DELL'AJAX

Questi sono messaggi catturati realmente dal mio Hub.

NULL:

```text
< 3DB80026"NULL"0000L0#000[]_17:08:25,09-24-2026
> 501D0013"ACK"0000R0L0#000[]
```

Periodic test:

```text
< 56130039"SIA-DCS"0003L0#000[#000|Nri0/RP0000]_17:09:24,09-24-2026
> 80B70017"ACK"0003R0L0#000[#000]
```

Inserimento:

```text
< 35870038"SIA-DCS"0004L0#000[#000|Nri1/CL502]_17:10:09,09-24-2026
> 82F00017"ACK"0004R0L0#000[#000]
```

Disinserimento:

```text
< 8FD10038"SIA-DCS"0005L0#000[#000|Nri1/OP502]_17:10:15,09-24-2026
> 82310017"ACK"0005R0L0#000[#000]
```

Inserimento modalità notte:

```text
< 78390038"SIA-DCS"0006L0#000[#000|Nri1/NL502]_17:10:24,09-24-2026
> 83720017"ACK"0006R0L0#000[#000]
```

Altro evento:

```text
< A65D0038"SIA-DCS"0007L0#000[#000|Nri1/OP502]_17:10:33,09-24-2026
> 83B30017"ACK"0007R0L0#000[#000]
```

I codici `CL`, `OP` e `NL` sono stati verificati sperimentalmente sul mio impianto.

## PARSING EVENTI

Il parser deve estrarre correttamente il codice evento dal campo SIA.

Esempi:

```text
Nri1/CL502
Nri1/OP502
Nri1/NL502
Nri1/BA502
Nri1/BB502
```

Il codice evento è la parte iniziale dopo `/`:

```text
CL
OP
NL
BA
BB
...
```

Non utilizzare il numero `502` per determinare il tipo di evento.

Il parser deve funzionare anche se cambia il numero di utente/zona dopo il c
