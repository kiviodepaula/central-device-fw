# Amaranthus Central Firmware - Architecture Visualization

## System Architecture Overview

```mermaid
graph TB
    subgraph "Network Services Layer"
        HS["HTTP Server<br/>/register, /heartbeat, /event<br/>/start_charging, /stop_charging"]
        HC["HTTP Client<br/>Command Queue Consumer<br/>Sends to /start_charging<br/>/stop_charging on Edge"]
        WM["Wi-Fi Manager<br/>Connectivity, Reconnection"]
    end

    subgraph "Core Coordination Layer"
        ORCH["Central Orchestrator<br/>Master Decision Logic<br/>- handle_start_request()<br/>- handle_stop_request()<br/>- process_device_event()<br/>- process_queue()<br/>- tick()"]
        PSE["Phase Allocation Engine<br/>Optimal Phase Assignment<br/>Minimize Variance<br/>A² + B² + C²"]
        SM["Central Session Manager<br/>Lifecycle Management<br/>REQUESTED → CHARGING → FINISHED<br/>Resource Lock/Release"]
    end

    subgraph "State Management Layer"
        DR["Device Registry<br/>Edge Device Roster<br/>find_device()<br/>register_device()<br/>check_offline()"]
        QM["Queue Manager<br/>FIFO Request Queue<br/>enqueue(), peek, pop<br/>Ghost Device Skipping"]
        PM["Persistence Manager<br/>NVS (Flash) Integration<br/>save_state()<br/>load_state()"]
    end

    subgraph "Data Layer"
        DS["Domain Models<br/>Device, Session<br/>QueueEntry, PhaseState<br/>SystemState"]
        SE["System Events<br/>START_REQUEST<br/>STOP_REQUEST<br/>DEVICE_EVENT"]
        SD["System Definitions<br/>Event Bits<br/>Constants"]
    end

    subgraph "Hardware"
        ESP32["ESP32-C3<br/>FreeRTOS<br/>Single Core"]
        NVS_HW["NVS Flash<br/>Persistence"]
        WIFI["Wi-Fi 4<br/>Network"]
        EDGE["Edge Devices<br/>Charging Slots"]
    end

    subgraph "Testing"
        TQ["test_queue<br/>FIFO, Ghost Handling"]
        TP["test_phase<br/>Allocation Algorithm"]
        TS["test_session<br/>Lifecycle, Timeouts"]
        TO["test_orchestrator<br/>Idempotency, Cascade"]
    end

    %% Connections within layers
    HS -->|events| ORCH
    HC -->|commands| ORCH
    WM -->|ready signal| ORCH
    
    ORCH -->|evaluate| PSE
    ORCH -->|manage| SM
    ORCH -->|lookup| DR
    ORCH -->|enqueue/peek| QM
    
    SM -->|find| DR
    QM -->|find device| DR
    
    PM -->|save| NVS_HW
    PM -->|load| NVS_HW
    
    %% Layer interactions
    SM -->|store| DS
    DR -->|store| DS
    QM -->|store| DS
    
    HS -->|parse| SE
    ORCH -->|creates| SE
    
    %% Hardware connections
    ORCH -->|via HTTP| HC
    HC -->|POST| EDGE
    EDGE -->|heartbeat| HS
    HS -->|via Wi-Fi| EDGE
    
    ORCH -->|broadcast| ORCH
    
    %% Testing
    TQ -->|validates| QM
    TP -->|validates| PSE
    TS -->|validates| SM
    TO -->|validates| ORCH

    style HS fill:#4a90e2
    style HC fill:#4a90e2
    style ORCH fill:#f5a623
    style PSE fill:#f5a623
    style SM fill:#f5a623
    style DR fill:#7ed321
    style QM fill:#7ed321
    style PM fill:#7ed321
    style ESP32 fill:#bd10e0
    style EDGE fill:#50e3c2
```

## Component Dependency Graph

```mermaid
graph LR
    ORCH["CentralOrchestrator"]
    DR["DeviceRegistry"]
    QM["QueueManager"]
    SM["SessionManager"]
    PE["PhaseEngine"]
    DS["SystemState"]
    
    ORCH --> DR
    ORCH --> QM
    ORCH --> SM
    ORCH --> PE
    
    DR --> DS
    QM --> DR
    QM --> DS
    SM --> DS
    
    PE -.pure logic.-> PE
    
    style ORCH fill:#ffcccc
    style PE fill:#ccffcc
    style DS fill:#ccccff
```

## Session Lifecycle State Machine

