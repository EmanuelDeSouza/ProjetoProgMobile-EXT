# CuidaLar · Lista de materiais (montagem com 2 placas)

Preços no Pix da [UsinaInfo](https://www.usinainfo.com.br), conferidos em 10/11/2026. Confirme estoque no carrinho.

## Essencial

| Item | Qtd | Onde vai | Preço Pix (un.) | Link |
|---|---|---|---|---|
| ESP32 DevKit V1, 30 pinos, USB-C (CP2102) | 2 | Central + tomada | R$ 68,17 | [link](https://www.usinainfo.com.br/esp32/esp32-wifi-e-bluetooth-com-usb-c-30-pinos-e-cp2102-9114.html) |
| Sensor de presença PIR HC-SR501 | 1 | Central (GPIO18) | R$ 12,48 | [link](https://www.usinainfo.com.br/sensor-de-movimento/sensor-pir-de-movimento-hc-sr501-100-3-a-7m-2634.html) |
| Sensor magnético MC-38 (sobrepor, NA) | 1 | Central (GPIO19) | R$ 13,08 | [link](https://www.usinainfo.com.br/outros-sensores/sensor-magnetico-na-de-sobrepor-com-fios-2510.html) |
| Módulo DHT22 / AM2302 | 1 | Central (GPIO4) | R$ 22,69 | [link](https://www.usinainfo.com.br/sensor-de-umidade/modulo-sensor-de-umidade-e-temperatura-am2302-dht22-40-a-80c-4613.html) |
| Pulsador 16mm R13-507 vermelho (NA, sem trava) | 1 | Central, SOS (GPIO15) | R$ 5,83 | [link](https://www.usinainfo.com.br/interruptores-e-pulsadores/interruptor-pulsador-16mm-r13-507-6a-vermelho-6152.html) |
| Módulo relé 3,3V 10A, 1 canal, com optoacoplador | 1 | Tomada (GPIO23) | R$ 16,30 | [link](https://www.usinainfo.com.br/rele-arduino/modulo-rele-3v-10a-1-canal-com-optoacoplador-para-esp32-5997.html) |
| Protoboard 830 pontos | 2 | Uma para cada placa | R$ 11,36 | [link](https://www.usinainfo.com.br/protoboard/protoboard-830-pontos-para-montagem-de-projetos-3733.html) |
| Jumpers macho-macho (65 un.) | 1 | Ligações na protoboard | R$ 14,67 | [link](https://www.usinainfo.com.br/jumper/jumpers-para-protoboard-kit-com-65-conectores-macho-macho-1374.html) |
| Jumpers macho-fêmea 10cm (40 un.) | 1 | Ligar sensores ao ESP32 | R$ 9,75 | [link](https://www.usinainfo.com.br/jumper/jumper-para-protoboard-macho-femea-10cm-kit-com-40-pecas-8040.html) |
| Carregador USB 2A com cabo USB-C | 2 | Alimentar cada ESP32 (opcional: dá para usar o USB do notebook) | R$ 29,07 | [link](https://www.usinainfo.com.br/fonte-chaveada-usb-e-p4/carregador-fonte-usb-2a-com-cabo-usb-c-para-arduino-e-esp32-8591.html) |

**Subtotal: ~R$ 312** (ou **~R$ 254** sem os carregadores).

O sensor magnético de sobrepor estava indisponível até 17/11. Alternativas: [de embutir](https://www.usinainfo.com.br/outros-sensores/sensor-magnetico-na-de-embutir-com-fios-sm09na-2509.html) (R$ 16,77) ou [módulo reed switch](https://www.usinainfo.com.br/outros-sensores/modulo-sensor-magnetico-3104.html).

## Acabamento (opcional)

| Item | Qtd | Onde vai | Preço Pix (un.) | Link |
|---|---|---|---|---|
| Caixa Patola PB-114 (55×97×148 mm) | 2 | Central e tomada | R$ 39,62 | [link](https://www.usinainfo.com.br/caixas-patola/caixa-patola-case-para-montagem-55-x-97-x-148-mm-pb-114-3880.html) |
| Mini fonte HLK-PM01 (220V → 5V) | 1 | Tomada ligada direto na rede, sem carregador | R$ 28,45 | [link](https://www.usinainfo.com.br/mini-fonte-pci/mini-fonte-hi-link-5vdc-06a-3w-hlk-pm01-100-240vac-4491.html) |
| Plugue macho 3 pinos 10A | 1 | Cabo de força da tomada | ver no site | [link](https://www.usinainfo.com.br/materiais-eletricos/tomada-macho-3-pinos-10a-250v-margirius--3079.html) |

**Total com acabamento: ~R$ 420.**

Em loja de material elétrico: 1 tomada fêmea de sobrepor 10A (2P+T) e 1,5 m de cabo PP 2×1,5 mm.

## Já ter em mãos

- Cabo USB-C **de dados** para gravar o firmware (o de celular costuma servir).
- Ferro de solda, ou bornes/conectores, para fixar os fios dentro das caixas.

## Notas

- Relé de **3,3V**: o ESP32 não aciona com segurança o relé de 5V comum. Jumper do módulo em **High**.
- PIR alimentado pelo **VIN (5V)**; a saída dele é 3,3V, segura para o ESP32.
- O pulsador precisa ser **sem trava**: o firmware espera apertar, segurar 1 s e soltar.
- A parte de 220 V deve ser montada em caixa fechada e com supervisão.
