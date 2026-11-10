# CuidaLar · Firmware (ESP32)

Contrato com o servidor: [`docs/SPEC.md` seção 6.3](../docs/SPEC.md) (tópicos, payloads e pareamento). Mudou payload → mudou contrato: atualize a seção 6.3 no mesmo commit.

## Montagem recomendada: 2 placas

Um ESP32 pode hospedar vários dispositivos. Para o app e para a API eles continuam separados (cada um com código de pareamento, usuário MQTT e ACL próprios), então nada muda no servidor.

| Placa | Sketch | Dispositivos |
|---|---|---|
| **Central** (baixa tensão) | `central_multissensor/` | presença + porta/janela + temperatura + botão de SOS |
| **Tomada** (220 V, caixa fechada) | `atuador_tomada/` | relé |

A tomada fica numa placa própria por segurança: é a única parte ligada na rede elétrica.

Os sketches de um dispositivo só (`sensor_presenca/`, `sensor_contato/`, `sensor_temperatura/`, `botao_sos/`) continuam valendo para quem quiser cada sensor num lugar diferente da casa.

## Estrutura

```
iot/
├── libraries/CuidaLarCore/   biblioteca comum: portal Wi-Fi, pareamento, MQTT, heartbeat
├── central_multissensor/     presença + porta + temperatura + SOS num ESP32 só  ← recomendado
├── atuador_tomada/           relé no GPIO23              ← {"acao": "ligar"|"desligar"}  → {"tomada": "ligada"|"desligada"}
├── sensor_presenca/          PIR no GPIO13              → {"presenca": true|false}
├── sensor_contato/           reed switch no GPIO14       → {"contato": "aberto"|"fechado"}
├── sensor_temperatura/       DHT22 no GPIO4              → {"temperatura": 23.4, "umidade": 55}
└── botao_sos/                botão no GPIO15 (segurar 1 s) → .../sos {"emergencia": true}
```

## Ligações

**Central multissensor** (ESP32 DevKit V1, 30 pinos):

| Componente | Ligação |
|---|---|
| PIR HC-SR501 | VCC → **VIN (5V)** · GND → GND · OUT → **GPIO13** |
| Sensor de porta MC-38 (reed) | um fio → **GPIO14** · outro fio → GND (sem resistor: usa pull-up interno) |
| DHT22 (módulo) | + → **3V3** · − → GND · OUT → **GPIO4** (se for o sensor solto, sem placa: resistor de 10k entre OUT e 3V3) |
| Botão de SOS (pulsador NA) | um terminal → **GPIO15** · outro → GND |

**Tomada** (ESP32 próprio):

| Componente | Ligação |
|---|---|
| Módulo relé 3,3V | VCC → **3V3** · GND → GND · IN → **GPIO23** · jumper do módulo em **High** |
| Carga (abajur) | fase da rede passa pelo COM/NA do relé |

Se o relé funcionar invertido (liga quando deveria desligar), troque `RELE_ATIVO_EM_HIGH` para `false` no sketch.

⚠️ A parte de 220 V (relé, tomada, HLK-PM01) deve ser montada em caixa fechada, por quem tem experiência em elétrica ou com supervisão.

## Preparar o Arduino IDE

1. Placas: instale **esp32 by Espressif Systems** (Gerenciador de Placas).
2. Bibliotecas (Gerenciador de Bibliotecas): **WiFiManager** (tzapu), **PubSubClient** (Nick O'Leary), **ArduinoJson** (v7) e **DHT sensor library** (Adafruit).
3. Aponte o *Sketchbook location* (Arquivo → Preferências) para esta pasta `iot/`. Assim o IDE enxerga `libraries/CuidaLarCore` sem copiar nada. Se preferir, copie `libraries/CuidaLarCore` para `Documentos/Arduino/libraries/`.
4. Abra o sketch, escolha a placa *ESP32 Dev Module* e grave.

Credencial de provisionamento: `libraries/CuidaLarCore/src/CuidaLarConfig.h` (`CUIDALAR_PROVISIONAMENTO_*`) tem de bater com `MQTT_PROVISIONING_*` do `api/.env`. Nenhuma device key vai no código: cada dispositivo recebe a sua no pareamento.

## Pareamento (RF-07)

1. Ligue o ESP32 novo. Ele gera **um código de 6 dígitos para cada dispositivo** da placa (a central gera 4) e abre a rede Wi-Fi **`CuidaLar-Setup-XXXX`** (LED piscando).
2. Conecte o celular nessa rede. A página que abre lista os **códigos com o tipo de cada um** e pede:
   - o Wi-Fi da casa (nome e senha),
   - o **endereço do servidor** (IP do computador que roda o `docker compose`, ex.: `192.168.0.10`) e a **porta MQTT** (1883, ou a que estiver em `MQTT_PORT` no `.env` da raiz — ex.: 1884).
3. Salve. O ESP32 entra no Wi-Fi da casa e **anuncia os códigos** ao servidor.
4. No app do cuidador: **+ Parear**, um código por vez, escolhendo o **mesmo tipo** que aparece ao lado do código, um nome e o cômodo. Prazo: 10 minutos.
5. A cada pareamento o LED pisca 3 vezes. Quando todos estiverem pareados, a placa reinicia já online.

Se o prazo acabar com algum código sem parear, os que já foram pareados ficam salvos e a placa reabre o portal só com códigos novos para os que faltam.

Para parear de novo do zero (trocou de casa, de Wi-Fi ou de servidor): **segure o botão BOOT por 5 s logo depois de ligar**. Os dispositivos antigos continuam no painel como offline.

O Monitor Serial (115200) mostra os códigos e o andamento — útil para depurar.

## Segurança (RNF-07)

- O broker não aceita conexão anônima. Cada dispositivo só publica nos próprios tópicos e só assina o próprio `.../comando` (ACL criada pela API no Mosquitto *dynamic security*). Numa placa com vários dispositivos, cada um abre sua própria conexão MQTT com sua própria credencial.
- O usuário `provisionamento` (compartilhado, gravado no firmware) só consegue anunciar um código e receber credenciais cifradas — não lê nem publica telemetria.
- **TLS em produção**: gere os certificados com `mosquitto/gerar-certificados.sh <ip-ou-host>`, descomente o listener 8883 em `mosquitto/config/mosquitto.conf`, compile o firmware com `#define CUIDALAR_MQTT_TLS 1` e cole `mosquitto/certs/ca.crt` em `CUIDALAR_CA_PEM` (`CuidaLarConfig.h`).

## Sem hardware

`cd api && bun run iot:simulate` simula todos os dispositivos do banco. `bun run iot:simulate -- --parear sensor_contato` faz o fluxo de pareamento (anuncia, espera o app, decifra a credencial) sem ESP32.

## Lista de compras

Ver [`MATERIAIS.md`](MATERIAIS.md).