```mermaid
stateDiagram-v2
    [*] --> REQUESTED
    
    REQUESTED --> ALLOCATED: allocate_session<br/>Phases locked
    
    ALLOCATED --> STARTING: mark_starting<br/>Command sent
    
    STARTING --> CHARGING: confirm_charging<br/>Hardware ACK
    STARTING --> FAILED: timeout > 60s<br/>Phases released
    
    CHARGING --> STOPPING: mark_stopping<br/>Stop requested
    
    STOPPING --> FINISHED: confirm_finished<br/>Phases released
    
    REQUESTED --> FAILED: Device offline<br/>Invalid device
    ALLOCATED --> FAILED: Device fault
    STARTING --> FAILED: Timeout
    
    FAILED --> [*]
    FINISHED --> [*]
    
    note right of REQUESTED
        New session created
        Not allocated yet
    end note
    
    note right of ALLOCATED
        Phases A,B,C usage incremented
        Resources guaranteed
    end note
    
    note right of CHARGING
        Physical hardware confirms
        Current flowing
    end note
    
    note right of FINISHED
        Phases released
        Session destroyed
    end note
```

## Data Flow: Start Charging Cascade

```mermaid
sequenceDiagram
    participant APP as Mobile App
    participant HS as HTTP Server
    participant ORCH as Orchestrator
    participant DR as Registry
    participant PE as Phase Engine
    participant SM as Session Mgr
    participant QM as Queue Mgr
    participant HC as HTTP Client
    participant EDGE as Edge Device

    APP->>HS: POST /start_charging
    HS->>ORCH: queue SystemEvent
    
    ORCH->>DR: find_device(slot_id)
    DR-->>ORCH: Device*
    
    ORCH->>PE: evaluate_best_pair(phase_state, ma)
    PE-->>ORCH: PhasePair AB/BC/AC/NONE
    
    alt Capacity Available
        ORCH->>SM: create_session()
        SM-->>ORCH: Session*
        
        ORCH->>SM: allocate_session(pair)
        SM->>SM: apply_phase_load(+ma)
        
        ORCH->>HC: queue EdgeCommand START
        HC->>EDGE: POST /start_charging
        EDGE-->>HC: OK 200
    else Capacity Unavailable
        ORCH->>QM: enqueue(entry)
        QM-->>ORCH: true
        ORCH-->>APP: 202 Accepted (Queued)
    end
    
    EDGE-->>HS: POST /event CHARGE_STARTED
    HS->>ORCH: process_device_event(CHARGE_STARTED)
    ORCH->>SM: confirm_charging(session_id)
    
    par Later When Device Stops
        EDGE-->>HS: POST /event CHARGE_STOPPED
        HS->>ORCH: process_device_event(CHARGE_STOPPED)
        ORCH->>SM: confirm_finished(session_id)
        SM->>SM: apply_phase_load(-ma)
        
        ORCH->>QM: peek_next_valid()
        QM-->>ORCH: QueueEntry*
        
        ORCH->>PE: evaluate_best_pair()
        PE-->>ORCH: PhasePair (if available)
        
        alt Next Queued Request Fits
            ORCH->>SM: allocate next session
            ORCH->>HC: queue START command
            note over ORCH: CASCADE: Queue auto-processes!
        else Still No Capacity
            note over ORCH: Stays queued
        end
    end
```

## Phase Allocation Algorithm Flow

```mermaid
graph TD
    A["Input: required_ma, current phases"] -->B{Is required_ma > 0?}
    B -->|No| Z1["Return NONE"]
    B -->|Yes| C{Can allocate AB?<br/>A+req ≤ Alim<br/>B+req ≤ Blim}
    
    C -->|Yes| D["Calculate AB variance<br/>score_ab = A'² + B'² + C²"]
    C -->|No| D1["score_ab = ∞"]
    
    D --> E{Can allocate BC?}
    D1 --> E
    
    E -->|Yes| F["Calculate BC variance<br/>score_bc = A² + B'² + C'²"]
    E -->|No| F1["score_bc = ∞"]
    
    F --> G{Can allocate AC?}
    F1 --> G
    
    G -->|Yes| H["Calculate AC variance<br/>score_ac = A'² + B² + C'²"]
    G -->|No| H1["score_ac = ∞"]
    
    H --> I{All scores = ∞?}
    H1 --> I
    
    I -->|Yes| Z2["Return NONE<br/>SATURATED"]
    I -->|No| J["Find min score"]
    
    J --> K{Scores equal?<br/>AB = BC = AC}
    K -->|Yes| L["Tiebreak: AB > BC > AC"]
    K -->|No| M["Choose min"]
    
    L --> N["Return best PhasePair"]
    M --> N
    
    style N fill:#90EE90
    style Z1 fill:#FFB6C6
    style Z2 fill:#FFB6C6
```

