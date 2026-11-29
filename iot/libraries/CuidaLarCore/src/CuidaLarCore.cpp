#include "CuidaLarCore.h"

#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <esp_random.h>
#include <esp_system.h>

// AES-256-GCM da credencial de pareamento.
// Núcleo ESP32 3.x (mbedTLS 3) tem a API legada mbedtls_gcm_*. O núcleo 4.x (ESP-IDF 6, mbedTLS 4 /
// TF-PSA-Crypto) tirou essa API do público: lá o caminho é a PSA (psa_aead_decrypt).
#if __has_include("mbedtls/gcm.h")
#include "mbedtls/gcm.h"
#define CUIDALAR_GCM_LEGADO 1
#else
#include "psa/crypto.h"
#define CUIDALAR_GCM_LEGADO 0
#endif

namespace {

const size_t MAX_CIFRADO = 400;  // bytes da credencial cifrada (JSON pequeno)

const char* NS = "cuidalar";

void hexDe(const uint8_t* bytes, size_t n, char* out) {
  static const char* H = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) {
    out[i * 2] = H[bytes[i] >> 4];
    out[i * 2 + 1] = H[bytes[i] & 0x0f];
  }
  out[n * 2] = '\0';
}

int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

/** Converte hex em bytes. Retorna quantos bytes, ou -1 se inválido/não couber. */
int bytesDe(const char* hex, uint8_t* out, size_t max) {
  size_t len = strlen(hex);
  if (len % 2 != 0 || len / 2 > max) return -1;
  for (size_t i = 0; i < len / 2; i++) {
    int a = nibble(hex[i * 2]);
    int b = nibble(hex[i * 2 + 1]);
    if (a < 0 || b < 0) return -1;
    out[i] = (uint8_t)((a << 4) | b);
  }
  return (int)(len / 2);
}

void aleatorio(uint8_t* buf, size_t n) {
  // Com o rádio Wi-Fi ligado, esp_random() é RNG de hardware.
  for (size_t i = 0; i < n; i += 4) {
    uint32_t r = esp_random();
    for (size_t j = 0; j < 4 && i + j < n; j++) buf[i + j] = (uint8_t)(r >> (8 * j));
  }
}

void piscar(int vezes, int ms) {
  for (int i = 0; i < vezes; i++) {
    digitalWrite(CUIDALAR_PINO_LED, HIGH);
    delay(ms);
    digitalWrite(CUIDALAR_PINO_LED, LOW);
    delay(ms);
  }
}

/** Chave NVS com índice do dispositivo (ex.: "d0"). Máx. 15 caracteres. */
String chave(const char* prefixo, uint8_t i) { return String(prefixo) + String((unsigned)i); }

/** AES-256-GCM sem dados associados. Decifra n bytes (n <= MAX_CIFRADO) em `claro`; true só se a tag confere. */
bool decifrarGcm(const uint8_t chave32[32], const uint8_t iv[12], const uint8_t* cifrado, size_t n,
                 const uint8_t tag[16], uint8_t* claro) {
  if (n == 0 || n > MAX_CIFRADO) return false;
#if CUIDALAR_GCM_LEGADO
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  int r = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, chave32, 256);
  if (r == 0) r = mbedtls_gcm_auth_decrypt(&gcm, n, iv, 12, nullptr, 0, tag, 16, cifrado, claro);
  mbedtls_gcm_free(&gcm);
  return r == 0;
#else
  if (psa_crypto_init() != PSA_SUCCESS) return false;  // pode ser chamada mais de uma vez
  psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&attr, 256);
  psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT);
  psa_set_key_algorithm(&attr, PSA_ALG_GCM);
  mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
  psa_status_t s = psa_import_key(&attr, chave32, 32, &id);
  psa_reset_key_attributes(&attr);
  if (s != PSA_SUCCESS) return false;
  // A PSA espera a tag de 16 bytes logo depois do texto cifrado.
  uint8_t entrada[MAX_CIFRADO + 16];
  memcpy(entrada, cifrado, n);
  memcpy(entrada + n, tag, 16);
  size_t saiu = 0;
  s = psa_aead_decrypt(id, PSA_ALG_GCM, iv, 12, nullptr, 0, entrada, n + 16, claro, n, &saiu);
  psa_destroy_key(id);
  return s == PSA_SUCCESS && saiu == n;
#endif
}

