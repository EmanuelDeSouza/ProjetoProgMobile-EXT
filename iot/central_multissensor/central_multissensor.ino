/*
  CuidaLar · Central multissensor — um ESP32 com presença + porta + temperatura + SOS
  Contrato: docs/SPEC.md 6.3. Para o app e para a API, são 4 dispositivos separados
  (cada um com código de pareamento e credencial MQTT próprios).

  Ligações (ESP32 DevKit V1). Todos os sinais ficam na fileira do 3V3
  (D23 D22 TX0 RX0 D21 D19 D18 D5 TX2 RX2 D4 D2 D15 GND 3V3):
    PIR HC-SR501      VCC→VIN(5V) ou 3V3  GND→GND  OUT→GPIO18 → {"presenca": true|false}
    Reed MC-38        um fio→GPIO19, outro→GND (pull-up interno) → {"contato": "aberto"|"fechado"}
    DHT22 (módulo)    +→3V3  -→GND  OUT→GPIO4                 → {"temperatura": 23.4, "umidade": 55}
    Botão de SOS      um terminal→GPIO15, outro→GND           → .../sos {"emergencia": true}

  Bibliotecas: CuidaLarCore (iot/libraries), WiFiManager, PubSubClient, ArduinoJson,
  DHT sensor library (Adafruit).

  Não quer o SOS nesta placa? Troque USAR_BOTAO_SOS para 0 (o botao_sos.ino continua existindo).
*/
#include <CuidaLarCore.h>
#include <DHT.h>

#define USAR_BOTAO_SOS 1

const int PIN_PIR = 18;
const int PIN_REED = 19;
const int PIN_DHT = 4;
const int PIN_BOTAO = 15;
const int PIN_LED = 2;

CuidaLarPlaca placa;
CuidaLarDispositivo& presenca = placa.adicionar("sensor_presenca");
CuidaLarDispositivo& porta = placa.adicionar("sensor_contato");
CuidaLarDispositivo& clima = placa.adicionar("sensor_temperatura");
#if USAR_BOTAO_SOS
CuidaLarDispositivo& sos = placa.adicionar("botao_sos");
#endif

DHT dht(PIN_DHT, DHT22);

// ---------- Presença ----------
const unsigned long REPETIR_PRESENCA_MS = 5UL * 60UL * 1000UL;  // presença contínua: reafirma a cada 5 min
bool ultimaPresenca = false;
unsigned long ultimoEnvioPresenca = 0;

void publicarPresenca(bool p) {
  if (presenca.publicarEstado(p ? "{\"presenca\":true}" : "{\"presenca\":false}")) ultimoEnvioPresenca = millis();
  Serial.printf("presenca: %s\n", p ? "sim" : "nao");
}

// ---------- Porta ----------
bool ultimoAberto = false;
unsigned long ultimaMudancaPorta = 0;

void publicarPorta(bool aberto) {
  porta.publicarEstado(aberto ? "{\"contato\":\"aberto\"}" : "{\"contato\":\"fechado\"}");
  Serial.printf("contato: %s\n", aberto ? "aberto" : "fechado");
}

// ---------- Temperatura ----------
const unsigned long INTERVALO_TEMP_MS = 60000UL;
const float VARIACAO_PARA_ENVIAR = 0.5;
unsigned long ultimaLeituraTemp = 0;
float ultimaTemp = NAN;

void lerTemperatura(bool forcar) {
  float t = dht.readTemperature();
  float u = dht.readHumidity();
  if (isnan(t) || isnan(u)) {
    Serial.println("DHT22 sem leitura (confira a ligação)");
    return;  // nunca publica valor inventado
  }
  bool mudou = isnan(ultimaTemp) || fabs(t - ultimaTemp) >= VARIACAO_PARA_ENVIAR;
  if (!forcar && !mudou) return;
  char json[64];
  snprintf(json, sizeof(json), "{\"temperatura\":%.1f,\"umidade\":%.0f}", t, u);
  if (clima.publicarEstado(json)) {
    ultimaTemp = t;
    ultimaLeituraTemp = millis();
  }
  Serial.println(json);
}

// ---------- SOS ----------
#if USAR_BOTAO_SOS
const unsigned long SEGURAR_MS = 1000;  // segurar 1 s, como no app (DESIGN.md)
unsigned long pressionadoDesde = 0;
bool sosDisparado = false;
bool sosPendente = false;
#endif

void setup() {
  Serial.begin(115200);
  pinMode(PIN_PIR, INPUT);
  pinMode(PIN_REED, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
#if USAR_BOTAO_SOS
  pinMode(PIN_BOTAO, INPUT_PULLUP);
#endif
  dht.begin();

  presenca.onConectado([]() { publicarPresenca(digitalRead(PIN_PIR) == HIGH); });
  porta.onConectado([]() { publicarPorta(digitalRead(PIN_REED) == HIGH); });
  clima.onConectado([]() { lerTemperatura(true); });

  placa.begin();  // sem pareamento: abre o portal com os 4 códigos e só volta reiniciando
  ultimoAberto = digitalRead(PIN_REED) == HIGH;
}

void loop() {
  placa.loop();

  // Presença
  bool p = digitalRead(PIN_PIR) == HIGH;
  if (p != ultimaPresenca || (p && millis() - ultimoEnvioPresenca > REPETIR_PRESENCA_MS)) {
    ultimaPresenca = p;
    publicarPresenca(p);
  }

  // Porta (debounce de 200 ms)
  bool aberto = digitalRead(PIN_REED) == HIGH;
  if (aberto != ultimoAberto && millis() - ultimaMudancaPorta > 200) {
    ultimaMudancaPorta = millis();
    ultimoAberto = aberto;
    publicarPorta(aberto);
  }

  // Temperatura (DHT22 aguenta 1 leitura a cada 2 s; amostra a cada 5 s)
  static unsigned long ultimaAmostra = 0;
  if (millis() - ultimaAmostra > 5000) {
    ultimaAmostra = millis();
    lerTemperatura(millis() - ultimaLeituraTemp >= INTERVALO_TEMP_MS);
  }

#if USAR_BOTAO_SOS
  bool apertado = digitalRead(PIN_BOTAO) == LOW;
  if (apertado) {
    if (pressionadoDesde == 0) pressionadoDesde = millis();
    if (!sosDisparado && millis() - pressionadoDesde >= SEGURAR_MS) {
      sosDisparado = true;
      sosPendente = true;
      Serial.println("SOS acionado!");
    }
  } else {
    pressionadoDesde = 0;
    sosDisparado = false;
  }
  if (sosPendente) {
    if (sos.publicarSOS()) {
      sosPendente = false;
      for (int i = 0; i < 6; i++) {  // LED pisca: pedido saiu
        digitalWrite(PIN_LED, i % 2);
        delay(150);
      }
      digitalWrite(PIN_LED, LOW);
    } else {
      digitalWrite(PIN_LED, (millis() / 100) % 2);  // pisca rápido: tentando enviar
    }
  }
#endif
}
