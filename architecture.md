# Amaranthus Central Firmware — Architecture

## 1. System Overview
The Central acts as the master controller and coordinator for the Amaranthus EV charging system. It is a stateful, highly available system that handles RESTful requests from a mobile App, manages a distributed fleet of Edge Devices (charging slots), dynamically allocates 3-phase power resources (A, B, C) using a balancing algorithm, and maintains a FIFO queue for pending charging requests.

## 2. Technology Stack
* **Microcontroller**: ESP32-C3 (Single-core RISC-V, Wi-Fi 4 + Bluetooth 5 (LE))
* **Environment**: PlatformIO
* **Framework**: ESP-IDF (Recommended for robustness, exact control over FreeRTOS, and robust NVS integration)
* **OS**: FreeRTOS
* **Networking**: LwIP (Wi-Fi), esp_http_server, esp_http_client
* **Persistence**: NVS (Non-Volatile Storage) for persisting queues, session state, and known devices limits

## 3. High-Level Software Components

### 3.1 Network Services Layer
* **HTTP Server (REST API)**: Exposes endpoints for Edge Devices (`/register`, `/heartbeat`, `/event`, `/status`, `/sessions`) and handles commands from the Mobile App.
* **HTTP Client**: Sends commands (`start_charging`, `stop_charging`) asynchronously down to Edge Devices.
* **Wi-Fi / Connectivity Manager**: Handles AP/STA modes, seamless reconnection strategies, and network resilience.

### 3.2 Core Coordination Layer
* **Device Registry (State Manager)**: In-memory structured table of all registered Edge Devices tracking IP, `last_seen`, state, phase pair, firmware version, and fault status. Safely backed to NVS.
* **Phase Allocation Engine**: The core algorithm responsible for evaluating system-wide electrical constraints (`IA`, `IB`, `IC` capacity) and safely assigning optimal phase pairs (`AB`, `BC`, `AC`) to minimize overall phase variance (balancing load).
* **FIFO Queue Manager**: Manages unfulfilled charging requests strictly chronologically. Evaluates the queue head whenever an active session stops and frees up required phase capacity.

### 3.3 FreeRTOS Thread & Task Model
The firmware leverages the ESP32-C3's FreeRTOS scheduler to decouple operations:
* **`app_main` System Task**: Initializes peripherals, Wi-Fi, NVS, and then spawns modular tasks.
* **HTTP Server Task**: Core loop for parsing incoming POST/GET requests and translating them to RTOS queues/events.
* **Heartbeat & Health Monitor Task**: Runs periodically (e.g., every 5 seconds) to check device `last_seen` timestamps. Drops or marks devices offline if missing for > 30s.
* **Queue Processor Task**: Event-driven task triggered by resources freeing up (e.g. `CHARGE_STOPPED`). Evaluates the FIFO queue against current phase availability.
* **State Reconciliation Task**: Periodically verifies expected structural state vs actual device feedback and queries discrepancy from Edges.

## 4. Lifecycle & State Machines

### 4.1 Session State Machine
A session runs through the following strict sequence:
`REQUESTED` → `ALLOCATED` → `STARTING` → `CHARGING` → `STOPPING` → `FINISHED` (or `FAILED`)

* Forward transitions are enforced. The `CHARGING` state is solely granted when the Edge replies with the `CHARGE_STARTED` hardware confirmation event. Timeout rules automatically drop stuck sessions or failing nodes.

### 4.2 Device State Consistency
* **Edge Device**: Absolute physical source of truth for physical hardware state (contactor closed/open) and error flags.
* **Central System**: Source of truth for logical allocation rules, phase limits, queue positions, and aggregate site distribution.

## 5. Persistence & Recovery Map (NVS)
To satisfy the system requirement of surviving power loss/reboots deterministically, the Central selectively persists:
1. **Device Roster**: Known `device_id` registry.
2. **Current Active Sessions**: Specifics like `session_id`, allocated pairs, timestamp, requested load.
3. **Queue**: Serialized array of waiting operations.
4. **Site Configuration**: Global max current metrics (`ImaxA`, `ImaxB`, `ImaxC`).

*Note: Flash wear leveling is managed automatically by ESP-IDF NVS. Disk writes are strictly minimized to boundary state transitions.*

## 6. Communication Flows

### 6.1 Discovery & Heartbeat
1. Edge Device boots → sends `POST /register` to Central HTTP Server.
2. Central updates registry or inserts new device, responding with acknowledgment/config.
3. Edge maintains connection by sending `POST /heartbeat` every 5–15s containing status snapshots.

### 6.2 App Start Charging Request
1. App sends Start Charging request (`user_id`, `device_id`).
2. Central validates (Authorization + Device Availability).
3. Phase Allocation engine tests `IA`, `IB`, `IC` limits against candidate phase combinations.
4. **If available**: Optimization loop resolves best variance combination, saves allocation, and Central sends `POST /start_charging` to Edge.
5. **If denied**: Session is inserted into the persistent FIFO queue.

## 7. Resilience & Security
* **Event Idempotency**: Processing of Edge events is locked with `event_id` and `session_id` to ensure duplicate POST networks packets do not trigger redundant system flaws or miscalculations.
* **Offline Operation (Internet Drop)**: If external internet vanishes, local AP/network coordination between Central and Edge continues uninterrupted.
* **Reboot Reconstruction**: On panic/reboot, the system init leverages NVS persistence to rebuild the aggregate load profile and immediately polls online Edges to sync reality to expected system state.