## Queue Ghost Device Skipping

```mermaid
graph TD
    A["peek_next_valid()"] --> B["Get head entry"]
    B --> C{Queue empty?}
    C -->|Yes| D["Return NULL"]
    C -->|No| E["Look up device_id"]
    
    E --> F{Device exists?}
    F -->|No| G["GHOST!"]
    F -->|Yes| H{Is device valid?}
    
    H -->|Yes| I["Return entry*<br/>VALID HEAD"]
    H -->|No| J["INVALID<br/>FAULT/OFFLINE"]
    
    G --> K["pop_head<br/>shift_left"]
    J --> K
    K --> L["Loop to B<br/>Check next"]
    
    style I fill:#90EE90
    style D fill:#FFB6C6
    style K fill:#FFD700
```

## Memory Layout: SystemState

```
SystemState (Fixed ~18 KB)
├─ Device devices[64]              (~5.1 KB)
│  ├─ device_id[16]
│  ├─ ip_address[16]
│  ├─ last_seen_timestamp
│  ├─ state (DeviceState enum)
│  ├─ current_pair (PhasePair enum)
│  ├─ firmware_version
│  ├─ has_fault
│  └─ sync_pending
│
├─ Session active_sessions[64]     (~6.4 KB)
│  ├─ session_id
│  ├─ device_id[16]
│  ├─ user_id[32]
│  ├─ state (SessionState enum)
│  ├─ allocated_pair
│  ├─ allocated_current_ma
│  ├─ start_timestamp
│  └─ end_timestamp
│
├─ QueueEntry fifo_queue[64]       (~5.8 KB)
│  ├─ entry_id
│  ├─ device_id[16]
│  ├─ user_id[32]
│  ├─ requested_timestamp
│  └─ requested_current_ma
│
└─ PhaseState phases               (~30 B)
   ├─ limit_A_ma, limit_B_ma, limit_C_ma
   └─ current_A_ma, current_B_ma, current_C_ma
```

## FreeRTOS Task Model

```mermaid
graph TB
    MAIN["app_main<br/>Initialization<br/>- NVS init<br/>- Wi-Fi setup<br/>- Create tasks"]
    
    HS_TASK["HTTP Server Task<br/>Priority: High<br/>- Listen POST requests<br/>- Queue events"]
    
    HB_TASK["Heartbeat Monitor<br/>Priority: Medium<br/>Period: 5s<br/>- check_offline_devices<br/>- check_timeouts"]
    
    QP_TASK["Queue Processor<br/>Priority: Medium<br/>Triggered-by: BIT_RESOURCES_FREED<br/>- process_queue()"]
    
    HC_TASK["HTTP Client<br/>Priority: Low<br/>- Consume EdgeCommand queue<br/>- POST to Edge devices"]
    
    SR_TASK["State Reconciliation<br/>Priority: Low<br/>Period: 30s<br/>- Verify state consistency"]
    
    MAIN --> HS_TASK
    MAIN --> HB_TASK
    MAIN --> QP_TASK
    MAIN --> HC_TASK
    MAIN --> SR_TASK
    
    HS_TASK -.queue event.-> HB_TASK
    HB_TASK -.set bit.-> QP_TASK
    QP_TASK -.queue command.-> HC_TASK
    
    style MAIN fill:#FFE4B5
    style HS_TASK fill:#87CEEB
    style HB_TASK fill:#90EE90
    style QP_TASK fill:#DDA0DD
    style HC_TASK fill:#F0E68C
    style SR_TASK fill:#FFB6C1
```

---

## Key Takeaways from Visualization

1. **Layered Architecture**: Clear separation from network → coordination → state → data
2. **Decoupled Components**: Each class has single responsibility, injected dependencies
3. **Event-Driven**: FreeRTOS events trigger cascading operations (queue processing on resource freedom)
4. **Robust State Machine**: Session lifecycle enforces forward-only transitions
5. **Cascade Processing**: When device stops, queue automatically re-evaluates and allocates next entry
6. **Fixed Memory**: All containers are static arrays, predictable footprint (~18 KB SystemState)
7. **Mathematical Soundness**: Phase allocation minimizes variance using proven electrical engineering principles

