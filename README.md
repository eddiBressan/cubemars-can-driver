# CubeMars AKA10-9 SocketCAN Driver (C11)

Driver e libreria in C11 basati su Linux **SocketCAN** per il controllo e la telemetria degli attuatori **CubeMars AKA10-9** in modalità *Servo Mode* (Extended Frame 29-bit, Big-Endian, 1 Mbps). Progettato per l'esecuzione su Raspberry Pi 5 (Ubuntu Server 24.04 + Waveshare 2-CH CAN HAT+) e per il linking diretto con nodi **ROS 2 Jazzy** in C++.

---

## Struttura del Progetto

```text
cubemars-can-driver/
├── include/
│   ├── can_socket.h         # Interfaccia HAL SocketCAN (open, send, recv, close)
│   └── cubemars_ak10.h      # Interfaccia protocollo AKA10-9 (scaling, pack/unpack, struct telemetria)
├── src/
│   ├── can_socket.c         # Implementazione socket PF_CAN / CAN_RAW con timeout RX
│   └── cubemars_ak10.c      # Impacchettamento comandi (0x01-0x04, 0x06) e decodifica telemetria 8-byte
├── examples/
│   ├── telemetry_monitor.c  # Lettura continua e decodifica telemetria dal bus
│   └── bench_command.c      # Tool CLI per invio singoli comandi al banco
├── scripts/
│   ├── setup_vcan.sh        # Attivazione interfaccia virtuale vcan0 per test in locale
│   └── setup_can_hw.sh      # Configurazione interfaccia hardware can0 a 1 Mbps
└── CMakeLists.txt           # Build libreria statica libcubemars_ak10.a ed eseguibili
```

---

## Compilazione

Requisiti: `cmake` (>= 3.16), compilatore C11 (`gcc`/`clang`), `can-utils` per diagnostica.

```bash
cmake -S . -B build
cmake --build build
```

La compilazione produce:
* `build/libcubemars_ak10.a`: libreria statica pronta per il linking in C/C++ (`extern "C"` già incluso negli header).
* `build/telemetry_monitor`: eseguibile di ascolto telemetria.
* `build/bench_command`: eseguibile CLI per test al banco.

---

## Utilizzo Rapido

### 1. Simulazione in locale (`vcan0`)

```bash
./scripts/setup_vcan.sh

# Terminale 1: avvia il monitor telemetria
./build/telemetry_monitor vcan0

# Terminale 2: invia comandi e simula un frame di telemetria (ID 0x68)
./build/bench_command vcan0 0x68 current 4.0
./build/bench_command vcan0 0x68 posvel 30.0 5.0 5.0
cansend vcan0 00002968#0384007E00FA2000
```

### 2. Esecuzione su hardware reale (`can0` a 1 Mbps)

```bash
./scripts/setup_can_hw.sh

# Monitoraggio passivo telemetria
./build/telemetry_monitor can0

# Comandi supportati:
#   current <A> | vel <RPM_mecc> | pos <deg> | posvel <deg> <max_rpm> <max_acc>
#   (brake è disabilitato in bench_command per sicurezza al banco)
./build/bench_command can0 0x68 current 0.4
./build/bench_command can0 0x68 posvel 30.0 5.0 5.0
./build/bench_command can0 0x68 current 0.0
```

---

## Specifiche Protocollo Implementate

* **Bitrate & Frame:** `1 Mbps`, Extended ID 29-bit (`CAN_EFF_FLAG`), payload Big-Endian.
* **Conversione meccanica:** 14 coppie polari × 9:1 riduzione = `126 eRPM / RPM_meccanico`.
* **Comandi TX:**
  * `0x01` – Current Loop (`DLC = 4`: `A × 1000`, range protocollo `±60 A`)
  * `0x02` – Current Brake (`DLC = 4`: `A × 1000`, range protocollo `0..60 A`)
  * `0x03` – Velocity Loop (`DLC = 4`: `eRPM × 1`, range protocollo `±100000 eRPM`)
  * `0x04` – Position Loop (`DLC = 4`: `deg × 10000`, range protocollo `±36000°`)
  * `0x06` – Position-Velocity Loop (`DLC = 8`: `deg × 10000`, limite velocità `eRPM / 10`, limite accelerazione `eRPM/s / 10`)
* **Telemetria RX (`DLC = 8`):** Posizione (`0.1°`), Velocità (`10 eRPM`), Corrente Iq (`0.01 A`), Temperatura scheda driver (`1 °C`), Codice Errore (`0..7`).

---

## Avvertenze di Sicurezza al Banco

* **Rigenerazione sul bus DC:** in assenza di un circuito dissipatore (*brake chopper*) sull'alimentazione, **non utilizzare `Current Brake` (`0x02`)** ed evitare inversioni rapide di segno in `Current Loop` (`0x01`) per non superare il limite di tensione di **52 V**. Per arrestare il motore al banco inviare `current 0.0` (*coasting*).
* **Cablaggio CAN (connettore 7 pin):** Pin 6 Bianco (`CAN_H`), Pin 7 Blu (`CAN_L`), terminazione 120 Ω alle estremità della linea.