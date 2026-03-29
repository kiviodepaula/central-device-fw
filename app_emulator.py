#!/usr/bin/env python3
"""
Simple App Emulator - Comunica com Amaranthus Central
Requisita carregamento e monitora status dos dispositivos
"""

import requests
import json
import time
from datetime import datetime

# Configuração
CENTRAL_URL = "http://192.168.1.100"  # Mudar para IP real do ESP32
DEVICES = ["edge_001", "edge_002", "edge_003"]


def log(msg):
    """Log com timestamp"""
    print(f"[{datetime.now().strftime('%H:%M:%S')}] {msg}")


def get_device_status():
    """Obtém status de todos os dispositivos (simula pooling)"""
    print("\n" + "="*50)
    print("STATUS DOS DISPOSITIVOS")
    print("="*50)
    for device_id in DEVICES:
        try:
            resp = requests.post(
                f"{CENTRAL_URL}/heartbeat",
                json={"device_id": device_id, "state": 0, "pair": 0, "fault": False},
                timeout=2
            )
            if resp.status_code == 200:
                log(f"✓ {device_id}: ONLINE")
            else:
                log(f"✗ {device_id}: OFFLINE")
        except:
            log(f"✗ {device_id}: ERRO DE CONEXÃO")


def request_charging():
    """Solicita carregamento para um dispositivo"""
    print("\n" + "="*50)
    print("SOLICITAR CARREGAMENTO")
    print("="*50)
    
    print("\nDispositivos disponíveis:")
    for i, device_id in enumerate(DEVICES, 1):
        print(f"  {i}. {device_id}")
    
    try:
        choice = int(input("\nEscolha um dispositivo (número): "))
        if 1 <= choice <= len(DEVICES):
            device_id = DEVICES[choice - 1]
        else:
            log("Opção inválida")
            return
    except:
        log("Entrada inválida")
        return
    
    user_id = input("ID do usuário (ex: user_123): ").strip() or "user_default"
    amps = input("Corrente solicitada em amperes (ex: 32.0): ").strip() or "32.0"
    
    try:
        resp = requests.post(
            f"{CENTRAL_URL}/start_charging",
            json={
                "device_id": device_id,
                "user_id": user_id,
                "requested_amps": float(amps)
            },
            timeout=5
        )
        
        if resp.status_code == 200:
            data = resp.json()
            log(f"✓ Requisição aceita")
            print(f"  Resposta: {json.dumps(data, indent=2)}")
            return data.get("session_id")
        elif resp.status_code == 503:
            log("✗ Servidor ocupado - fila cheia")
        else:
            log(f"✗ Erro {resp.status_code}: {resp.text}")
    except requests.exceptions.Timeout:
        log("✗ Timeout - Central não respondeu")
    except Exception as e:
        log(f"✗ Erro: {e}")


def monitor_session(session_id):
    """Monitora uma sessão (simula pooling)"""
    if not session_id:
        return
    
    print("\n" + "="*50)
    print(f"MONITORANDO SESSÃO {session_id}")
    print("="*50)
    print("(Pressione Ctrl+C para sair)\n")
    
    try:
        for i in range(12):  # 60 segundos total (5s por ciclo)
            log(f"Ciclo {i+1}/12 - Aguardando mudança de estado...")
            time.sleep(5)
    except KeyboardInterrupt:
        log("Monitoramento interrompido")


def register_device():
    """Registra um novo dispositivo (simular edge)"""
    print("\n" + "="*50)
    print("REGISTRAR NOVO DISPOSITIVO")
    print("="*50)
    
    device_id = input("ID do dispositivo (ex: edge_004): ").strip() or "edge_new"
    ip = input("IP do dispositivo (ex: 192.168.1.104): ").strip() or "192.168.1.104"
    
    try:
        resp = requests.post(
            f"{CENTRAL_URL}/register",
            json={"device_id": device_id, "ip": ip, "fw_version": 1},
            timeout=5
        )
        
        if resp.status_code == 200:
            log(f"✓ {device_id} registrado com sucesso")
            DEVICES.append(device_id)
        else:
            log(f"✗ Erro {resp.status_code}: {resp.text}")
    except Exception as e:
        log(f"✗ Erro: {e}")


def main_menu():
    """Menu principal"""
    while True:
        print("\n" + "="*50)
        print("AMARANTHUS - APP EMULADOR")
        print("="*50)
        print("1. Verificar status dos dispositivos")
        print("2. Solicitar carregamento")
        print("3. Registrar novo dispositivo")
        print("4. Mudar IP da Central (agora: {})".format(CENTRAL_URL))
        print("0. Sair")
        print("="*50)
        
        choice = input("Escolha uma opção: ").strip()
        
        if choice == "1":
            get_device_status()
        elif choice == "2":
            session_id = request_charging()
            if session_id:
                ans = input("\nMonitorar sessão? (s/n): ").lower()
                if ans == "s":
                    monitor_session(session_id)
        elif choice == "3":
            register_device()
        elif choice == "4":
            new_url = input("Novo IP (ex: http://192.168.1.100): ").strip()
            if new_url:
                globals()["CENTRAL_URL"] = new_url
                log(f"IP alterado para {new_url}")
        elif choice == "0":
            log("Saindo...")
            break
        else:
            log("Opção inválida")


if __name__ == "__main__":
    log(f"Conectando à Central em {CENTRAL_URL}")
    main_menu()
