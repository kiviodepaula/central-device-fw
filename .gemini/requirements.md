# AMARANTHUS CENTRAL FIRMWARE — REQUIREMENTS

## 1. Overview

The Central is the master controller of the Amaranthus system.

It is responsible for:

* Receiving commands from the App
* Managing a fleet of Edge Devices (charging slots)
* Enforcing global electrical constraints
* Allocating phase pairs dynamically
* Managing a FIFO queue of charging requests
* Ensuring system safety and consistency

This is a **stateful, distributed coordination system** running on ESP32.

---

## 2. System Model

### 2.1 Entities

* **Edge Device (Slot)**:

  * Identified by device_id
  * Represents one physical charging point

* **User**

  * Associated with an apartment

* **Apartment**

  * Associated with one or more slots

---

### 2.2 Electrical Model

Three phases:

* A
* B
* C

Each charging session consumes:

* Exactly **two phases** (pair)

Possible pairs:

* AB
* BC
* AC

---

## 3. Global Electrical Constraints

### 3.1 Phase Capacity (CRITICAL)

Each phase has a maximum current:

IA ≤ ImaxA
IB ≤ ImaxB
IC ≤ ImaxC

### 3.2 Load Contribution

Each active slot contributes:

* Either:

  * Estimated current (e.g., 32A nominal)
* Or:

  * Real measured current (preferred if available)

---

### 3.3 Safety Rule

The Central MUST NEVER allocate a new session if it violates:

* Any phase current limit

---

## 4. Core Responsibilities

### 4.1 Device Registry

Maintain a registry of all Edge Devices:

Each device must track:

* device_id
* IP address
* last_seen timestamp
* current state (STANDBY, CHARGING, etc.)
* current phase pair (if charging)
* firmware version
* fault status

---

### 4.2 Discovery & Registration

Edge devices must:

* Send POST /register on boot

Central must:

* Accept and store device
* Update existing entries
* Return configuration parameters

---

### 4.3 Heartbeat Handling

Each device sends heartbeat every 5–15s.

Central must:

* Update last_seen
* Update device state
* Detect offline devices

Offline condition:

* No heartbeat for > 30s

---

## 5. Command Handling (App → Central)

### 5.1 Start Charging Request

Input:

* user_id
* device_id

Flow:

1. Validate user authorization
2. Validate device availability
3. Evaluate electrical constraints
4. Select best phase pair
5. Allocate resources
6. Send start_charging(pair) to device

If allocation is not possible:
→ Add to FIFO queue

---

### 5.2 Stop Charging Request

Input:

* device_id

Flow:

1. Send stop_charging to device
2. Wait for confirmation or timeout
3. Release allocated resources

---

## 6. Phase Allocation Algorithm

### 6.1 Inputs

* Current loads: IA, IB, IC
* Candidate current: I_slot
* Active sessions and their pairs

---

### 6.2 Candidate Simulation

For each pair:

AB → (IA + I_slot, IB + I_slot, IC)
BC → (IA, IB + I_slot, IC + I_slot)
AC → (IA + I_slot, IB, IC + I_slot)

---

### 6.3 Validity Check

A candidate is valid if:

* No phase exceeds its limit

---

### 6.4 Cost Function (Balance)

Select the candidate that minimizes:

* Variance(IA, IB, IC)

---

### 6.5 Determinism

If multiple candidates tie:

* Use deterministic tie-breaker (e.g., AB > BC > AC)

---

## 7. FIFO Queue

### 7.1 Behavior

* Strict FIFO
* No priority
* No expiration (MVP)

---

### 7.2 Processing

Whenever resources are freed:

1. Check queue head
2. Attempt allocation
3. If possible:

   * Start session
   * Remove from queue
4. Else:

   * Keep waiting

---

### 7.3 Edge Cases

* Device offline → remove or skip
* Device fault → remove

---

## 8. Session Lifecycle

States:

* REQUESTED
* ALLOCATED
* STARTING
* CHARGING
* STOPPING
* FINISHED
* FAILED

---

### 8.1 Start Confirmation

A session is only considered active when:

* Edge emits CHARGE_STARTED

---

### 8.2 Failure Cases

* CHARGE_NOT_STARTED
* Timeout waiting for start

→ Must release allocation

---

## 9. Event Handling

Central must process events from devices:

* CHARGE_STARTED
* CHARGE_STOPPED
* CHARGE_NOT_STARTED
* FAULT
* HEARTBEAT

---

### 9.1 Idempotency

Events must be processed safely even if duplicated.

Use:

* event_id
* session_id

---

## 10. State Consistency

### 10.1 Source of Truth

* Edge is source of truth for:

  * charging state

* Central is source of truth for:

  * allocation decisions

---

### 10.2 Reconciliation

Central must periodically:

* Compare expected vs actual state
* Fix inconsistencies

---

## 11. Resilience

### 11.1 Internet Down

* App cannot send new commands
* Central continues operating locally

---

### 11.2 Central Reboot

On startup:

1. Load persisted state
2. Discover devices
3. Query device status
4. Rebuild:

   * IA, IB, IC
   * active sessions
   * queue

---

### 11.3 Device Reboot During Charging

Flow:

1. Detect device restart
2. Notify user
3. Attempt restart (max 2 attempts)
4. If fails:

   * mark UNAVAILABLE
   * release resources

---

## 12. Data Persistence

Central must persist:

* Device registry
* Active sessions
* Queue state
* Phase usage

---

### 12.1 Requirements

* Survive power loss
* Avoid corruption
* Minimize flash wear

---

## 13. Communication (Central ↔ Edge)

### Required Endpoints:

* POST /register
* POST /heartbeat
* POST /event
* POST /start_charging
* POST /stop_charging
* GET /status
* GET /sessions

---

## 14. Communication (App ↔ Central)

### Required:

* Start charging request
* Stop charging request
* Query status
* Query history

---

## 15. Reliability Constraints

System must tolerate:

* Packet loss
* Duplicate messages
* Delayed messages
* Device offline/online flapping

---

## 16. Performance Constraints

* Support dozens to hundreds of devices
* Decision latency < 1s
* Event processing < 500 ms

---

## 17. Security (MVP)

* Basic device authentication
* User authorization validation
* Reject unknown devices

---

## 18. Known Risks

* Wi-Fi instability
* Inaccurate current estimation
* Device misreporting state
* Queue starvation (edge case)

---

## 19. Design Philosophy

The Central must behave as:

* Deterministic scheduler
* Fail-safe allocator
* Eventually consistent system

---

## 20. Anti-Patterns (Must Be Avoided)

* Allocating without checking constraints
* Trusting device blindly
* Ignoring duplicate events
* Using blocking operations
* Not persisting critical state

---
