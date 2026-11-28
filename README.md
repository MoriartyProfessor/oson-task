# mini-wallet

HTTP-сервис кошельков на C++17. Хранит кошельки в PostgreSQL, умеет пополнять их и переводить деньги между ними. Все суммы целые, в тийинах.

Стек: CMake, Boost.Beast/Asio, libpq, RapidJSON, spdlog, GTest.

## Запуск через Docker

Нужны только Docker и Docker Compose.

```bash
docker compose up --build
```

Поднимутся PostgreSQL и сам сервис. Схема из `schema.sql` применится сама при первом старте базы. Сервис слушает порт `8080`.

Проверить, что всё работает:

```bash
curl -X POST localhost:8080/wallets -H 'Content-Type: application/json' -d '{"owner":"998901234567"}'
```

Остановить и удалить данные базы:

```bash
docker compose down -v
```

## Сборка без Docker

Нужны пакеты (Ubuntu 24.04):

```bash
sudo apt install build-essential cmake libboost-dev libpq-dev libspdlog-dev rapidjson-dev
```

Сборка:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build -j
```

Для запуска нужна PostgreSQL со схемой из `schema.sql`. Адрес базы передаётся через переменную окружения:

```bash
MINI_WALLET_DB_URL=postgresql://wallet:wallet@localhost:5432/wallet ./build/mini_wallet
```

## Настройки

Всё задаётся переменными окружения:

| Переменная | По умолчанию | Что это |
| --- | --- | --- |
| `MINI_WALLET_DB_URL` | — (обязательна) | Строка подключения к PostgreSQL |
| `MINI_WALLET_PORT` | `8080` | Порт HTTP |
| `MINI_WALLET_DB_POOL_SIZE` | `8` | Сколько соединений в пуле |
| `MINI_WALLET_DB_ACQUIRE_TIMEOUT_MS` | `2000` | Сколько ждать свободное соединение |
| `MINI_WALLET_IO_THREADS` | `1` | Сколько потоков обслуживают сеть |
| `MINI_WALLET_LOG_LEVEL` | `info` | `trace`, `debug`, `info`, `warning`, `error`, `critical`, `off` |
| `MINI_WALLET_LOG_FILE` | — | Писать лог в файл вместо консоли |

## API

| Метод | Путь | Что делает |
| --- | --- | --- |
| POST | `/wallets` | Создать кошелёк: `{"owner": "998901234567"}` |
| GET | `/wallets/{id}` | Баланс кошелька |
| POST | `/wallets/{id}/topup` | Пополнить: `{"amount": 150000}` |
| GET | `/wallets/{id}/history?limit=&offset=` | История операций |
| POST | `/transfers` | Перевод: `{"from": "...", "to": "...", "amount": 50000}`, можно с заголовком `Idempotency-Key` |

## Тесты

Unit-тесты. Скрипт сам поднимает временную PostgreSQL в Docker, запускает все тесты и убирает контейнер:

```bash
tests/unit/run.sh
```

Интеграционные тесты идут против уже запущенного сервиса (например, после `docker compose up`):

```bash
python3 tests/integration/requests.py
```

```bash
python3 tests/integration/concurrency.py --workers 16 --transfers 1000
```

`requests.py` проверяет коды ответов на разные запросы, в том числе на ошибки. `concurrency.py` гоняет параллельные переводы A↔B и проверяет, что сумма балансов не изменилась.

Адрес сервиса можно поменять через `--base-url`.

## Что сделано

Часть 1:

- [x] Code review в `REVIEW.md`

Уровень A:

- [x] Создание кошелька, баланс, пополнение, перевод
- [x] Суммы только целые, в тийинах
- [x] Баланс не уходит в минус
- [x] Понятные HTTP-коды и JSON с ошибкой
- [x] Схема БД в `schema.sql`
- [x] Инструкция по сборке и запуску

Уровень B:

- [x] История операций с пагинацией
- [x] `Idempotency-Key` для переводов
- [x] Unit-тесты на GTest
- [x] `docker-compose.yml` с сервисом и PostgreSQL

Уровень C:

- [x] Параллельные переводы без гонок и deadlock-ов, есть скрипт проверки
- [x] Пул соединений, запросы к БД не блокируют сетевые потоки
- [x] Логирование
- [x] Graceful shutdown
- [x] Конфигурация из переменных окружения
- [ ] Раздел про компромиссы и что сделать иначе в продакшене
