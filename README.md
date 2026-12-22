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
## Benchmark SocketCAN (TDMA, 16 motori simulati)

**Setup**
- Hardware: Raspberry Pi + controller MCP2515 (SocketCAN)
- Interfaccia: `can0` @ `1 Mbps`, `txqueuelen 64`, `restart-ms 100` (persistente al boot via `can0-setup.service`)
- Scheduling: `SCHED_FIFO` attivo
- Parametri test: 16 motori, ciclo `100 Hz` (`10000 µs`), slot `250 µs`, finestra TX `4000 µs`, durata `20 s`

**Risultati**
| Metrica | Valore |
|---|---|
| Frame inviati | `32000 / 32000` (`1600.0 frame/s`) |
| Slot jitter medio / max | `5.2 µs` / `0.056 ms` (`56 µs`) |
| Slot > 200 µs / > 1 ms | `0` / `0` |
| Errori `write` (`ENOBUFS`) | `0` (`0`) |

Log completo: [`docs/benchmark_tdma.txt`](docs/benchmark_tdma.txt)

## Benchmark SocketCAN (TDMA, 16 motori simulati)

**Setup**
- **Host / Kernel:** Raspberry Pi (`aarch64`), `Linux 6.8.0-1068-raspi` (`PREEMPT_DYNAMIC`), CPU governor `ondemand`
- **Hardware CAN:** MCP2515 (`mcp251x` su `spi1.2`, clock `8 MHz`)
- **Interfaccia:** `can0` @ `1 Mbps` (`sample-point 0.750`), `txqueuelen 64`, `restart-ms 100` (persistente al boot via `can0-setup.service`)
- **Traffico simulato:** 16 motori, ciclo `100 Hz` (`10000 µs`), slot `250 µs`, finestra TX `4000 µs`, durata `20 s` (`32000` frame per run, `1600.0 frame/s`)

**Risultati: Slot wakeup jitter (µs)**
| Scenario | p50 | p95 | p99 | p99.9 | max | mean ± std | >100 µs | >200 µs | >1 ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `SCHED_OTHER` (CPU idle) | 55.2 | 63.6 | 70.1 | 85.8 | 2660.5 | 56.7 ± 28.4 | 20 | 10 | 5 |
| `SCHED_FIFO` (CPU idle) | 4.7 | 6.9 | 11.4 | 19.9 | 32.8 | 5.1 ± 1.4 | 0 | 0 | 0 |
| `SCHED_FIFO` (CPU 100% load) | 6.3 | 18.1 | 19.5 | 29.5 | 139.9 | 8.4 ± 5.1 | 1 | 0 | 0 |

**Risultati: Latenza `write()` (µs) e stato bus**
| Scenario | p50 | p99 | p99.9 | max | `ENOBUFS` / `EAGAIN` | TX err / drop |
|---|---:|---:|---:|---:|---:|---:|
| `SCHED_OTHER` (CPU idle) | 2.6 | 12.2 | 23.7 | 103.9 | 0 / 0 | 0 / 0 |
| `SCHED_FIFO` (CPU idle) | 2.5 | 8.3 | 18.1 | 37.1 | 0 / 0 | 0 / 0 |
| `SCHED_FIFO` (CPU 100% load) | 3.9 | 19.1 | 22.1 | 44.5 | 0 / 0 | 0 / 0 |

Sui 96.000 frame inviati complessivamente nei 3 test (`TX packets`: `32000` → `128000`), `can0` è rimasto in `ERROR-ACTIVE` con `0` bus-errors, `0` arbitration-lost, `0` bus-off e `0` nuovi `RX dropped`.

**Dati grezzi e report completo**
- Report testuale: [`docs/benchmark_report.txt`](docs/benchmark_report.txt)
- CSV: [`docs/tdma_other_idle.csv`](docs/tdma_other_idle.csv), [`docs/tdma_rt_idle.csv`](docs/tdma_rt_idle.csv), [`docs/tdma_rt_load.csv`](docs/tdma_rt_load.csv)