const char* nomeAmigavel(const char* tipo) {
  if (strcmp(tipo, "sensor_presenca") == 0) return "Sensor de presença";
  if (strcmp(tipo, "sensor_contato") == 0) return "Sensor de porta/janela";
  if (strcmp(tipo, "sensor_temperatura") == 0) return "Sensor de temperatura";
  if (strcmp(tipo, "atuador_tomada") == 0) return "Tomada";
  if (strcmp(tipo, "botao_sos") == 0) return "Botão de SOS";
  return tipo;
}

}  // namespace

// =====================================================================
// CuidaLarDispositivo
// =====================================================================

CuidaLarDispositivo::CuidaLarDispositivo() {}

bool CuidaLarDispositivo::pareado() const { return _dispositivoId.length() > 0 && _deviceKey.length() > 0; }

bool CuidaLarDispositivo::conectado() { return _mqtt.connected(); }

void CuidaLarDispositivo::_iniciar(const String& broker, uint16_t porta) {
  String base = "cuidalar/" + _residenciaId + "/" + _dispositivoId;
  _tEstado = base + "/estado";
  _tHeartbeat = base + "/heartbeat";
  _tSos = base + "/sos";
  _tComando = base + "/comando";
#if CUIDALAR_MQTT_TLS
  _netTls.setCACert(CUIDALAR_CA_PEM);
  _mqtt.setClient(_netTls);
#else
  _mqtt.setClient(_netPlain);
#endif
  _mqtt.setBufferSize(1024);
  _mqtt.setKeepAlive(30);
  _mqtt.setSocketTimeout(5);
  _mqtt.setServer(broker.c_str(), porta);
  _mqtt.setCallback([this](char* t, uint8_t* p, unsigned int l) { _aoMensagem(t, p, l); });
}

bool CuidaLarDispositivo::_precisaReconectar() {
  if (_mqtt.connected()) return false;
  return _ultimaTentativa == 0 || millis() - _ultimaTentativa >= 5000;
}

bool CuidaLarDispositivo::_reconectar() {
  _ultimaTentativa = millis();
  if (WiFi.status() != WL_CONNECTED) return false;
  String clientId = "disp-" + _dispositivoId.substring(0, 8);
  Serial.printf("[CuidaLar] %s: conectando ao broker...\n", nomeAmigavel(_tipo));
  if (!_mqtt.connect(clientId.c_str(), _dispositivoId.c_str(), _deviceKey.c_str())) {
    Serial.printf("[CuidaLar] %s: falhou (estado %d). Credencial revogada? Segure BOOT ao ligar para parear de novo.\n",
                  nomeAmigavel(_tipo), _mqtt.state());
    return false;
  }
  Serial.printf("[CuidaLar] %s: conectado.\n", nomeAmigavel(_tipo));
  if (strcmp(_tipo, "atuador_tomada") == 0) _mqtt.subscribe(_tComando.c_str(), 1);
  _mqtt.publish(_tHeartbeat.c_str(), "{}");
  _ultimoHeartbeat = millis();
  if (_aoConectar) _aoConectar();
  return true;
}

void CuidaLarDispositivo::_manter() {
  if (!_mqtt.connected()) return;
  _mqtt.loop();
  if (millis() - _ultimoHeartbeat >= CUIDALAR_HEARTBEAT_MS) {
    _ultimoHeartbeat = millis();
    _mqtt.publish(_tHeartbeat.c_str(), "{}");
  }
}

bool CuidaLarDispositivo::publicarEstado(const char* json, bool qos1) {
  if (!_mqtt.connected()) return false;
  // PubSubClient publica em QoS 0; "qos1" aqui só força uma volta de loop para escoar o envio.
  bool ok = _mqtt.publish(_tEstado.c_str(), json, true);
  if (qos1) _mqtt.loop();
  return ok;
}

bool CuidaLarDispositivo::publicarSOS() {
  if (!_mqtt.connected() && !_reconectar()) return false;
  bool ok = _mqtt.publish(_tSos.c_str(), "{\"emergencia\":true}");
  _mqtt.loop();
  return ok;
}

void CuidaLarDispositivo::_aoMensagem(char* topic, uint8_t* payload, unsigned int len) {
  if (_tComando != topic || !_aoComando) return;
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;
  const char* acao = doc["acao"] | "";
  if (strcmp(acao, "ligar") == 0 || strcmp(acao, "desligar") == 0) _aoComando(acao);
}

// =====================================================================
// CuidaLarPlaca
// =====================================================================

