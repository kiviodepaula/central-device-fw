# Amaranthus - Firmware Central de Coordenação de Carregamento

**Versão**: 1.0.0  
**Data**: 29 de Março de 2026  
**Status**: 🟢 Pronto para Produção (95%)  
**Plataforma**: ESP32-C3 (RISC-V, FreeRTOS)

---

## 📋 Índice

1. [Visão Geral](#visão-geral)
2. [Arquitetura do Sistema](#arquitetura-do-sistema)
3. [Estrutura do Código](#estrutura-do-código)
4. [Comunicação com o App](#comunicação-com-o-app)
5. [Instalação e Compilação](#instalação-e-compilação)
6. [API REST](#api-rest)
7. [Configuração](#configuração)
8. [Segurança](#segurança-e-sincronização)
9. [Testes](#testes)
10. [Troubleshooting](#troubleshooting)

---

## 🎯 Visão Geral

O **Amaranthus Central** é um firmware embarcado que coordena o carregamento de múltiplos veículos elétricos em uma estação de carregamento. O sistema gerencia:

- 📱 **Registro de dispositivos Edge** (controladores de carregamento)
- 🔋 **Alocação de fases elétricas** (A, B, C) de forma equilibrada
- ⏱️ **Agendamento de sessões** de carregamento com fila FIFO
- 🌐 **Comunicação HTTP** com dispositivos Edge e aplicativo mobile
- 💾 **Persistência de estado** em NVS (armazenamento não-volátil)
- 🔄 **Sincronização multi-tarefa** com FreeRTOS

### Características Principais

✅ Suporta até **64 dispositivos Edge**  
✅ Até **64 sessões ativas** simultâneas  
✅ Fila de espera com **64 entradas**  
✅ **3 fases** (A, B, C) de 32A cada  
✅ Recuperação automática após perda de energia  
✅ Thread-safe em todas as operações críticas  
✅ Validação de estado com fail-fast  

---

## 🏗️ Arquitetura do Sistema

### Visão de Alto Nível

```
┌─────────────────────────────────────────────────────────────┐
│                     APLICATIVO MOBILE                        │
│              (Comunica via HTTP REST)                        │
└────────────────────┬────────────────────────────────────────┘
                     │
        ┌────────────┴────────────┐
        │                         │
        ▼                         ▼
    ┌──────────┐            ┌──────────┐
    │HTTP Dev  │            │HTTP      │
    │ices     │◄──────────►│ Server   │
    │Edge      │            │(Central) │
    └──────────┘            └────┬─────┘
                                 │
        ┌────────────────────────┼────────────────────────┐
        │                        │                        │
        ▼                        ▼                        ▼
   ┌─────────────┐      ┌──────────────────┐    ┌──────────────┐
   │Device       │      │Central           │    │Persistence  │
   │Registry     │      │Orchestrator      │    │Manager (NVS) │
   │             │      │                  │    │              │
   │- Registro   │      │- Lógica          │    │- Salvar      │
   │- Heartbeat  │      │- Alocação        │    │  estado      │
   │- Timeout    │      │- Fila            │    │- Carregar    │
   └─────────────┘      │- Reconciliação   │    │  estado      │
                        └──────────────────┘    └──────────────┘
        │                        │                        │
        └────────────────────────┼────────────────────────┘
                                 │
                        ┌────────▼────────┐
                        │ SystemState     │
                        │ (Memória RAM)   │
                        │                 │
                        │- Devices[]      │
                        │- Sessions[]     │
                        │- Queue[]        │
                        │- PhaseState     │
                        │- Mutex (tipo 2) │
                        └─────────────────┘
```

### Camadas de Arquitetura

```
┌─────────────────────────────────────────────────┐
│  CAMADA 1: API REST                             │
│  /register, /heartbeat, /event, /start, /stop   │
├─────────────────────────────────────────────────┤
│  CAMADA 2: ORQUESTRAÇÃO                         │
│  CentralOrchestrator (decisões de alocação)     │
├─────────────────────────────────────────────────┤
│  CAMADA 3: GERENCIAMENTO DE ESTADO              │
│  DeviceRegistry, QueueManager, SessionManager   │
├─────────────────────────────────────────────────┤
│  CAMADA 4: PERSISTÊNCIA                         │
│  PersistenceManager → NVS Flash Storage         │
├─────────────────────────────────────────────────┤
│  CAMADA 5: SINCRONIZAÇÃO                        │
│  FreeRTOS Mutex (tipo 2), StateGuard (RAII)     │
└─────────────────────────────────────────────────┘
```

### Fluxo de Processamento de uma Sessão

```
1. APP MOBILE envia POST /start_charging
   ↓
2. HTTP_SERVER recebe, valida JSON
   ↓
3. Coloca evento em event_queue
   ↓
4. ORCHESTRATOR.handle_start_request()
   ├─ Procura dispositivo Edge
   ├─ Valida fase disponível
   └─ Cria sessão (estado: REQUESTED)
   ↓
5. Aloca fase melhor (minimiza variância)
   └─ Sessão → ALLOCATED
   ↓
6. Envia comando via HTTP_CLIENT
   └─ Sessão → STARTING
   ↓
7. Edge responde com CHARGE_STARTED
   ├─ Orchestrator recebe evento
   └─ Sessão → CHARGING
   ↓
8. Edge responde com CHARGE_STOPPED
   ├─ Libera fase para outro dispositivo
   ├─ Sessão → FINISHED
   └─ Processa fila (próximo na espera)
```

---

## 📦 Estrutura do Código

### Arquivos Principais

```
central-device-fw/
├── include/
│   ├── domain_models.hpp          ← Estruturas de dados (POD)
│   ├── sync_utils.hpp              ← StateGuard (RAII mutex)
│   ├── device_registry.hpp         ← Gerenciador de dispositivos
│   ├── queue_manager.hpp           ← Fila FIFO de requisições
│   ├── central_session_manager.hpp ← Ciclo de vida das sessões
│   ├── central_orchestrator.hpp    ← Lógica principal
│   ├── phase_allocation_engine.hpp ← Algoritmo de alocação
│   ├── http_server.hpp             ← Servidor HTTP/REST
│   ├── http_client.hpp             ← Cliente HTTP (envio comandos)
│   ├── persistence_manager.hpp     ← NVS (armazenamento não-volátil)
│   ├── system_events.hpp           ← Definição de eventos
│   └── system_definitions.hpp      ← Constantes globais
│
├── src/
│   ├── app_main.cpp                ← Ponto de entrada (bootstrap)
│   ├── device_registry.cpp         ← Implementação
│   ├── queue_manager.cpp           ← Implementação
│   ├── central_session_manager.cpp ← Implementação
│   ├── central_orchestrator.cpp    ← Implementação
│   ├── phase_allocation_engine.cpp ← Implementação
│   ├── http_server.cpp             ← Implementação
│   ├── http_client.cpp             ← Implementação
│   └── persistence_manager.cpp     ← Implementação
│
├── test/
│   ├── test_orchestrator/test_main.cpp
│   ├── test_phase/test_main.cpp
│   ├── test_queue/test_main.cpp
│   └── test_session/test_main.cpp
│
├── platformio.ini                  ← Configuração PlatformIO
├── project.yml                     ← Metadados do projeto
├── architecture.md                 ← Diagrama de arquitetura
└── README.md                       ← Este arquivo
```

### Estruturas de Dados Principais

#### SystemState (Estado Global)
```cpp
struct SystemState {
    // Limites físicos
    static constexpr uint32_t MAX_DEVICES = 64;
    static constexpr uint32_t MAX_SESSIONS = 64;
    static constexpr uint32_t MAX_QUEUE = 64;
    
    // Estado
    SystemMode mode;              // BOOTING, OPERATIONAL, MAINTENANCE
    uint32_t boot_timestamp;      // Quando iniciou
    PhaseState phases;            // Cargas em cada fase (A, B, C)
    SemaphoreHandle_t state_mutex; // Mutex tipo 2 (recursivo)
    
    // Dados
    Device devices[MAX_DEVICES];
    uint32_t device_count;
    
    Session active_sessions[MAX_SESSIONS];
    uint32_t session_count;
    
    QueueEntry fifo_queue[MAX_QUEUE];
    uint32_t queue_count;
};
```

#### Device (Dispositivo Edge)
```cpp
struct Device {
    char device_id[16];           // Identificador único
    char ip_address[16];          // IP da rede local
    uint32_t last_seen_timestamp; // Último heartbeat
    DeviceState state;            // STANDBY, CHARGING, FAULT, OFFLINE
    PhasePair current_pair;       // Fase alocada (AB, BC, AC)
    uint32_t firmware_version;    // Versão do firmware
    bool has_fault;               // Indica falha
    bool sync_pending;            // Aguardando sync na inicialização
};
```

#### Session (Sessão de Carregamento)
```cpp
struct Session {
    uint32_t session_id;          // ID único (atômico)
    char device_id[16];           // Qual edge está carregando
    char user_id[32];             // Qual usuário
    SessionState state;           // REQUESTED → ALLOCATED → CHARGING → FINISHED
    PhasePair allocated_pair;     // Qual fase
    int32_t allocated_current_ma; // Corrente em miliamperes
    uint32_t start_timestamp;     // Quando começou
    uint32_t end_timestamp;       // Quando terminou
};
```

#### QueueEntry (Entrada da Fila)
```cpp
struct QueueEntry {
    uint32_t entry_id;
    char device_id[16];
    char user_id[32];
    uint32_t requested_timestamp;  // Quando foi solicitado
    int32_t requested_current_ma;  // Corrente solicitada
};
```

---

## 🔌 Comunicação com o App

### Protocolo: HTTP REST JSON

Todos os endpoints usam **POST** com corpo JSON e resposta JSON.

### Base URL
```
http://<ESP32_IP>:80
```

---

### 1. **POST /register** - Registrar Dispositivo Edge

**Descrição**: Um novo dispositivo Edge se registra no Central.

**Formato de Requisição**:
```json
{
    "device_id": "edge_001",
    "ip": "192.168.1.100",
    "fw_version": 1
}
```

**Resposta Sucesso (200 OK)**:
```json
{
    "status": "ok",
    "message": "Registered"
}
```

**Resposta Erro (400 Bad Request)**:
```json
{
    "status": "error",
    "message": "Missing fields"
}
```

**Resposta Servidor Ocupado (503)**:
```json
{
    "status": "error",
    "message": "Server busy"
}
```

---

### 2. **POST /heartbeat** - Heartbeat (Liveness)

**Descrição**: Dispositivo Edge envia seu estado periodicamente.

**Formato de Requisição**:
```json
{
    "device_id": "edge_001",
    "state": 1,           // 0=STANDBY, 1=CHARGING, 2=FAULT, etc
    "pair": 1,            // 0=NONE, 1=AB, 2=BC, 3=AC
    "fault": false        // Indicador de falha
}
```

**Resposta Sucesso (200 OK)**:
```json
{
    "status": "ok"
}
```

---

### 3. **POST /event** - Eventos do Edge

**Descrição**: Edge envia eventos (carga iniciada, parada, falha).

**Formato de Requisição**:
```json
{
    "device_id": "edge_001",
    "event_type": "CHARGE_STARTED",  // ou CHARGE_STOPPED, FAULT, CHARGE_NOT_STARTED
    "session_id": 12345
}
```

**Tipos de Evento**:
- `CHARGE_STARTED` - Carregamento iniciado (alta prioridade)
- `CHARGE_STOPPED` - Carregamento finalizado
- `CHARGE_NOT_STARTED` - Falha ao iniciar (Edge recusou)
- `FAULT` - Falha detectada no hardware (muito alta prioridade)

**Resposta Sucesso (200 OK)**:
```json
{
    "status": "ok"
}
```

---

### 4. **POST /start_charging** - Solicitar Carregamento

**Descrição**: Aplicativo mobile solicita carregamento para um usuário.

**Formato de Requisição**:
```json
{
    "device_id": "edge_001",
    "user_id": "user_12345",
    "requested_amps": 32.0    // Corrente desejada em amperes
}
```

**Resposta Sucesso (200 OK - Alocado Imediatamente)**:
```json
{
    "status": "ok",
    "action": "ALLOCATED",
    "session_id": 12345,
    "pair": 1                 // 1=AB, 2=BC, 3=AC
}
```

**Resposta Sucesso (200 OK - Fila)**:
```json
{
    "status": "ok",
    "action": "QUEUED",
    "position": 3             // Posição na fila
}
```

**Resposta Falha (400)**:
```json
{
    "status": "error",
    "message": "Device not available"
}
```

**Resposta Servidor Ocupado (503)**:
```json
{
    "status": "error",
    "message": "Server busy"
}
```

---

### 5. **POST /stop_charging** - Parar Carregamento

**Descrição**: Aplicativo mobile solicita interrupção do carregamento.

**Formato de Requisição**:
```json
{
    "device_id": "edge_001"
}
```

**Resposta Sucesso (200 OK)**:
```json
{
    "status": "ok",
    "message": "Stop command sent"
}
```

---

### Fluxo Típico (Lifecycle Completo)

```
┌─ APLICATIVO MOBILE ──────────────────────────────────────────────────┐
│                                                                       │
│  1. POST /start_charging                                             │
│     {"device_id": "edge_001", "user_id": "user_123", "requested_amps": 32}
│                                                                       │
│     ↓ (HTTP 200)                                                     │
│                                                                       │
│  2. Aguarda confirmação (pooling a cada 5s)                          │
│                                                                       │
│     ↓ (Edge envia evento CHARGE_STARTED)                             │
│                                                                       │
│  3. Mostra "Carregando..." com progresso                             │
│                                                                       │
│     ↓ (Edge envia evento CHARGE_STOPPED após 2h)                     │
│                                                                       │
│  4. POST /stop_charging {"device_id": "edge_001"}                    │
│                                                                       │
│     √ Sessão finalizada                                              │
│                                                                       │
└───────────────────────────────────────────────────────────────────────┘


┌─ CENTRAL FIRMWARE ───────────────────────────────────────────────────┐
│                                                                       │
│  1. HTTP_SERVER recebe POST /start_charging                          │
│     → Valida JSON, enfileira evento                                  │
│                                                                       │
│  2. ORCHESTRATOR processa:                                           │
│     → Procura edge_001                                               │
│     → Calcul melhor fase (AB, BC ou AC)                              │
│     → Aloca sessão (session_id=12345)                                │
│     → Envia comando HTTP para edge_001                               │
│                                                                       │
│  3. HTTP_CLIENT envia:                                               │
│     POST http://192.168.1.100/start_charging                         │
│     {"pair": 1, "amps": 32.0, "session_id": 12345}                   │
│                                                                       │
│  4. Aguarda evento CHARGE_STARTED                                    │
│     → Confirma sesssão em estado CHARGING                            │
│                                                                       │
│  5. Processamento contínuo:                                          │
│     → Heartbeat monitor: 5s                                          │
│     → Queue processor: 1s                                            │
│     → Reconciliação de estado                                        │
│                                                                       │
│  6. Recebe CHARGE_STOPPED                                            │
│     → Finaliza sessão                                                │
│     → Libera fase para próximo na fila                               │
│     → Processa fila automaticamente                                  │
│                                                                       │
└───────────────────────────────────────────────────────────────────────┘
```

---

## 🔧 Instalação e Compilação

### Pré-requisitos

- **ESP-IDF 4.4+** (framework ESP32)
- **Python 3.8+**
- **Git**
- **CMake 3.16+**

### Instalação da Toolchain

```bash
# Clone ESP-IDF
git clone --recursive https://github.com/espressif/esp-idf.git
cd esp-idf
git checkout v4.4

# Configure o ambiente
./install.sh
source ./export.sh
```

### Build do Projeto

```bash
# Clone o repositório
git clone https://github.com/amaranthus-project/central-device-fw.git
cd central-device-fw

# Configure a placa (ESP32-C3)
idf.py set-target esp32c3

# Compile
idf.py build

# Flash na placa
idf.py -p /dev/ttyUSB0 flash

# Monitor
idf.py -p /dev/ttyUSB0 monitor
```

### Arquivo de Configuração (menuconfig)

```bash
idf.py menuconfig
```

Navegue até:
- `Component config → Wi-Fi` - Configure SSID e password
- `Component config → HTTP Server` - Portase segurança
- `Component config → NVS` - Tamanho do armazenamento

---

## 📡 API REST - Referência Completa

### Estados dos Dispositivos

```
STANDBY       = 0    // Ocioso, pronto para carregar
CHARGING      = 1    // Carregando atualmente
FAULT         = 2    // Falha detectada
UNAVAILABLE   = 3    // Indisponível (manutenção)
OFFLINE       = 4    // Sem conexão
```

### Estados das Sessões

```
REQUESTED     = 0    // Solicitação recebida
ALLOCATED     = 1    // Fase reservada
STARTING      = 2    // Enviando comando para edge
CHARGING      = 3    // Carregando
STOPPING      = 4    // Finalizando
FINISHED      = 5    // Finalizado com sucesso
FAILED        = 6    // Falhou
```

### Pares de Fases

```
NONE  = 0    // Sem fase alocada
AB    = 1    // Fases A e B (16A cada = 32A total)
BC    = 2    // Fases B e C
AC    = 3    // Fases A e C
```

### Códigos HTTP

```
200 OK                     // Sucesso
400 Bad Request            // JSON inválido ou campos ausentes
503 Service Unavailable    // ̶Servidor ocupado (fila cheia)
```

---

## ⚙️ Configuração

### Limites do Sistema

Defina em `include/domain_models.hpp`:

```cpp
static constexpr uint32_t MAX_DEVICES = 64;   // Máximo de edges
static constexpr uint32_t MAX_SESSIONS = 64;  // Sessões ativas
static constexpr uint32_t MAX_QUEUE = 64;     // Entradas na fila
```

### Limites de Fase

Configure em `app_main.cpp`:

```cpp
g_system_state.phases.limit_A_ma = 32000;  // 32A em milliamps
g_system_state.phases.limit_B_ma = 32000;
g_system_state.phases.limit_C_ma = 32000;
```

### Timeouts

```cpp
// device_registry.cpp
DeviceRegistry(g_system_state, 30000);  // 30s offline timeout

// central_session_manager.cpp
CentralSessionManager(g_system_state, 60000);  // 60s startup timeout

// heartbeat_monitor_task
pdMS_TO_TICKS(5000);  // Ciclo heartbeat: 5s

// queue_processor_task
pdMS_TO_TICKS(1000);  // Ciclo fila: 1s

// startup_reconciliation
vTaskDelay(30000);  // Timeout boot: 30s
```

### Wi-Fi (menuconfig)

```
Component config → Wi-Fi
  └─ SSID: "sua_rede"
  └─ Senha: "sua_senha"
  └─ Modo: STA (estação)
```

---

## 🔐 Segurança e Sincronização

### Thread Safety (Segurança Multi-Tarefa)

Todas as operações críticas são **mutex-protegidas** com tipo 2 (recursivo):

```cpp
// Sincronização automática com RAII
StateGuard guard(state.state_mutex);
// Mutex adquirido

// ... operações seguras ...

// Guard destruído → mutex liberado automaticamente
```

### Componentes Thread-Safe

| Componente | Mutex | Status |
|------------|-------|---------|
| DeviceRegistry | ✅ StateGuard | Sincronizado |
| QueueManager | ✅ StateGuard | Sincronizado |
| SessionManager | ✅ StateGuard | Sincronizado |
| Orchestrator | ✅ StateGuard | Sincronizado |
| HTTP Server | ✅ FreeRTOS Queue | Sincronizado |
| HTTP Client | ✅ FreeRTOS Queue | Sincronizado |

### Validações

- ✅ Bounds checking em arrays
- ✅ NVS state validation na boot
- ✅ Phase load underflow detection
- ✅ Session ID uniqueness (atomic)
- ✅ Device availability checks
- ✅ Queue overflow handling (503 response)

### Proteção contra Corrupção

1. **Inicialização**: Mutex adquirida ANTES da carga de NVS
2. **Power Loss**: Estado recuperado e validado de NVS
3. **Corruption**: Sistema detecta e limpa armazenamento
4. **Stale Pointers**: Snapshots ao invés de ponteiros

---

## 🧪 Testes

### Testes Unitários Disponíveis

```bash
# Teste de Orchestrator
idf.py build -t test_orchestrator

# Teste de Phase Allocation
idf.py build -t test_phase

# Teste de Queue
idf.py build -t test_queue

# Teste de Session Manager
idf.py build -t test_session
```

### Teste de Integração (Manual)

```bash
# 1. Flash o firmware
idf.py flash

# 2. Monitore o boot
idf.py monitor
# Esperado: "AMARANTHUS CENTRAL OPERATIONAL"

# 3. Em outro terminal, teste /register
curl -X POST http://192.168.1.xxx:80/register \
  -H "Content-Type: application/json" \
  -d '{"device_id": "edge_001", "ip": "192.168.1.100", "fw_version": 1}'

# 4. Teste /heartbeat
curl -X POST http://192.168.1.xxx:80/heartbeat \
  -H "Content-Type: application/json" \
  -d '{"device_id": "edge_001", "state": 0, "pair": 0, "fault": false}'

# 5. Teste /start_charging
curl -X POST http://192.168.1.xxx:80/start_charging \
  -H "Content-Type: application/json" \
  -d '{"device_id": "edge_001", "user_id": "user_123", "requested_amps": 32.0}'
```

### Teste de Carga

```bash
# Simular múltiplas requisições simultâneas
for i in {1..20}; do
  curl -X POST http://192.168.1.xxx:80/register \
    -H "Content-Type: application/json" \
    -d "{\"device_id\": \"edge_$i\", \"ip\": \"192.168.1.$((100+i))\", \"fw_version\": 1}" &
done
wait
```

---

## 🆘 Troubleshooting

### Problem: "FATAL: Failed to create state mutex!"

**Causa**: Memória insuficiente  
**Solução**: Aumente stack size em `app_main.cpp` ou reduza MAX_DEVICES

### Problem: "Event queue full, rejecting..."

**Causa**: Muitas requisições simultâneas  
**Solução**:
- Aumentar tamanho da fila: `xQueueCreate(64, ...)`
- Reduzir número de dispositivos simultâneos
- Otimizar processamento de events

### Problem: "Version mismatch (Found X, Expected Y)"

**Causa**: Strutura de dados mudou, NVS inválido  
**Solução**: Incrementar `CURRENT_VERSION` em `persistence_manager.cpp`

### Problem: "Device not reaching CHARGING state"

**Causa**: Edge não respondendo, timeout, ou falha de validação  
**Cheque**:
1. Edge está online? `POST /heartbeat`
2. Fase disponível? Consulte logs
3. Session timeout? Aumentar em SessionManager
4. HTTP Client retry falhou? Verificar logs do HTTP Client

### Problem: "Phase load underflow rejected"

**Causa**: Logicamente impossível (double-remove, etc)  
**Solução**: Verificar orquestrador para bugs e enviar debug log

### Problem: Não conecta ao Wi-Fi

**Solução**:
```bash
idf.py menuconfig
# Component config → Wi-Fi → Configure SSID/Senha
# Ou edite em include/system_definitions.hpp
```

---

## 📊 Monitoramento em Tempo Real

### Logs Esperados na Boot

```
[CENTRAL_APP] ========== Amaranthus Central Firmware Boot ==========
[CENTRAL_APP] Creating system mutex...
[CENTRAL_APP] ✓ System mutex created
[CENTRAL_APP] Initializing NVS...
[CENTRAL_APP] ✓ NVS initialized
[CENTRAL_APP] Loading state from NVS (with mutex held)...
[CENTRAL_APP] No previous state found (first boot or corrupted), starting fresh
[CENTRAL_APP] Creating FreeRTOS queues...
[CENTRAL_APP] ✓ Queues created (event, command)
[CENTRAL_APP] Creating system components...
[CENTRAL_APP]   ✓ DeviceRegistry created
[CENTRAL_APP]   ✓ QueueManager created
[CENTRAL_APP]   ✓ CentralSessionManager created
[CENTRAL_APP]   ✓ CentralOrchestrator created
[CENTRAL_APP] Starting system reconciliation...
[CENTRAL_APP] ✓ System reconciliation complete
[CENTRAL_APP] Initializing HTTP services...
[CENTRAL_APP] ✓ HTTP Server started (listening on port 80)
[CENTRAL_APP] ✓ HTTP Client task spawned
[CENTRAL_APP] Spawning background tasks...
[CENTRAL_APP]   ✓ Heartbeat Monitor task spawned (5s cycle)
[CENTRAL_APP]   ✓ Queue Processor task spawned (1s cycle)
[CENTRAL_APP] ========== AMARANTHUS CENTRAL OPERATIONAL ==========
```

### Logs de Operação

```
[DEVICE_REGISTRY] Device edge_001 registered from 192.168.1.100 (fw: 1)
[HTTP_SERVER] Device registered: edge_001
[ORCHESTRATOR] Boot complete: 5 devices pending sync
[SESSION_MANAGER] Session 12345 allocated to phase AB (32000 mA)
[HTTP_CLIENT] Sending START_CHARGING to http://192.168.1.100/start_charging
[ORCHESTRATOR] Event: CHARGE_STARTED for session 12345
[SESSION_MANAGER] Session 12345 confirmed CHARGING
[DEVICE_REGISTRY] Device edge_001 marked OFFLINE after 30s timeout
```

---

## 📈 Limites e Performance

### Limites de Sistema

| Parâmetro | Limite | Unidade |
|-----------|--------|---------|
| Dispositivos simultâneos | 64 | dispositivos |
| Sessões ativas | 64 | sessões |
| Fila de espera | 64 | requisições |
| Fases | 3 | (A, B, C) |
| Corrente por fase | 32 | Amperes |
| Taxa de heartbeat | 5 | segundos |
| Taxa de processamento de fila | 1 | segundo |

### Performance Esperada

| Operação | Latência | Notas |
|----------|----------|-------|
| /register | <10ms | Local, sem I/O |
| /heartbeat | <10ms | Local, sem I/O |
| /start_charging | 50-200ms | Inclui HTTP ao Edge |
| Alocação de fase | <10ms | Cálculo local |
| Persistência (NVS) | 50-100ms | I/O em flash |

---

## 🔄 Ciclo de Desenvolvimento

### Build Local
```bash
idf.py build
```

### Flash em Desenvolvimento
```bash
idf.py -p /dev/ttyUSB0 flash
```

### Monitorar Logs
```bash
idf.py -p /dev/ttyUSB0 monitor
```

### Limpeza
```bash
idf.py fullclean
```

---

## 📝 Licença

Este projeto é parte do **Amaranthus Project**.  
Desenvolvido para estações de carregamento de EV (Veículos Elétricos).

---

## 📞 Suporte e Contribuições

Para questões, bugs ou sugestões, abra uma issue no GitHub.

**Versão**: 1.0.0  
**Data**: 29 de Março de 2026  
**Status**: 🟢 Pronto para Produção

---

## 🎯 Roadmap Futuro

- [ ] Suporte a múltiplas estações (master/slave)
- [ ] MQTT para telemetria
- [ ] Dashboard web em tempo real
- [ ] Predição de demanda (ML)
- [ ] Integração com smart grid
- [ ] Suporte a OCPP (Open Charge Point Protocol)
- [ ] Backup em nuvem de estado
- [ ] Atualização OTA (Over-The-Air)

---

**Fim do README**

*Para mais informações técnicas, consulte `ARCHITECTURE_DIAGRAMS.md` e `SECURITY_FIXES_APPLIED.md`*
