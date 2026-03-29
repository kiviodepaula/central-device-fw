# App Emulator - Guia de Uso

Emulador simples do aplicativo mobile para testar o firmware Amaranthus Central.

## ⚡ Quick Start (Windows)

```powershell
# 1. Instalar dependência
pip install requests

# 2. Rodar
python app_emulator.py

# 3. Configurar IP da Central
# Opção 4 no menu → Digite o IP do ESP32
```

## 📋 Pré-requisitos

- Python 3.7+
- `requests` library
- Central Amaranthus rodando e acessível via rede

## 🎮 Menu Principal

```
1. Verificar status dos dispositivos
2. Solicitar carregamento
3. Registrar novo dispositivo
4. Mudar IP da Central
0. Sair
```

---

## 📖 Funcionalidades Detalhadas

### 1️⃣ Verificar Status dos Dispositivos

**O que faz**: Testa conexão com todos os dispositivos registrados  
**Comando HTTP**: `POST /heartbeat`

```
✓ edge_001: ONLINE
✓ edge_002: ONLINE
✗ edge_003: OFFLINE
```

**Uso**: Verifique saúde da rede antes de solicitar carregamento

---

### 2️⃣ Solicitar Carregamento

**O que faz**: Solicita uma sessão de carregamento para um dispositivo

**Passos**:
1. Selecione um dispositivo no menu
2. Digite o ID do usuário (ex: `user_123`)
3. Digite a corrente em amperes (ex: `32.0`)
4. Aguarde confirmação

**Resposta Sucesso**:
```json
{
    "status": "ok",
    "action": "ALLOCATED",
    "session_id": 12345,
    "pair": 1
}
```

**Resposta Fila**:
```json
{
    "status": "ok",
    "action": "QUEUED",
    "position": 3
}
```

**Monitorar**: Após solicitar, o app pergunta se deseja monitorar a sessão (pooling por 60s)

---

### 3️⃣ Registrar Novo Dispositivo

**O que faz**: Simula um novo edge se registrando na central

**Passos**:
1. Digite o ID do dispositivo (ex: `edge_004`)
2. Digite o IP (ex: `192.168.1.104`)
3. Central confirma registro

**Novo dispositivo aparece em**: Status e próximas requisições

---

### 4️⃣ Mudar IP da Central

**O que faz**: Altera o endereço da central para teste em rede diferente

**Formato**: `http://192.168.1.100`  
**Padrão**: `http://192.168.1.100` (ajuste conforme sua rede)

---

## 🔧 Configuração Inicial

### Encontrar IP do ESP32 (Windows)

**Opção 1 - Via Device Manager + Serial Monitor**:
1. Abra **Device Manager** (Win+R → `devmgmt.msc`)
2. Procure por **COM ports** (ex: `CH340 Serial Port (COM3)`)
3. Abra PowerShell naquela pasta
```powershell
idf.py -p COM3 monitor
# Procure por: "Wi-Fi connected to SSID with IP: 192.168.1.XXX"
```

**Opção 2 - Via PowerShell ARP**:
```powershell
arp -a | findstr 192.168
# Procure por novo entry (MAC do ESP32)
```

**Opção 3 - Via Router**:
- Abra: `http://192.168.1.1` (seu gateway)
- Login com credenciais do router
- Procure em **Dispositivos Conectados** ou **DHCP Clients**

### Verificar Conectividade (Windows PowerShell)

```powershell
# Ping
ping 192.168.1.100

# Testar HTTP (PowerShell 7+/Windows 10+)
curl -X POST http://192.168.1.100/heartbeat `
  -H "Content-Type: application/json" `
  -d '{"device_id": "edge_001", "state": 0, "pair": 0, "fault": false}'

# Ou usando Invoke-WebRequest (PowerShell tradicional)
$body = @{
    device_id = "edge_001"
    state = 0
    pair = 0
    fault = $false
} | ConvertTo-Json

Invoke-WebRequest -Uri "http://192.168.1.100/heartbeat" `
  -Method POST `
  -ContentType "application/json" `
  -Body $body
```

---

## 📝 Exemplos de Uso

### Cenário 1: Testar Registro de Dispositivo

```
Menu → 3
ID: edge_test
IP: 192.168.1.50

Resultado: ✓ edge_test registrado
Menu → 1
Resultado: ✓ edge_test: ONLINE
```

### Cenário 2: Solicitar Carregamento

```
Menu → 2
Dispositivo: 1 (edge_001)
Usuário: user_alice
Amplificador: 16.0

Resultado: 
{
    "status": "ok",
    "action": "ALLOCATED",
    "session_id": 42,
    "pair": 1
}

Monitorar: s
# Aguarda 60s monitorando estado
```

### Cenário 3: Testar Fila (Queue Full)

```
Menu → 2
Solicitar carregamento 65+ vezes rapidamente