CuidaLarDispositivo& CuidaLarPlaca::adicionar(const char* tipo) {
  if (_n >= CUIDALAR_MAX_DISPOSITIVOS) {
    // Sem espaço: devolve o último (nunca acontece com CUIDALAR_MAX_DISPOSITIVOS adequado).
    return _disps[CUIDALAR_MAX_DISPOSITIVOS - 1];
  }
  CuidaLarDispositivo& d = _disps[_n];
  d._placa = this;
  d._indice = _n;
  d._tipo = tipo;
  _n++;
  return d;
}

void CuidaLarPlaca::begin() {
  pinMode(CUIDALAR_PINO_LED, OUTPUT);
  pinMode(CUIDALAR_PINO_RESET, INPUT_PULLUP);
  _checarBotaoReset();
  _carregar();

  bool faltaParear = false;
  for (uint8_t i = 0; i < _n; i++) faltaParear = faltaParear || !_disps[i].pareado();
  if (faltaParear) {
    _modoPareamento();  // só volta reiniciando o ESP32
    return;
  }

  for (uint8_t i = 0; i < _n; i++) {
    Serial.printf("[CuidaLar] %s pareado: %s\n", nomeAmigavel(_disps[i]._tipo), _disps[i]._dispositivoId.c_str());
    _disps[i]._iniciar(_broker, _porta);
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin();  // usa o Wi-Fi salvo pelo portal
}

void CuidaLarPlaca::loop() {
  // No máximo UMA tentativa de reconexão por volta: o loop do sketch (ex.: botão de SOS) continua ágil.
  for (uint8_t k = 0; k < _n; k++) {
    uint8_t i = (_proximoReconectar + k) % _n;
    if (_disps[i].pareado() && _disps[i]._precisaReconectar()) {
      _disps[i]._reconectar();
      _proximoReconectar = (i + 1) % _n;
      break;
    }
  }
  for (uint8_t i = 0; i < _n; i++) _disps[i]._manter();
}

void CuidaLarPlaca::esquecer() {
  _prefs.begin(NS, false);
  _prefs.clear();
  _prefs.end();
  WiFiManager wm;
  wm.resetSettings();
  Serial.println("[CuidaLar] credenciais apagadas. Reiniciando em modo de pareamento.");
  delay(500);
  ESP.restart();
}

void CuidaLarPlaca::_carregar() {
  _prefs.begin(NS, true);
  _broker = _prefs.getString("broker", "");
  _porta = _prefs.getUShort("porta", CUIDALAR_MQTT_PORTA_PADRAO);
  for (uint8_t i = 0; i < _n; i++) {
    CuidaLarDispositivo& d = _disps[i];
    // Credencial só vale se foi gravada para o mesmo tipo nesta posição (sketch mudou → pareia de novo).
    String tipoSalvo = _prefs.getString(chave("t", i).c_str(), "");
    if (tipoSalvo != d._tipo) continue;
    d._residenciaId = _prefs.getString(chave("r", i).c_str(), "");
    d._dispositivoId = _prefs.getString(chave("d", i).c_str(), "");
    d._deviceKey = _prefs.getString(chave("k", i).c_str(), "");
  }
  _prefs.end();
}

void CuidaLarPlaca::_checarBotaoReset() {
  // Segurar BOOT por 5 s logo após ligar → esquece tudo e volta ao pareamento.
  if (digitalRead(CUIDALAR_PINO_RESET) != LOW) return;
  Serial.println("[CuidaLar] botão BOOT pressionado: segure 5 s para parear de novo...");
  unsigned long inicio = millis();
  while (digitalRead(CUIDALAR_PINO_RESET) == LOW) {
    digitalWrite(CUIDALAR_PINO_LED, (millis() / 100) % 2);
    if (millis() - inicio > 5000) {
      digitalWrite(CUIDALAR_PINO_LED, HIGH);
      esquecer();
    }
    delay(10);
  }
  digitalWrite(CUIDALAR_PINO_LED, LOW);
}

void CuidaLarPlaca::_modoPareamento() {
  WiFi.mode(WIFI_AP_STA);  // rádio ligado: esp_random() passa a ser RNG de hardware
  delay(200);

  // Um código + uma chave para cada dispositivo que ainda não tem credencial.
  struct Pendente {
    uint8_t indice;
    char codigo[7];
    uint8_t chave[32];
    String tAnuncio, tCred, anuncio;
    bool pronto;
  };
  Pendente pend[CUIDALAR_MAX_DISPOSITIVOS];
  uint8_t np = 0;
  for (uint8_t i = 0; i < _n; i++) {
    if (_disps[i].pareado()) continue;
    Pendente& p = pend[np];
    p.indice = i;
    p.pronto = false;
    aleatorio(p.chave, sizeof(p.chave));
    bool repetido;
    do {  // códigos distintos dentro da mesma placa
      snprintf(p.codigo, sizeof(p.codigo), "%06lu", (unsigned long)(esp_random() % 900000UL + 100000UL));
      repetido = false;
      for (uint8_t j = 0; j < np; j++) repetido = repetido || strcmp(pend[j].codigo, p.codigo) == 0;
    } while (repetido);
    char chaveHex[65];
    hexDe(p.chave, sizeof(p.chave), chaveHex);
    p.tAnuncio = String("cuidalar/pareamento/") + p.codigo + "/anuncio";
    p.tCred = String("cuidalar/pareamento/") + p.codigo + "/credenciais";
    p.anuncio = String("{\"tipo\":\"") + _disps[i]._tipo + "\",\"chave\":\"" + chaveHex + "\"}";
    np++;
  }

  Serial.println();
  Serial.println("==============================================");
  Serial.println("  CuidaLar · CÓDIGOS DE PAREAMENTO");
  for (uint8_t j = 0; j < np; j++) {
    Serial.printf("  %-24s %s\n", nomeAmigavel(_disps[pend[j].indice]._tipo), pend[j].codigo);
  }
  Serial.println("  1) Conecte o celular na rede CuidaLar-Setup");
  Serial.println("  2) Informe o Wi-Fi da casa e o servidor");
  Serial.println("  3) No app: Parear dispositivo, um código por vez,");
  Serial.println("     escolhendo o MESMO tipo listado ao lado do código");
  Serial.println("==============================================");

  // ---------- 1. Portal Wi-Fi (os códigos aparecem na própria página) ----------
  static char html[1200];
  int pos = snprintf(html, sizeof(html),
                     "<div style='font-size:18px;margin:12px 0'><b>Códigos de pareamento</b><br>"
                     "<small>No app, use cada código com o tipo indicado.</small><table style='margin-top:8px'>");
  for (uint8_t j = 0; j < np && pos < (int)sizeof(html); j++) {
    pos += snprintf(html + pos, sizeof(html) - pos,
                    "<tr><td style='padding-right:12px'>%s</td>"
                    "<td><b style='font-size:28px;letter-spacing:4px'>%s</b></td></tr>",
                    nomeAmigavel(_disps[pend[j].indice]._tipo), pend[j].codigo);
  }
  if (pos < (int)sizeof(html)) {
    snprintf(html + pos, sizeof(html) - pos,
             "</table></div><p>Anote os códigos. Depois de salvar, digite-os no app CuidaLar em até 10 minutos.</p>");
  }

  WiFiManager wm;
  wm.setTitle("CuidaLar");
  wm.setConfigPortalTimeout(CUIDALAR_PORTAL_TIMEOUT_S);
  WiFiManagerParameter pCodigos(html);
  char portaPadrao[6];
  snprintf(portaPadrao, sizeof(portaPadrao), "%u", _porta);
  WiFiManagerParameter pBroker("broker", "Endereço do servidor (IP do computador)", _broker.c_str(), 63);
  WiFiManagerParameter pPorta("porta", "Porta MQTT", portaPadrao, 5);
  wm.addParameter(&pCodigos);
  wm.addParameter(&pBroker);
  wm.addParameter(&pPorta);

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char ap[32];
  snprintf(ap, sizeof(ap), "CuidaLar-Setup-%02X%02X", mac[4], mac[5]);
  if (!wm.startConfigPortal(ap)) {
    Serial.println("[CuidaLar] portal expirou sem configuração. Reiniciando.");
    ESP.restart();
  }

  _broker = String(pBroker.getValue());
  _broker.trim();
  long porta = String(pPorta.getValue()).toInt();
  _porta = (porta > 0 && porta < 65536) ? (uint16_t)porta : CUIDALAR_MQTT_PORTA_PADRAO;
  _prefs.begin(NS, false);
  _prefs.putString("broker", _broker);
  _prefs.putUShort("porta", _porta);
  _prefs.end();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);

  // ---------- 2. Anúncio e espera das credenciais ----------
  WiFiClient net;
  PubSubClient mqtt(net);
  mqtt.setBufferSize(1024);
  mqtt.setServer(_broker.c_str(), _porta);
  uint8_t faltam = np;
  mqtt.setCallback([&](char* t, uint8_t* payload, unsigned int l) {
    if (l == 0) return;
    for (uint8_t j = 0; j < np; j++) {
      if (pend[j].pronto || pend[j].tCred != t) continue;
      if (_aplicarCredencialCifrada(pend[j].indice, payload, l, pend[j].chave)) {
        pend[j].pronto = true;
        faltam--;
        Serial.printf("[CuidaLar] %s pareado! Faltam %u.\n", nomeAmigavel(_disps[pend[j].indice]._tipo), faltam);
        piscar(3, 80);
      }
    }
  });

  unsigned long inicio = millis();
  unsigned long ultimoAnuncio = 0;
  String clientId = String("setup-") + pend[0].codigo;
  while (faltam > 0) {
    if (millis() - inicio > CUIDALAR_VALIDADE_CODIGO_MS) {
      Serial.println("[CuidaLar] códigos expiraram (10 min). Os já pareados ficam salvos; reiniciando com códigos novos.");
      ESP.restart();
    }
    if (WiFi.status() != WL_CONNECTED) {
      piscar(1, 300);
      continue;
    }
    if (!mqtt.connected()) {
      if (mqtt.connect(clientId.c_str(), CUIDALAR_PROVISIONAMENTO_USUARIO, CUIDALAR_PROVISIONAMENTO_SENHA)) {
        for (uint8_t j = 0; j < np; j++) mqtt.subscribe(pend[j].tCred.c_str(), 1);
        ultimoAnuncio = 0;
      } else {
        Serial.printf("[CuidaLar] não conectou ao broker %s:%u (estado %d)\n", _broker.c_str(), _porta, mqtt.state());
        piscar(3, 150);
        delay(2000);
        continue;
      }
    }
    if (ultimoAnuncio == 0 || millis() - ultimoAnuncio > CUIDALAR_ANUNCIO_MS) {
      for (uint8_t j = 0; j < np; j++) {
        if (pend[j].pronto) continue;
        mqtt.publish(pend[j].tAnuncio.c_str(), pend[j].anuncio.c_str());
        Serial.printf("[CuidaLar] aguardando: %-24s %s\n", nomeAmigavel(_disps[pend[j].indice]._tipo), pend[j].codigo);
      }
      ultimoAnuncio = millis();
    }
    mqtt.loop();
    digitalWrite(CUIDALAR_PINO_LED, (millis() / 500) % 2);  // pisca devagar: esperando o app
    delay(20);
  }

  mqtt.disconnect();
  Serial.println("[CuidaLar] todos pareados! Reiniciando em modo normal.");
  piscar(5, 80);
  ESP.restart();
}

