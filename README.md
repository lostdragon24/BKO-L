<div align="center">

# 🖥️ База Компьютеров Организации 2 (БКО-2)

**Кроссплатформенная система учёта оргтехники, заявок, картриджей и кабельных соединений для предприятий и организаций.**

![Version](https://img.shields.io/badge/version-2.0.0.b.2-orange?style=flat-square)
![Status](https://img.shields.io/badge/status-beta-yellow?style=flat-square)
[![License](https://img.shields.io/badge/license-GNU%20GPL%20v2-blue?style=flat-square)](LICENSE)
![C++](https://img.shields.io/badge/C%2B%2B-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Qt](https://img.shields.io/badge/Qt-%3E%3D%206.8.2-41CD52?style=flat-square&logo=qt&logoColor=white)
![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20Windows-lightgrey?style=flat-square)

[О проекте](#-о-проекте) • [Возможности](#-что-работает-на-данный-момент) • [Требования и ОС](#-системные-требования-и-совместимость) • [Обзор модулей](#-работа-с-программой) • [Миграция](#-миграция-с-бко-для-windows) • [FAQ](#-частые-вопросы-faq)

</div>

---

## 📖 О проекте

**БКО-2** — вторая бета-версия (`2.0.0.b.2`) программы для комплексной инвентаризации и сопровождения IT-инфраструктуры на предприятиях.

### Учитываемые категории оборудования:
* 💻 Компьютеры и АРМ
* 🖨️ Принтеры, МФУ и копировальные аппараты
* 📠 Сканеры и мониторы
* 🔋 Источники бесперебойного питания (ИБП)
* 🌐 Сетевые устройства
* 🧩 **Любые другие типы оборудования** — настраиваются пользователем через встроенные справочники

### Основные модули:
1. **Учёт оргтехники** — ведение парка устройств и их состава.
2. **Учёт заявок и ремонтов** — фиксация обращений и обслуживания.
3. **Склад и учёт картриджей** — объединённый модуль с историей выдачи и возврата.
4. **Кабельный журнал** — структура подключений и СКС.
5. **Отчёты** — формирование и вывод печатных форм.

---

## ✅ Что работает на данный момент

* 📥 **Импорт и обновление из AIDA64 (Everest)** — поддерживается загрузка отчётов; для Linux в комплекте предусмотрен Python-скрипт, собирающий данные о железе в совместимом формате.
* 🔄 **Миграция данных из классической БКО** — загрузка через дамп базы данных (работает в базовом режиме, возможны шероховатости).
* 🗂️ **Интерактивное дерево техники** — удобное перемещение оборудования между подразделениями/кабинетами с помощью **Drag & Drop**.
* 🔌 **Управление периферией АРМ** — быстрое отделение периферийных устройств от рабочего места и их обратное присоединение.
* 📦 **Складской учёт с привязкой к технике** — выдача расходников/картриджей со склада напрямую в конкретное устройство и возврат обратно с сохранением полной истории.
* 🛠️ **Учёт заявок и справочники** — полноценная работа с заявками на ремонт и гибкая настройка справочников.
* 🖨️ **Печатные формы** — генерация отчётной документации.

---

## ⚙️ Системные требования и совместимость

### Минимальные требования
* **Linux** с установленным **Qt версии не ниже 6.8.2**
* **Windows 10 / 11**

### Тестируемые платформы

| Операционная система | Статус тестирования |
| :--- | :---: |
| **Ред ОС 8** | ✅ Протестировано |
| **Ubuntu 26.04** | ✅ Протестировано |
| **Debian 14** | ✅ Протестировано |
| **MS Windows 10–11** | ✅ Протестировано |

---

## 🖥️ Работа с программой

### Авторизация и базы данных
* **Поддерживаемые СУБД:** `SQLite` (из коробки) и `MySQL` (экспериментальная поддержка). В будущем планируется добавление `PostgreSQL`.
* **Первый запуск:** база данных создаётся автоматически и наполняется тестовыми записями для ознакомления.
* **Безопасность:** пароль от базы данных надёжно сохраняется в системном хранилище секретов (Keyring / Credential Manager).

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/login.png" alt="Окно входа в БКО-2" width="600">
</div>

---

### 📦 Модуль «Учёт оргтехники»

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet.png" alt="Учёт оргтехники 1" width="49%">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet2.png" alt="Учёт оргтехники 2" width="49%">
  <br>
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet3.png" alt="Учёт оргтехники 3" width="49%">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet4.png" alt="Учёт оргтехники 4" width="49%">
  <br>
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet5.png" alt="Учёт оргтехники 5" width="49%">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet6.png" alt="Учёт оргтехники 6" width="49%">
  <br>
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/uchet7.png" alt="Учёт оргтехники 7" width="49%">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/screen_cr.png" alt="Карточка устройства" width="49%">
</div>

---

### 📚 Справочники

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/sprav1.png" alt="Справочники 1" width="49%">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/sparav2.png" alt="Справочники 2" width="49%">
</div>

---

### 🔌 Кабельный журнал

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/network.png" alt="Кабельный журнал" width="80%">
</div>

---

### 🛠️ Учёт заявок и ремонтов

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/service.png" alt="Учёт заявок и ремонтов" width="80%">
</div>

---

### ⚙️ Настройки и управление пользователями

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/settings1.png" alt="Настройки" width="80%">
  <br>
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/user_add.png" alt="Добавление пользователя 1" width="49%">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/user_add2.png" alt="Добавление пользователя 2" width="49%">
</div>

---

### 📊 Отчёты

<div align="center">
  <img src="https://raw.githubusercontent.com/lostdragon24/BKO-L/refs/heads/main/DOC/reports.png" alt="Модуль отчётов" width="80%">
</div>

---

## 🔄 Миграция с БКО для Windows

Перенос данных из старой версии возможен двумя способами:
1. Через готовый **дамп MySQL**.
2. С помощью утилиты **mdbtools** (конвертация из MS Access `.mdb`).

### Скрипт экспорта базы `.mdb` в SQL-дамп
```bash
for t in \$(mdb-tables -1 basekomp.mdb); do
  echo "-- Table: \$t" >> data.sql
  mdb-export -I mysql basekomp.mdb "\$t" >> data.sql
done

cat schema.sql data.sql > full_database.sql
```

---

## ❓ Частые вопросы (FAQ)

<details>
<summary><b>Будет ли дописана программа?</b></summary>
<br>
Не знаю. Если хватит сил и терпения…
</details>

<details>
<summary><b>На чём пишется проект и почему выбран Qt?</b></summary>
<br>
Программа пишется на <b>C++</b> в среде <b>Qt Creator</b>. Выбор сделан в пользу Qt, так как мне нравится этот фреймворк (в отличие от GTK).
</details>

<details>
<summary><b>Где находится исходный код?</b></summary>
<br>
Исходные коды доступны прямо в репозитории, в директории <a href="src"><code>src/</code></a>.
</details>

---

## 📄 Лицензия

Проект распространяется под лицензией **GNU GPL v2**. Подробности приведены в файле [LICENSE](LICENSE).
