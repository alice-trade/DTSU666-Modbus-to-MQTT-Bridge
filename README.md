# DTSU666 Modbus-to-MQTT Bridge

Легковесный и надежный демон на языке C для опроса трехфазных счетчиков электроэнергии **DTSU666** по протоколу **Modbus (RTU / TCP)** с последующей публикацией метрик в **MQTT** и поддержкой автоматического обнаружения (**Home Assistant MQTT Discovery**).

---

## Основные возможности

- **Поддержка Modbus TCP и Modbus RTU (Serial/RS485):** универсальный DSN-формат подключения.
- **Настраиваемый интервал опроса:** через переменную `POLL_INTERVAL` с мгновенной реакцией на сигналы остановки (`SIGINT`/`SIGTERM`).
- **Home Assistant MQTT Discovery:** автоконфигурация 24 сенсоров (напряжение, ток, мощность, коэффициенты мощности, частота, импорт/экспорт энергии) с группировкой в единое устройство.
- **Контроль доступности (Availability / LWT):** статус доступности устройства в Home Assistant через топик `<base_topic>/state` (`online`/`offline`).
- **Автоматический реконнект к MQTT:** восстановление связи при перезагрузке брокера или разрыве сети без падения процесса.
- **Таймауты Modbus:** защита от блокировок сокетов при зависании шлюза или шины RS485.
- **Низкое потребление ресурсов:** чистый C, минимальный footprint по памяти и CPU (подходит для OpenWrt-роутеров, одноплатников Rockchip/Allwinner/Raspberry Pi).

---

## Собираемые метрики

| Группа | Метрики | Топик MQTT | Единицы |
|---|---|---|---|
| **Фазовые напряжения** | $U_a, U_b, U_c$ | `<base_topic>/voltage/phase` | В (V) |
| **Линейные напряжения** | $U_{ab}, U_{bc}, U_{ca}$ | `<base_topic>/voltage/line` | В (V) |
| **Ток по фазам** | $I_a, I_b, I_c$ | `<base_topic>/current` | А (A) |
| **Активная мощность** | Общая ($P_t$), по фазам ($P_a, P_b, P_c$) | `<base_topic>/power/active` | Вт (W) |
| **Реактивная мощность** | Общая ($Q_t$), по фазам ($Q_a, Q_b, Q_c$) | `<base_topic>/power/reactive` | Вт (W) |
| **Коэффициент мощности (PF)** | Общий ($PF_t$), по фазам ($PF_a, PF_b, PF_c$) | `<base_topic>/power/factor` | — |
| **Энергия** | Импорт ($ImpEp$), Экспорт ($ExpEp$) | `<base_topic>/power/total` | кВт·ч (kWh) |
| **Качество сети** | Частота ($Freq$), Demand Pt ($DmPt$) | `<base_topic>/quality` | Гц (Hz) / Вт |

---

## Зависимости

Для сборки требуются библиотеки `libmodbus` и `libpaho-mqtt3c`.

### Установка в Debian / Ubuntu / Armbian:

```bash
sudo apt-get update
sudo apt-get install -y build-essential pkg-config libmodbus-dev libpaho-mqtt-dev
```

## Сборка

```bash
git clone https://github.com/alice-trade/DTSU666-Modbus-to-MQTT-Bridge.git
cd DTSU666-Modbus-to-MQTT-Bridge
make
```

## Конфигурация (Переменные окружения)

### Настройка демона выполняется через переменные окружения:

| Переменная | Описание | По умолчанию | Пример |
|---|---|---|---|
| MODBUS_DSN | Адрес подключения Modbus (TCP или Serial/RS485) | 192.168.0.1:502 | /dev/ttyUSB0:9600:8N1 или 192.168.1.1:502 |
| MODBUS_SLAVE_ID | Modbus Slave ID (адрес счетчика в шине) | 2 | 1 |
| POLL_INTERVAL | Интервал опроса счетчика в секундах | 5 | 2 |
| MQTT_HOST | Адрес MQTT-брокера | tcp://127.0.0.1:1883 | tcp://192.168.0.1:1883 |
| MQTT_USER | Логин к MQTT-брокеру (опционально) | не задан | homeassistant |
| MQTT_PASS | Пароль к MQTT-брокеру (опционально) | не задан | secret |
| BASE_TOPIC | Базовый топик для публикации данных | meter | meter |
| DISCOVERY_TOPIC | Префикс MQTT Discovery для Home Assistant | homeassistant | homeassistant |

## Установка в качестве сервиса Systemd

```bash
sudo cp meter /usr/local/bin/dtsu666-meter
sudo cp dtsu666-meter.service /etc/systemd/system
sudo systemctl daemon-reload
sudo systemctl enable dtsu666-meter.service
sudo systemctl start dtsu666-meter.service
```