bool CuidaLarPlaca::_aplicarCredencialCifrada(uint8_t indice, const uint8_t* payload, unsigned int len,
                                              const uint8_t chave32[32]) {
  JsonDocument msg;
  if (deserializeJson(msg, payload, len)) return false;
  const char* ivHex = msg["iv"] | "";
  const char* dadosHex = msg["dados"] | "";
  const char* tagHex = msg["tag"] | "";

  uint8_t iv[12], tag[16], cifrado[MAX_CIFRADO], claro[MAX_CIFRADO + 1];
  if (bytesDe(ivHex, iv, sizeof(iv)) != 12 || bytesDe(tagHex, tag, sizeof(tag)) != 16) return false;
  int n = bytesDe(dadosHex, cifrado, sizeof(cifrado));
  if (n <= 0) return false;

  if (!decifrarGcm(chave32, iv, cifrado, (size_t)n, tag, claro)) {
    Serial.println("[CuidaLar] credencial não decifrou (não é para este dispositivo).");
    return false;
  }
  claro[n] = '\0';

  JsonDocument cred;
  if (deserializeJson(cred, (const char*)claro)) return false;
  const char* res = cred["residenciaId"] | "";
  const char* disp = cred["dispositivoId"] | "";
  const char* key = cred["deviceKey"] | "";
  if (!*res || !*disp || !*key) return false;

  _prefs.begin(NS, false);
  _prefs.putString(chave("t", indice).c_str(), _disps[indice]._tipo);
  _prefs.putString(chave("r", indice).c_str(), res);
  _prefs.putString(chave("d", indice).c_str(), disp);
  _prefs.putString(chave("k", indice).c_str(), key);
  _prefs.end();
  _disps[indice]._residenciaId = res;
  _disps[indice]._dispositivoId = disp;
  _disps[indice]._deviceKey = key;
  return true;
}
