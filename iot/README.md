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
| PIR HC-SR501 | VCC → **VIN (5V)** ou **3V3** · GND → GND · OUT → **GPIO18** |
| Sensor de porta MC-38 (reed) | um fio → **GPIO19** · outro fio → GND (sem resistor: usa pull-up interno) |
| DHT22 (módulo) | + → **3V3** · − → GND · OUT → **GPIO4** (se for o sensor solto, sem placa: resistor de 10k entre OUT e 3V3) |
| Botão de SOS (pulsador NA) | um terminal → **GPIO15** · outro → GND |

Todos os sinais da central ficam na fileira do **3V3** (`D23 D22 TX0 RX0 D21 D19 D18 D5 TX2 RX2 D4 D2 D15 GND 3V3`), então basta acesso a esse lado da placa. O HC-SR501 é especificado para 5 V (VIN, na outra fileira); a maioria funciona também em 3V3 — se o PIR não detectar ou disparar sozinho em 3V3, leve só o VCC dele para o VIN.

**Tomada** (ESP32 próprio):

| Componente | Ligação |
|---|---|
| Módulo relé 3,3V | VCC → **3V3** · GND → GND · IN → **GPIO23** · jumper do módulo em **High** |
| Carga (abajur) | fase da rede passa pelo COM/NA do relé |

Se o relé funcionar invertido (liga quando deveria desligar), troque `RELE_ATIVO_EM_HIGH` para `false` no sketch.

⚠️ A parte de 220 V (relé, tomada, HLK-PM01) deve ser montada em caixa fechada, por quem tem experiência em elétrica ou com supervisão.

## Preparar o Arduino IDE 2

Siga nesta ordem. O sketchbook vem primeiro porque é nele que o IDE instala as bibliotecas: se você trocar o sketchbook depois, as bibliotecas instaladas antes somem para o IDE.

1. **Sketchbook e URL de placas.** Arquivo → Preferências:
   - *Localização do sketchbook*: a pasta `iot/` deste repo (ex.: `C:\cl\cuidalar\iot`). Assim o IDE enxerga `libraries/CuidaLarCore` sem copiar nada.
   - *URLs adicionais do Gerenciador de Placas*: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
   - OK, depois **feche e abra o IDE**.
2. **Placa.** No Gerenciador de Placas, busque `esp32` e instale **esp32 by Espressif Systems**. Cuidado para não instalar o *Arduino ESP32 Boards*, que é outro pacote. No menu de versões, escolha **3.3.13**. O download é grande e leva alguns minutos.
   - O 4.0.0 também compila: a CuidaLarCore detecta o mbedTLS 4 e decifra a credencial pela API PSA. Esse caminho ainda não foi testado numa placa, então fique no 3.3.13 até alguém parear com o 4.x.
3. **Bibliotecas.** No Gerenciador de Bibliotecas, instale estas e confira o autor, porque há forks com o mesmo nome:

   | Buscar | Autor | Versão testada |
   |---|---|---|
   | WiFiManager | tzapu | 2.0.17 |
   | PubSubClient | Nick O'Leary | 2.8 |
   | ArduinoJson | Benoit Blanchon | 7.4.3 |
   | DHT sensor library | Adafruit | 1.4.7 (quando perguntar, **Instalar tudo**: traz a Adafruit Unified Sensor) |

   Elas vão para `iot/libraries/`, ao lado da `CuidaLarCore`. O `.gitignore` ignora tudo ali menos a `CuidaLarCore`. Não procure a CuidaLarCore no gerenciador: ela já está na pasta.
4. **Abrir.** Arquivo → Sketchbook → `central_multissensor` (ou `atuador_tomada`).
5. **Ferramentas:**

   | Opção | Valor |
   |---|---|
   | Placa | esp32 → **ESP32 Dev Module** |
   | Porta | `COMx` (no Gerenciador de Dispositivos do Windows: *Silicon Labs CP210x*) |
   | Upload Speed | 921600 (se a gravação falhar, use 115200) |
   | Erase All Flash Before Sketch Upload | **Disabled**. Com *Enabled*, toda gravação apaga o pareamento |
   | Partition Scheme | Default 4MB with spiffs (os sketches ocupam 80–84%) |

   O resto fica no padrão.
6. **Verificar** (✓) e **Carregar** (→). Se travar em `Connecting....____`, segure **BOOT** até aparecer `Writing at 0x...`.
7. **Monitor Serial** a **115200** e aperte **EN** (reset) na placa para ver os códigos de pareamento desde o início.

Compilação conferida com arduino-cli 1.6.0 (ESP32 Dev Module): os 6 sketches compilam no núcleo 3.3.13 e no 4.0.0, com as versões de biblioteca da tabela.

### Problemas comuns

| Sintoma | O que fazer |
|---|---|
| Nenhuma porta COM aparece | Cabo só de carga (causa mais comum): use um cabo USB-C de dados. Se mesmo assim não aparecer, instale o driver *CP210x Universal Windows Driver* da Silicon Labs |
| `CuidaLarCore.h: No such file or directory` | O sketchbook não é a pasta `iot/`, ou o IDE não foi reaberto depois de trocar |
| `mbedtls/gcm.h: No such file or directory` | CuidaLarCore antiga com núcleo 4.x: atualize o repo ou volte o núcleo para 3.3.13 |
| `Adafruit_Sensor.h: No such file or directory` | Instale a *Adafruit Unified Sensor* |
| `Wrong boot mode detected` ou `Connecting....____` | Segure BOOT durante a gravação |
| Gravação cai no meio (`timed out`) | Upload Speed 115200 |
| `Sketch too big` | Partition Scheme → *Minimal SPIFFS (1.9MB APP with OTA/128KB SPIFFS)* |
| Monitor Serial mostra caracteres estranhos | Velocidade do monitor em 115200 |
| `Brownout detector was triggered` em loop | A porta USB não dá corrente suficiente: troque de porta ou de cabo, ou use o carregador |
| `não conectou ao broker ... (estado -2)` | IP ou porta errados no portal, `docker compose` parado, ou firewall bloqueando a porta MQTT |
| `não conectou ao broker ... (estado 4 ou 5)` | Usuário ou senha de provisionamento diferentes de `api/.env` (veja abaixo) |
| O portal não mostra os códigos | Toque em **Configure WiFi**: os códigos aparecem nessa página |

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
