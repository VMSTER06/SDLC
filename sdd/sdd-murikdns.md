# Описание дизайна программного обеспечения

Для **Murik DNS 3.1** — настольного приложения для подбора и подключения DNS-серверов, обеспечивающих доступ к ChatGPT, Claude и другим выбранным сервисам

Версия 0.5

Подготовил Мурачев В. К., гр. 434701

БГУИР, военный факультет, кафедра ЭВМ

01.12.2026

## Оглавление

<!-- TOC -->
* [1. Введение](#1-introduction)
  * [1.1 Назначение документа](#11-document-purpose)
  * [1.2 Область применения](#12-subject-scope)
  * [1.3 Определения, акронимы и сокращения](#13-definitions-acronyms-and-abbreviations)
  * [1.4 Ссылки](#14-references)
  * [1.5 Обзор документа](#15-document-overview)
* [2. Обзор дизайна](#2-design-overview)
  * [2.1 Задачи стейкхолдеров](#21-stakeholder-concerns)
  * [2.2 Выбранные точки зрения](#22-selected-viewpoints)
    * [2.2.1 Контекст](#221-context)
    * [2.2.2 Композиция](#222-composition)
    * [2.2.3 Логическое представление](#223-logical)
    * [2.2.4 Физическое представление](#224-physical)
    * [2.2.5 Структура](#225-structure)
    * [2.2.6 Зависимости](#226-dependency)
    * [2.2.7 Информация](#227-information)
    * [2.2.8 Интерфейс](#228-interface)
    * [2.2.9 Взаимодействие](#229-interaction)
    * [2.2.10 Алгоритм](#2210-algorithm)
    * [2.2.11 Динамика состояний](#2211-state-dynamics)
    * [2.2.12 Параллелизм](#2212-concurrency)
    * [2.2.13 Паттерны](#2213-patterns)
    * [2.2.14 Развёртывание](#2214-deployment)
    * [2.2.15 Ресурсы](#2215-resources)
* [3. Проектные представления](#3-design-views)
* [4. Решения](#4-decisions)
* [5. Приложения](#5-appendixes)
<!-- TOC -->

## История изменений

| Name | Date | Reason For Changes | Version |
|------|------|--------------------|---------|
| Мурачев В. К. | 16.11.2026 | Первая редакция: точки зрения, представления VIEW-01…09, системные требования, ADR-0001…0003, план 0.1 | 0.1 |
| Мурачев В. К. | 17.11.2026 | Раунд 1: приоритеты Заказчика (F-06, F-07, F-09), ADR-0004, план 0.2 на 200 ч | 0.2 |
| Мурачев В. К. | 18.11.2026 | Раунд 2: отменены тема и Windows 10, добавлен F-10 (SYS-FUNC-009, 010), ADR-0005, план 0.3 с Junior | 0.3 |
| Мурачев В. К. | 01.12.2026 | ЛР5: добавлены глоссарий, дополнительные спецификации, UML 2.5 диаграммы (Use Case, Activity, State Machine, Sequence по коду Engine::connect), ADR-0006 и код ядра в project/MurikDNS | 0.4 |
| Мурачев В. К. | 01.12.2026 | ЛР № 6: детализированные диаграммы UML 2.5 (классы, компоненты, развёртывание) в `.puml` и `.png`, ADR-0007…0009 | 0.5 |

---

## 1. Введение {#1-introduction}

### 1.1 Назначение документа {#11-document-purpose}

Документ описывает, **как** устроено ПО Murik DNS, реализующее требования [SRS](../srs/srs-murikdns.md): подсистемы, классы, данные, взаимодействия, развёртывание и принятые решения. Читатели: разработчики (Lead и Junior) — реализуют по представлениям раздела 3; Заказчик — проверяет трассировку требований и план; сопровождающий — находит, где менять код при обновлении профилей.

### 1.2 Область применения {#12-subject-scope}

Проектируется выпуск Murik DNS 3.1 для Windows 11 x64: подбор DNS по задержкам, подключение с сохранением оригинала, откат, работа в трее, автозапуск и восстановление после смены сети, собственные профили и настраиваемый список сервисов (F-10). VPN, прокси и серверная часть не входят (CON-4).

### 1.3 Определения, акронимы и сокращения {#13-definitions-acronyms-and-abbreviations}

| Term | Definition |
|------|------------|
| ADR | Architecture Decision Record — протокол архитектурного решения (MADR) |
| Backup | Сохранённый оригинал адаптера: DNS, DoH, IPv6 |
| DoH | DNS over HTTPS, RFC 8484 |
| Lead / Junior | Ведущий и младший разработчики в плане реализации |
| Priority | Приоритет на английском языке: 10 – Highest … 50 – Minimal |
| SDD | Software Design Description, IEEE 1016-2009 |
| SYS-* | Системное требование: обязательство подсистемы, трассируемое к REQ-* из SRS |

### 1.4 Ссылки {#14-references}

| Документ | Тип |
|----------|-----|
| IEEE 1016-2009. Software Design Descriptions | Нормативная |
| ISO/IEC/IEEE 42010:2011. Architecture description | Нормативная |
| ISO/IEC 25010:2011. Quality models | Справочная |
| MADR 4.0, https://adr.github.io/madr/ | Нормативная |
| SRS Murik DNS: [srs-murikdns.md](../srs/srs-murikdns.md), версия 0.3 | Нормативная |
| Переписка и планы: [correspondence-and-plans.md](correspondence-and-plans.md) | Справочная |
| Глоссарий проекта: [glossary.md](glossary.md) | Нормативная |
| Дополнительные спецификации: [supplementary-specifications.md](supplementary-specifications.md) | Нормативная |
| Спецификация актёров и прецедентов: [uml/usecase-spec.md](uml/usecase-spec.md) | Нормативная |

### 1.5 Обзор документа {#15-document-overview}

Раздел 2 — стейкхолдеры и выбранные точки зрения. Раздел 3 — девять представлений VIEW-01…VIEW-09 и системные требования с приоритетами. Раздел 4 — решения ADR. Раздел 5 — план реализации. Каждое изменение повышает версию и записывается в историю.

---

## 2. Обзор дизайна {#2-design-overview}

### 2.1 Задачи стейкхолдеров {#21-stakeholder-concerns}

| Стейкхолдер | Задачи | Представления |
|-------------|--------|---------------|
| Заказчик (Д. Д. Левшук) | доступ в одно нажатие, безопасный откат, срок и цена | VIEW-01, VIEW-05, раздел 5 |
| Обычный пользователь | понятное состояние, работа в трее | VIEW-01, VIEW-07 |
| Опытный пользователь | таблица серверов, ручной выбор, свои профили и сервисы | VIEW-04, VIEW-06 |
| Разработчики | модули, интерфейсы, потоки, тесты без изменения сети | VIEW-02, VIEW-03, VIEW-08 |
| Сопровождающий | файлы данных, сборка, журнал | VIEW-04, VIEW-09 |

### 2.2 Выбранные точки зрения {#22-selected-viewpoints}

Из 15 точек зрения шаблона для однопользовательского настольного приложения без серверной части выбраны девять (VIEW-01…VIEW-09 в разделе 3); для остальных указана причина, по которой отдельное представление не требуется.

#### 2.2.1 Контекст {#221-context}

**Адресует**: границы системы, акторы, варианты использования ВИ-1…ВИ-7. **Язык**: UML 2.5 (диаграмма прецедентов) и SysML v2 (контекст из SRS). **Применение**: VIEW-01, VIEW-05.

#### 2.2.2 Композиция {#222-composition}

**Адресует**: разбиение на слои и компоненты, размещение функций, интеграция Qt и WinAPI. **Язык**: диаграмма компонентов UML. **Применение**: VIEW-02.

#### 2.2.3 Логическое представление {#223-logical}

**Адресует**: классы ядра, интерфейсы Network и Probe, сущности. **Язык**: диаграмма классов UML. **Применение**: VIEW-03.

#### 2.2.4 Физическое представление {#224-physical}

**Не используется**: специального оборудования нет, ПО работает на одном ПК с любым сетевым адаптером (раздел 3.1.2 SRS).

#### 2.2.5 Структура {#225-structure}

**Адресует**: внутреннюю декомпозицию подсистем `PresentationUI`, `MurikCore` и `WindowsPlatform` с граничными портами, требуемыми/предоставляемыми интерфейсами и коннекторами делегирования. **Язык**: диаграмма компонентов UML 2.5. **Применение**: VIEW-02 (ADR-0008).

#### 2.2.6 Зависимости {#226-dependency}

**Не используется отдельно**: направленные зависимости «использует» показаны стрелками VIEW-02 и VIEW-03; правило — слой представления → ядро → адаптеры (ADR-0001).

#### 2.2.7 Информация {#227-information}

**Адресует**: состав и схема файлов данных, совместимость с версией на C#, целостность. **Язык**: логическая модель данных. **Применение**: VIEW-04.

#### 2.2.8 Интерфейс {#228-interface}

**Не используется отдельно**: внешних API нет; контракты интерфейсов Network и Probe (сигнатуры методов) приведены в VIEW-03, протоколы — в REQ-INT-004.

#### 2.2.9 Взаимодействие {#229-interaction}

**Адресует**: порядок вызовов, обработку ошибки и откат в сценарии ВИ-1. **Язык**: диаграмма последовательности UML. **Применение**: VIEW-05.

#### 2.2.10 Алгоритм {#2210-algorithm}

**Адресует**: критерий доступности и формулу оценки профиля, сложность сортировки. **Язык**: математическая формулировка. **Применение**: VIEW-06.

#### 2.2.11 Динамика состояний {#2211-state-dynamics}

**Адресует**: состояния подключения и автомат Policy, интервалы повторов. **Язык**: диаграмма состояний UML 2.5 (`sdd/uml/03-state.puml`). **Применение**: VIEW-07.

#### 2.2.12 Параллелизм {#2212-concurrency}

**Адресует**: фоновые задачи, параллельные проверки, мьютекс Engine, отмену. **Язык**: описание на естественном языке. **Применение**: VIEW-08.

#### 2.2.13 Паттерны {#2213-patterns}

**Не используется отдельно**: применённые паттерны зафиксированы в решениях — «адаптер» и подмена зависимостей (ADR-0001), атомарная запись (ADR-0002), model/view (ADR-0004).

#### 2.2.14 Развёртывание {#2214-deployment}

**Адресует**: состав переносимой папки, каталог данных, связи с Интернетом. **Язык**: диаграмма развёртывания UML. **Применение**: VIEW-09.

#### 2.2.15 Ресурсы {#2215-resources}

**Не используется отдельно**: ограничения времени, потоков и памяти заданы системными требованиями SYS-PERF-001…003; сетевые ресурсы ограничены CON-5.

---

## 3. Проектные представления {#3-design-views}

- **ID:** VIEW-01-context
- **Title:** Системный контекст
- **Viewpoint:** Context
- **Representation:** приложение взаимодействует с пользователем, сетевыми настройками Windows, Планировщиком заданий, треем, 15 DNS-провайдерами и проверяемыми сервисами; рисунок 2 SRS ([01-context.png](../srs/images/01-context.png)).
- **More Information:** REQ-INT-004, CON-1…CON-6.

- **ID:** VIEW-02-composition
- **Title:** Композиция подсистем
- **Viewpoint:** Composition
- **Representation:** три структурированные подсистемы `«subsystem»` (`PresentationUI`, `MurikCore`, `WindowsPlatform`) с внутренней структурой, портами, предоставляемыми/требуемыми интерфейсами (`IDnsControl`, `IBenchmark`, `IProfileCatalog`, `IPolicyEvents`, `INetwork`, `IProbe`, `IScheduler`), коннекторами сборки (ball-and-socket) и коннекторами делегирования. Исходник UML 2.5: [uml-component-diagram.puml](diagrams/uml-component-diagram.puml).

![VIEW-02 Композиция](diagrams/01-composition.png)
![VIEW-02 Компоненты UML 2.5](diagrams/uml-component-diagram.png)

- **More Information:** ADR-0001, ADR-0008.

- **ID:** VIEW-03-logical
- **Title:** Логическая модель классов
- **Viewpoint:** Logical
- **Representation:** детальная диаграмма классов UML 2.5: `Window`, `ProfileEditor`, `CheckDelegate` наследуют классы Qt (`--|>`); `WindowsNetwork`/`FakeNetwork` и `NativeProbe`/`FakeProbe` реализуют интерфейсы `Network` и `Probe` (`..|>`); `Window` композирует (`*--`) `Engine`, `Benchmarks`, `Policy`, `State`; `Engine` и `Benchmarks` агрегируют (`o--`) `Storage`, `Network`, `Probe`. Отражены видимость (`+`, `-`, `#`), конструкторы `«create»`, статические методы и перечисления. Исходник UML 2.5: [uml-class-diagram.puml](diagrams/uml-class-diagram.puml).

![VIEW-03 Классы](diagrams/02-classes.png)
![VIEW-03 Классы UML 2.5](diagrams/uml-class-diagram.png)

- **More Information:** REQ-MAINT-001, ADR-0001, ADR-0007.

- **ID:** VIEW-04-information
- **Title:** Информационная модель
- **Viewpoint:** Information
- **Representation:** файлы preferences.json, connection-state.json, benchmarks.json, history/ (архив), pending/ (legacy), smartdns-native.log (целевой журнал murik.log в F-09) в %LOCALAPPDATA%\WebShiftDnsSwitcher и ресурс profiles.json; новый файл user-profiles.json (F-10).

![VIEW-04 Данные](diagrams/03-information.png)

- **More Information:** REQ-INT-005, REQ-INST-002, ADR-0002.

- **ID:** VIEW-05-interaction
- **Title:** Сценарий «Подобрать и подключить» и детальная последовательность `Engine::connect`
- **Viewpoint:** Interaction
- **Representation:** На уровне подсистем Window запускает Benchmarks::run в фоне, Probe проверяет профили параллельно, rank выбирает лучший, Engine сохраняет оригинал, применяет профиль и при ошибке откатывает. На уровне реального кода (`project/MurikDNS/core.cpp:398–503`) разработана детальная UML 2.5 диаграмма последовательности `sd Engine::connect` с блоками НАЧАЛО/КОНЕЦ (gate), ограничением `{<= 8000ms}`, фрагментами `opt`/`alt`/`loop` и ссылками `ref restoreAdapter`, а также диаграмма активности ВИ-1 (`07-activity-uml.png`) и диаграмма вариантов использования (`06-usecase-uml.png`).

![VIEW-05 Последовательность (высокоуровневая)](diagrams/04-sequence-connect.png)

![VIEW-05b Последовательность Engine::connect по коду](diagrams/09-sequence-code-uml.png)

![VIEW-05c Варианты использования UML](diagrams/06-usecase-uml.png)

![VIEW-05d Диаграмма активности ВИ-1](diagrams/07-activity-uml.png)

- **More Information:** ВИ-1…ВИ-7 ([usecase-spec.md](uml/usecase-spec.md)), REQ-FUNC-001…005, REQ-REL-001, ADR-0006.

- **ID:** VIEW-06-algorithm
- **Title:** Оценка и ранжирование профилей
- **Viewpoint:** Algorithm
- **Representation:** профиль доступен, если DNS-ответ получен и все проверяемые сервисы ответили по HTTPS. Оценка S = t_DNS + Σ t_серв по сервисам ServiceList + 0,25 · t_ping (мс; без ответа на ping t_ping = 0). Сортировка по S, затем по названию; первые три — «Лучший #1–3». Сложность O(n log n), n ≤ 15 + число своих профилей.
- **More Information:** REQ-FUNC-002-3, REQ-FUNC-017.

- **ID:** VIEW-07-state
- **Title:** Состояния подключения и автомат Policy
- **Viewpoint:** State Dynamics
- **Representation:** состояния Отключено → Подбор → Применение → Подключено → Ожидание сети → Ожидание стабильности → Применение; ошибка применения → Восстановление → Отключено. Policy вычисляет действие None, WaitingNetwork, WaitingStable, Connect или Health по таймеру 3 с (в Window); интервалы повтора 5, 10, 20, 40, 60 с. Модель UML 2.5: [03-state.puml](uml/03-state.puml).

![VIEW-07 Диаграмма состояний UML](diagrams/08-state-uml.png)

- **More Information:** REQ-FUNC-009, REQ-FUNC-010, ADR-0006.

- **ID:** VIEW-08-concurrency
- **Title:** Потоки и синхронизация
- **Viewpoint:** Concurrency
- **Representation:** поток интерфейса Qt; задачи подбора и подключения — QtConcurrent::run с QFutureWatcher; проверки профилей — параллельно в пуле; Engine защищён std::mutex, одновременно выполняется одна операция изменения сети; отмена — общий std::atomic_bool (Cancel).
- **More Information:** REQ-PERF-002, REQ-PERF-003.

- **ID:** VIEW-09-deployment
- **Title:** Развёртывание
- **Viewpoint:** Deployment
- **Representation:** 3D-узел `«device» ПК пользователя (Windows 11 x64)` с `«executionEnvironment» OS Windows 11 / WinAPI + Qt 6 Runtime`, переносимый артефакт `MurikDNS.zip` (`MurikDNS.exe` с манифестом `requireAdministrator` и встроенным ресурсом `profiles.json`, материализующий `«manifest»` компоненты `PresentationUI`, `MurikCore`, `WindowsPlatform`), каталог данных `%LOCALAPPDATA%\WebShiftDnsSwitcher` и каналы связи с внешними узлами (`15 DNS-провайдеров`, `Проверяемые сервисы`). Исходник UML 2.5: [uml-deployment-diagram.puml](diagrams/uml-deployment-diagram.puml).

![VIEW-09 Развёртывание](diagrams/05-deployment.png)
![VIEW-09 Развёртывание UML 2.5](diagrams/uml-deployment-diagram.png)

- **More Information:** REQ-INST-001, REQ-COMP-001, ADR-0009.

### 3.10 Системные функциональные требования

| ID | Подсистема | Системное требование | Трассировка к SRS | Priority |
|----|-----------|----------------------|-------------------|----------|
| SYS-FUNC-001 | Probe / Benchmarks | Сервис Benchmarks параллельно (QtConcurrent) проверяет все неисключённые профили на активном адаптере: DNS-запрос по UDP 53 или DoH, HTTPS GET `/cdn-cgi/trace` к проверяемым сервисам по закреплённому IP, ping; проверка одного профиля ограничена 8 с | REQ-FUNC-001, REQ-INT-004, REQ-PERF-001 | 10 – Highest (Core Value) |
| SYS-FUNC-002 | Probe / Benchmarks | Функция Benchmarks::rank отсеивает недоступные профили и упорядочивает доступные по оценке S = t_DNS + Σ t_серв + 0,25 · t_ping (при равенстве — по названию), отмечая «Лучший #1–3» | REQ-FUNC-002-3, REQ-FUNC-017 | 10 – Highest (Core Value) |
| SYS-FUNC-003 | Engine | Engine::connect под мьютексом сохраняет оригинал адаптера (Backup) в connection-state.json до изменения, записывает IPv4-адреса, шаблон DoH и состояние IPv6, сбрасывает кэш DNS и проверяет результат; при ошибке вызывает restoreAdapter | REQ-FUNC-003, REQ-FUNC-004-2, REQ-FUNC-014, REQ-REL-001 | 15 – Critical (Safety) |
| SYS-FUNC-004 | Engine / Storage | Engine::restore отменяет ожидающую операцию и восстанавливает DNS, DoH и IPv6 из сохранённого оригинала; оригинал отсутствующего адаптера хранится в pending/<guid>.json до его появления | REQ-FUNC-005-2, REQ-REL-002 | 15 – Critical (Safety) |
| SYS-FUNC-005 | Policy | Конечный автомат Policy (None, WaitingNetwork, WaitingStable, Connect, Health) повторяет подключение через 5, 10, 20, 40 и далее 60 с, проверяет подключение каждые 60 с и после смены адаптера ждёт стабильной сети не менее 3 с | REQ-FUNC-009, REQ-FUNC-010 | 20 – High (Background) |
| SYS-FUNC-006 | Platform | Задание автозапуска регистрируется через COM-интерфейс Планировщика заданий Windows с наивысшими правами; при запуске из задания окно не открывается, сохранённый профиль подключается без подбора | REQ-FUNC-011 | 20 – High (Background) |
| SYS-FUNC-007 | Benchmarks / Storage | Результаты подбора сохраняются в benchmarks.json по ключу сети Adapter::networkKey() и показываются при возврате в эту сеть | REQ-FUNC-008 | 25 – High-Medium (Workspace) |
| SYS-FUNC-008 | Core | Каталог профилей загружает 15 профилей из ресурса profiles.json и пользовательские профили из user-profiles.json; профиль с некорректным IPv4-адресом или URL DoH отвергается при загрузке | REQ-INT-005, REQ-REUSE-001, REQ-FUNC-018 | 10 – Highest (Foundation) |
| SYS-FUNC-009 | UI / Core, F-10 | Диалог ProfileEditor добавляет, изменяет и удаляет собственные профили: проверка IPv4 и шаблона DoH, пробная проверка профиля перед сохранением, импорт и экспорт файла профилей | REQ-FUNC-018 | 15 – Critical (User Profiles) |
| SYS-FUNC-010 | Core / UI, F-10 | Список проверяемых сервисов ServiceList (по умолчанию chatgpt.com и claude.ai, не более пяти хостов) хранится в preferences.json и используется Benchmarks при проверке и оценке | REQ-FUNC-017 | 20 – High (Service Coverage) |
| SYS-UI-001 | UI | Окно Window (1140×820, минимум 1040×700) реализует UI-01 и UI-02: состояние, профиль, адрес и режим; таблица QTableWidget (целевой переход на QTableView) с отметкой «Исключить», панель «Вручную» | REQ-INT-001…003, REQ-FUNC-006, REQ-FUNC-007 | 20 – High (Workspace) |
| SYS-UI-002 | UI | Значок QSystemTrayIcon с меню «Открыть», «Отключить DNS», «Выход»; закрытие окна скрывает его в трей; уведомление при автоматических действиях | REQ-FUNC-012, REQ-FUNC-016 | 20 – High (Background) |
| SYS-UI-003 | UI / Platform | Блокировка единственного экземпляра через CreateMutexW (целевой переход на QLocalServer) | REQ-FUNC-015 | 45 – Low-Minimal (Comfort) |

### 3.11 Системные нефункциональные требования

| ID | Подсистема | Системное требование | Трассировка к SRS | Priority |
|----|-----------|----------------------|-------------------|----------|
| SYS-PERF-001 | Performance | Полный подбор 15 профилей — не более 10 с при двух сервисах и не более 14 с при пяти | REQ-PERF-001-2 | 10 – Highest (Core Value) |
| SYS-PERF-002 | Performance | Токен Cancel проверяется между шагами, сокеты прерываются; отмена возвращает управление не более чем за 1,5 с | REQ-PERF-002 | 15 – Critical (Safety) |
| SYS-PERF-003 | Performance | Сетевые операции выполняются в пуле QtConcurrent, поток интерфейса блокируется не более чем на 100 мс | REQ-PERF-003 | 20 – High (Workspace) |
| SYS-SEC-001 | Security | Манифест requireAdministrator; при отказе в UAC процесс завершается без изменения сети | REQ-SEC-001 | 10 – Highest (Foundation) |
| SYS-SEC-002 | Security | Запросы проверки не содержат cookies, учётных данных и заголовков пользователя; изменяются только DNS, DoH, IPv6 и задание автозапуска | REQ-SEC-002, REQ-SEC-004 | 15 – Critical (Safety) |
| SYS-SEC-003 | Security | Архив выпуска собирается из каталога сборки и не содержит файлов %LOCALAPPDATA% | REQ-SEC-003 | 35 – Medium-Low (Delivery) |
| SYS-REL-001 | Reliability | Все JSON-файлы записываются атомарно (Storage::write через ReplaceFileW / целевой QSaveFile); состояние сохраняется до изменения адаптера | REQ-REL-001, REQ-REL-002 | 10 – Highest (Foundation) |
| SYS-REL-002 | Reliability | Разбор DNS-ответа с проверкой границ и ограничением цепочки указателей сжатия; 20 000 случайных пакетов без сбоя | REQ-REL-003 | 30 – Medium (Quality) |
| SYS-OBS-001 | Maintainability | Журнал smartdns-native.log (целевой murik.log в F-09) в каталоге данных: дата, время, операция, текст ошибки; целевая ротация при 1 МБ, 3 файла | REQ-OBS-001 | 35 – Medium-Low (Delivery) |
| SYS-MAINT-001 | Maintainability | Интерфейсы Network и Probe с тестовыми FakeNetwork и FakeProbe; режимы --self-test, --smoke-test, --tray-lifecycle-test | REQ-MAINT-001, REQ-BUILD-002 | 30 – Medium (Quality) |
| SYS-DIST-001 | Portability | Переносимая папка (ZIP) для Windows 11 x64: windeployqt, Licenses/, THIRD-PARTY.txt; сборка Build-Cpp.ps1 без предупреждений; чтение данных версии на C# | REQ-INST-001, REQ-INST-002, REQ-COMP-001, REQ-BUILD-001, REQ-PORT-001-3 | 35 – Medium-Low (Delivery) |

---

## 4. Решения {#4-decisions}

- **ID:** ADR-0001 — [Ядро без Qt Widgets и интерфейсы Network и Probe](../adr/0001-layered-core-with-interfaces.md); принято 16.11.2026.
- **ID:** ADR-0002 — [Хранение в JSON с атомарной записью](../adr/0002-json-storage-atomic-write.md); принято 16.11.2026.
- **ID:** ADR-0003 — [Единый HTTPS-клиент с закреплённым IP для DoH и проверки сервисов](../adr/0003-pinned-https-probe.md); принято 17.11.2026.
- **ID:** ADR-0004 — [Интерфейс на стандартных Qt Widgets, QSS и model/view](../adr/0004-qt-widgets-qss-model-view.md); принято 17.11.2026.
- **ID:** ADR-0005 — [F-10 поверх каталога профилей и подключение Junior](../adr/0005-f10-on-profile-catalog-junior.md); принято 01.12.2026.
- **ID:** ADR-0006 — [Моделирование динамического поведения в UML 2.5 и сквозные связи диаграмм](../adr/0006-uml-dynamic-behavior-modeling.md); принято 01.12.2026.
- **ID:** ADR-0007 — [Механизмы построения диаграммы классов UML 2.5 и выбор типов связей](../adr/0007-uml-class-structure-and-relations.md); принято 01.12.2026.
- **ID:** ADR-0008 — [Механизмы декомпозиции компонентов, портов и коннекторов UML 2.5](../adr/0008-uml-component-interfaces-and-ports.md); принято 01.12.2026.
- **ID:** ADR-0009 — [Физическая архитектура развёртывания, артефакты и отношения материализации](../adr/0009-uml-deployment-artifacts-and-manifestation.md); принято 01.12.2026.

---

## 5. Приложения {#5-appendixes}

### 5.1 План реализации (версия 0.3)

| Итерация | Исполнитель | Задачи | Часы | Стоимость, BYN |
|----------|-------------|--------|------|----------------|
| 1 (23.11–27.11) | Lead (40 BYN/ч) | F-01 Модель и хранилище (20 ч) + F-03a Ранжирование (20 ч) | 40 | 1 600 |
| 2 (30.11–04.12) | Lead (40 BYN/ч) | F-02 Сетевой слой (22 ч) + F-03b HTTPS и DoH (12 ч) + Онбординг (4 ч) | 38 | 1 520 |
| 2 (30.11–04.12) | Junior (15 BYN/ч) | F-09 Журнал, сборка, ZIP (16 ч) + F-08a Каркас self-test (8 ч) | 24 | 360 |
| 3 (07.12–11.12) | Lead (40 BYN/ч) | F-04 Подключение и откат (28 ч) + F-05a Главное окно (12 ч) | 40 | 1 600 |
| 3 (07.12–11.12) | Junior (15 BYN/ч) | F-08b Тесты, fuzz (13 ч) + F-05b Модель таблицы (10 ч) | 23 | 345 |
| 4 (14.12–18.12) | Lead (40 BYN/ч) | F-06a Policy и трей (16 ч) + F-10.1a Проверка профиля (8 ч) + F-10.2a Оценка по сервисам (8 ч) + Код-ревью (3 ч) | 35 | 1 400 |
| 4 (14.12–18.12) | Junior (15 BYN/ч) | F-05b Вкладка «DNS-серверы» (11 ч) + F-10.1b Диалог профиля (13 ч) | 24 | 360 |
| 5 (21.12–25.12) | Lead (40 BYN/ч) | F-06b Автозапуск, уведомления (12 ч) + F-07 Один экземпляр (4 ч) + Код-ревью (3 ч) + Выпуск (2 ч) | 21 | 840 |
| 5 (21.12–25.12) | Junior (15 BYN/ч) | F-10.2b Список сервисов (10 ч) + F-10.3 Импорт/экспорт, тесты (13 ч) | 23 | 345 |
| Итого (версия 0.3) | Lead + Junior | 10 блоков F-01…F-10, финиш 25.12.2026 | 174 + 94 | 8 370 |

![План версии 0.3](images/plan-v03.png)

Переписка с Заказчиком: [correspondence-and-plans.md](correspondence-and-plans.md).