Esperado: Primeiras ~32 retornam "ALLOCATED"
Próximas retornam: 
{
    "status": "ok",
    "action": "QUEUED",
    "position": X
}

Último retorna: HTTP 503 (fila cheia)
```

---

## 🐛 Troubleshooting

### Erro: "Central não respondeu"

```
❌ Timeout - Central não respondeu
```

**Soluções**:
1. Verificar IP correto (Menu 4)
2. Testar ping: `ping 192.168.1.100`
3. Verificar se ESP32 está ligado
4. Verificar se HTTP Server iniciou (logs no monitor serial)

---

### Erro: "Conexão recusada"

```
❌ Erro: [Errno 111] Connection refused
```

**Soluções**:
1. ESP32 ligado? Verifique serial monitor
2. Firmware tiene problema? Recompile: `idf.py build && idf.py flash`
3. Wi-Fi conectada? Verificar em `idf.py menu config`

---

### Erro: "No address associated with hostname"

```
❌ Erro: [Errno -2] Name or service not known
```

**Solução**: IP inválido ou hostname não resolvido
- Use IP numérico: `http://192.168.1.100` ✓
- Não use: `http://esp32.local` ✗

---

## 📊 Fluxo Típico de Teste

```
1. Ligar ESP32 + monitor serial
2. Rodar app_emulator.py
3. Menu 4 → Digitar IP do ESP32
4. Menu 1 → Verificar devices online
5. Menu 2 → Solicitar carregamento
6. Monitorar X → Ver eventos em serial
7. Menu 1 → Confirmar device em CHARGING
```

---

## ⚙️ Configurações Avançadas

### Editar Dispositivos Padrão (Windows)

Abra `app_emulator.py` com seu editor preferido:

```powershell
# Com VSCode
code app_emulator.py

# Ou com Notepad
notepad app_emulator.py
```

Altere:
```python
DEVICES = ["edge_001", "edge_002", "edge_003"]
```

Para:
```python
DEVICES = ["carregador_a", "carregador_b", "carregador_c", "carregador_d"]
```

---

### Alterar IP Padrão (Windows)

No mesmo arquivo, altere:

```python
CENTRAL_URL = "http://192.168.1.100"
```

Para o IP do seu ESP32.

---

### Aumentar Timeout

Para redes lentas, altere em `app_emulator.py`:

```python
requests.post(..., timeout=5)  # Mudar 5 para 10, 15, etc
```

---

## 🪟 Encontrar COM Port (Windows)

```powershell
# PowerShell: Listar portas COM
[System.IO.Ports.SerialPort]::GetPortNames()

# Resultado esperado:
# COM3
# COM5
```

Use o número que aparecer (ex: `COM3`) no comando `idf.py -p COM3 monitor`

### Alternativa: PuTTY Serial Monitor

1. Download: https://www.putty.org/
2. Abra PuTTY
3. Connection type: **Serial**
4. Serial line: `COM3` (seu port)
5. Speed: `115200`
6. Click **Open**

---

## 🔄 Cenários de Teste Recomendados

### ✅ Teste 1: Saúde Básica
- Conectar 3 devices
- Solicitar carregamento para cada
- Verificar status

**Esperado**: 3 sessões CHARGING, sem erros

---

### ✅ Teste 2: Fila
- Preencher fila com 64+ requisições
- Verificar posição na fila

**Esperado**: Requisições posteriores entra em QUEUED, HTTP 503 após fila cheio

---

### ✅ Teste 3: Timeout de Device
- Dispositivo começa ONLINE
- Desligar dispositivo
- Aguardar 30s (timeout padrão)

**Esperado**: Device marca OFFLINE, fases liberadas

---

### ✅ Teste 4: Múltiplos Usuários
- Solicitar carregamento de múltiplos user_ids
- Cada um em device diferente

**Esperado**: Cada sessão com ID único, sem colisões

---

## 📱 Notas

- App emulator é **síncrono** (bloqueador)
- Para teste de carga real, use ferramentas como `Apache JMeter` ou `locust`
- Este emulator é apenas para validação funcional básica
- Monitor serial mostra logs detalhados da Central

---

## 📞 Suporte (Windows)

Para debug avançado, abra 2 PowerShells lado a lado:

```powershell
# PowerShell 1: App Emulator
cd C:\Users\seu_usuario\OneDrive\Documentos\Projeto Carregador\central-device-fw
python app_emulator.py

# PowerShell 2: Serial Monitor
cd C:\Users\seu_usuario\OneDrive\Documentos\Projeto Carregador\central-device-fw
idf.py -p COM3 monitor
```

**Dica**: Abra com `Win+V` e escolha **Snap layout 50/50**

Compare respostas HTTP com logs internos para diagnóstico.

---

**Versão**: 1.0  
**Última Atualização**: 29 de Março de 2026
