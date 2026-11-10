/*
  CuidaLarCore — base comum dos dispositivos CuidaLar (ESP32, Arduino framework).
  Contrato: docs/SPEC.md seção 6.3 (tópicos, payloads e pareamento).

  Uma placa ESP32 pode hospedar VÁRIOS dispositivos (ex.: presença + porta + temperatura + SOS).
  Para o servidor e para o app, cada um continua sendo um dispositivo separado, com código de
  pareamento, usuário MQTT e ACL próprios — a API não sabe (nem precisa saber) que dividem a placa.

  Ciclo de vida:
    1. Algum dispositivo da placa sem credencial → gera um código de 6 dígitos + chave de 32 bytes
       para cada um que falta e abre o portal Wi-Fi "CuidaLar-Setup-XXXX" (os códigos aparecem
       na página do portal e no Serial).
    2. Pessoa informa o Wi-Fi da casa e o endereço do broker → o ESP32 conecta e anuncia cada
       código em cuidalar/pareamento/{codigo}/anuncio (usuário "provisionamento").
    3. Cuidador digita cada código no app → servidor publica a credencial cifrada (AES-256-GCM)
       → o ESP32 decifra e salva. Quando todos estão pareados, reinicia.
    4. Operação normal: uma conexão MQTT por dispositivo (usuário = id, senha = device key),
       heartbeat a cada 60 s.

  Para parear tudo de novo: segure o botão BOOT (GPIO0) por 5 s logo depois de ligar.

  Uso com vários sensores:
      CuidaLarPlaca placa;
      CuidaLarDispositivo& porta = placa.adicionar("sensor_contato");
      CuidaLarDispositivo& clima = placa.adicionar("sensor_temperatura");
      void setup() { placa.begin(); }
      void loop()  { placa.loop(); ... porta.publicarEstado("{\"contato\":\"aberto\"}"); }

  Uso com um sensor só (compatível com os sketches antigos):
      CuidaLar cuidalar("atuador_tomada");
*/
#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <functional>

#include "CuidaLarConfig.h"

#ifndef CUIDALAR_MAX_DISPOSITIVOS
#define CUIDALAR_MAX_DISPOSITIVOS 6
#endif

class CuidaLarPlaca;

/** Um dispositivo lógico (um sensor ou atuador) dentro de uma placa. */
class CuidaLarDispositivo {
 public:
  using ComandoHandler = std::function<void(const char* acao)>;

  CuidaLarDispositivo();

  bool conectado();
  bool pareado() const;
  const char* tipo() const { return _tipo; }

  /** Publica em .../estado (JSON pequeno, ex.: {"contato":"aberto"}). Retido: o painel vê o último. */
  bool publicarEstado(const char* json, bool qos1 = false);

  /** Publica {"emergencia":true} em .../sos (só botao_sos). Retorna true se saiu para o broker. */
  bool publicarSOS();

  /** Só atuadores: recebe "ligar" / "desligar" de .../comando. Confirme publicando o novo estado. */
  void onComando(ComandoHandler h) { _aoComando = h; }

  /** Chamado a cada (re)conexão: bom lugar para publicar o estado atual. */
  void onConectado(std::function<void()> h) { _aoConectar = h; }

 private:
  friend class CuidaLarPlaca;

  CuidaLarPlaca* _placa = nullptr;
  uint8_t _indice = 0;
  const char* _tipo = "";
  WiFiClient _netPlain;
#if CUIDALAR_MQTT_TLS
  WiFiClientSecure _netTls;
#endif
  PubSubClient _mqtt;
  String _residenciaId, _dispositivoId, _deviceKey;
  String _tEstado, _tHeartbeat, _tSos, _tComando;
  unsigned long _ultimoHeartbeat = 0;
  unsigned long _ultimaTentativa = 0;
  ComandoHandler _aoComando;
  std::function<void()> _aoConectar;

  void _iniciar(const String& broker, uint16_t porta);
  bool _precisaReconectar();
  bool _reconectar();
  void _manter();
  void _aoMensagem(char* topic, uint8_t* payload, unsigned int len);
};

/** A placa ESP32: Wi-Fi, portal de configuração, pareamento e laço de todos os dispositivos. */
class CuidaLarPlaca {
 public:
  /** tipo: sensor_presenca | sensor_contato | sensor_temperatura | atuador_tomada | botao_sos */
  CuidaLarDispositivo& adicionar(const char* tipo);

  /** Chame no setup(). Se faltar pareamento, bloqueia no portal/pareamento e reinicia ao terminar. */
  void begin();

  /** Chame em todo loop(): mantém Wi-Fi/MQTT, heartbeat e entrega comandos. */
  void loop();

  /** Apaga credenciais e Wi-Fi e reinicia em modo de pareamento. */
  void esquecer();

  uint8_t quantidade() const { return _n; }

 private:
  CuidaLarDispositivo _disps[CUIDALAR_MAX_DISPOSITIVOS];
  uint8_t _n = 0;
  uint8_t _proximoReconectar = 0;
  String _broker;
  uint16_t _porta = CUIDALAR_MQTT_PORTA_PADRAO;
  Preferences _prefs;

  void _carregar();
  void _checarBotaoReset();
  void _modoPareamento();
  bool _aplicarCredencialCifrada(uint8_t indice, const uint8_t* payload, unsigned int len, const uint8_t chave[32]);
};

/** Atalho para placas com um dispositivo só (API dos sketches originais). */
class CuidaLar {
 public:
  using ComandoHandler = CuidaLarDispositivo::ComandoHandler;
  explicit CuidaLar(const char* tipo) : _d(_placa.adicionar(tipo)) {}
  void begin() { _placa.begin(); }
  void loop() { _placa.loop(); }
  bool conectado() { return _d.conectado(); }
  bool publicarEstado(const char* json, bool qos1 = false) { return _d.publicarEstado(json, qos1); }
  bool publicarSOS() { return _d.publicarSOS(); }
  void onComando(ComandoHandler h) { _d.onComando(h); }
  void onConectado(std::function<void()> h) { _d.onConectado(h); }
  void esquecer() { _placa.esquecer(); }

 private:
  CuidaLarPlaca _placa;  // declarado antes de _d: é construído primeiro
  CuidaLarDispositivo& _d;
};
