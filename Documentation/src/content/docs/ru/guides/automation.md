---
title: "Automation — управление движком извне"
description: "Управление запущенным движком извне: протокол, команды, клиент Python, MCP и тесты сценариев."
---

Automation позволяет внешней программе управлять запущенным движком: выполнять консольные команды игры,
ждать состояний игры и строк лога, ставить симуляцию на паузу и шагать по кадрам, делать снимки кадра.
На этом строятся автоматические тесты сценариев (в том числе сетевых, с несколькими процессами),
скрипты на Python и MCP-сервер для ИИ-ассистентов.

## Включение

Движок запускается с опцией `--automation-port <порт>`, `0` — любой свободный порт:

```
SREngine.exe Game/.srproject --run-scene Game/Scenes/Main.scene --automation-port 0 --no-system-input --mute
```

| Опция | Что делает |
|---|---|
| `--automation-port <порт>` | Включает сервер на `127.0.0.1` |
| `--automation-file <путь>` | Куда записать файл обнаружения (по умолчанию `<временная папка>/SREngine-Automation/<pid>.json`) |
| `--no-system-input` | Окно не забирает фокус, клавиатура, мышь и колесо ОС не читаются, курсор не захватывается: движком управляет только виртуальный ввод, пользователь может работать в других окнах |
| `--mute` | Вывод звука беззвучный. Сами звуки играют как обычно, их видно в `audio.sources` |

Временная папка — `TEMP`, `TMP`, `TMPDIR` или `/tmp`, она одна в любом режиме (редактор, собранная игра). Файл:

```json
{"protocol": 2, "pid": 1234, "port": 51234, "token": "…", "mode": "editor", "headless": false, "project": "…"}
```

Клиент подключается к порту и первым запросом представляется токеном из этого файла (`rpc.hello`).
При выходе движок удаляет файл; файлы упавших процессов клиент Python удаляет сам. Лог собирается с создания
движка, поэтому ошибки инициализации тоже видны клиенту.

## Протокол

TCP, каждое сообщение — JSON в кодировке UTF-8 с заголовком длины (как в Debug Adapter Protocol):

```
Content-Length: 61\r\n
\r\n
{"jsonrpc":"2.0","id":1,"method":"engine.info","params":{}}
```

Запросы и ответы — в формате JSON-RPC 2.0: ответ несет тот же `id` и `result` либо `error {code, message}`.
Запрос без `id` — уведомление, ответа на него нет. Коды ошибок: `-32700` неверный JSON, `-32600` неверный запрос,
`-32601` нет такой команды, `-32603` внутренняя ошибка, `-32000` команда не выполнена, `-32001` истек таймаут,
`-32002` нет авторизации, `-32800` вызов отменен (`rpc.cancel`). Строки движка не в UTF-8 (например, тексты ошибок
системы) пишутся как есть: клиент должен разбирать ответ, заменяя такие байты.

Команды выполняются в потоке движка между кадрами (после обновления сцены), поэтому видят согласованное
состояние. Долгие команды (ожидания, снимок, шаги) отвечают, когда условие выполнится; у них есть параметр
`timeout` в секундах, а вызов можно отменить: `rpc.cancel {id}`. Запросы одного соединения можно отправлять,
не дожидаясь ответов. Клиент, который 1 с не читает ответы или накопил их больше 64 МБ, отключается.

Соединение отвечает за то, что поменяло: при его закрытии движок отпускает клавиши, зажатые им через `down`.
Пауза, скорость (`time.speed`), масштаб игрового времени (`time.timescale`), настройки графики (`render.settings.set`)
и макросы шейдеров (`render.macro`) общие: значение, бывшее до первого
изменения через Automation, возвращается, когда закроется последнее соединение, которое их меняло. Пауза,
поставленная не через Automation (кнопкой редактора), не снимается.

События приходят сообщениями без `id` с `"method": "event"` после подписки `events.subscribe`:
строки лога (`type: "log"`), флаги игры (`type: "flag"`) и события скриптов (`type: "script"`).

## Команды

Полный список с параметрами возвращает `rpc.describe`.

| Команда | Что делает |
|---|---|
| `rpc.hello {token}` | Авторизация, обязательна первой |
| `rpc.describe` | Список команд |
| `rpc.cancel {id}` | Отменить отложенный вызов этого соединения |
| `engine.info` | pid, режим, проект, сцена, кадр, пауза, FPS |
| `engine.quit` | Закрыть приложение |
| `events.subscribe {log, script}` | `log`: `none`/`errors`/`warnings`/`all`; `script`: флаги и события игры |
| `log.read {since, level, contains, limit}` | Строки лога после номера `since` (хранятся последние 4096) |
| `log.stats` | Ошибки (с assert), assert, ошибки скриптов и предупреждения с запуска процесса, номер последней строки |
| `log.mark {text}` | Метка в логе; возвращает номер, после которого ждать или читать |
| `wait.frames {count}` | Дождаться кадров |
| `wait.seconds {seconds}` | Дождаться реального времени |
| `wait.flag {name, value, timeout}` | Дождаться флага игры |
| `wait.log {contains, since, level, timeout}` | Дождаться строки лога |
| `flags.list`, `flags.clear {name}` | Флаги игры |
| `time.info` | Пауза, оставшиеся шаги, скорость, игровое время, масштаб, длительность шага |
| `time.pause`, `time.resume` | Пауза обновления сцены (кадры и отрисовка идут); `resume` отменяет оставшиеся шаги |
| `time.step {steps}` | Пауза и ровно N фиксированных шагов симуляции, по одному за кадр (кадровые обновления в такие кадры получают длительность шага); ответ — когда выполнены, ошибка — если сцена не запущена или не симулируется |
| `time.speed {value}`, `time.timescale {value}` | Скорость симуляции движка; масштаб игрового времени (`GameClock`) |
| `console.execute {line, timeout}` | Выполнить строку консоли игры и вернуть вывод |
| `wait.idle {frames, timeout}` | Дождаться, пока несколько кадров подряд нет асинхронной загрузки (текстуры, шрифты, меши, звуки) |
| `capture.screenshot {path, waitIdle, idleFrames, idleTimeout, timeout}` | Сохранить кадр главной камеры в PNG (в редакторе — вид сцены); сначала ждет конца загрузки, `idle: false` в ответе — не дождался |
| `scene.tree {id\|path, depth, components}` | Дерево объектов сцены: id, имя, флаги, компоненты, дети |
| `scene.find {name, component, limit}` | Объекты по точному имени и/или типу компонента (или классу скрипта) |
| `object.get {id\|path}` | Путь, флаги, глобальные позиция и поворот, компоненты |
| `property.list {id\|path, component}` | Свойства объекта, его `Transform` или компонента со значениями |
| `property.get`, `property.set {…, property, value}` | Чтение и запись свойства (запись вызывает `@onChanged`, как инспектор) |
| `method.list`, `method.invoke {…, method, args}` | Методы (`@method`) и их вызов |
| `object.create {name, prefab, parent, position, rotation, scale, components}` | Создать объект или экземпляр префаба (`prefab` — путь от `Resources`, его трансформ меняется только переданными параметрами) в сцене (`parent` — путь родителя; позиция, поворот в градусах и масштаб — `[x, y, z]` относительно родителя; `components` — имена типов); возвращает `id` и `path` |
| `object.destroy {id\|path}` | Удалить объект с детьми |
| `editor.select {id\|path}` | Выделить объект в иерархии редактора (без `id` и `path` — снять выделение) |
| `component.add`, `component.remove {id\|path, component}` | Добавить компонент по имени типа; удалить первый компонент этого типа |
| `input.key {key, action, frames, seconds}` | Виртуальная клавиша (`W`, `Space`, `LShift`…): `press` (по умолчанию), `down`, `up` |
| `input.mouse {button, action, frames, seconds}` | Кнопка мыши: `left`, `right`, `middle` |
| `input.drag {dx, dy, frames}`, `input.scroll {dy}` | Сдвиг мыши (обзор камерой), колесо |
| `input.text {text}`, `input.release` | Набранный текст; отпустить все виртуальные клавиши |
| `audio.sources {minAudible}` | Что сейчас играет: файл, объект с `AudioSource`, состояние, громкость `gain` и она же с учетом расстояния `audible`, время и длительность. `outputGain` — громкость, с которой звук идет на устройство: 0 без фокуса и при `--mute` |
| `audio.mute {muted}` | Выключить или вернуть вывод звука этого процесса |
| `editor.state`, `editor.play {gameMode}`, `editor.stop`, `editor.open {path, save}` | Play-режим редактора и открытие сцены |
| `render.settings`, `render.settings.set {value, timeout}` | Настройки графики, как в окне настроек: `value` — поля, которые нужно изменить (`{"motionVectors": true}`). В файл пользователя не сохраняются; ответ — когда применены, перестройку шейдеров дождаться `wait.idle` |
| `render.macros`, `render.macro {name, enabled}` | Макросы шейдеров, в том числе отладочные виды меню Options редактора (`SR_DEBUG_MOTION_VECTORS`, `SR_DEFINE_WIREFRAME`); смена перезагружает шейдеры |

В режиме `--headless` отрисовки нет, `capture.screenshot` возвращает ошибку.

### Объекты и значения

Объект сцены задается `id` — id сущности строкой из `scene.tree`/`scene.find` (числа id больше 2^53 и округлились
бы в клиентах с double, например в JavaScript; число тоже принимается) — или `path`: имена от корня через `/`
(`"Player/Camera"`). Без `component` свойства и методы берутся у самого объекта; `component` — имя типа компонента,
`Transform` или имя класса скрипта (`Behaviour` с этим классом отдает его публичные поля и методы).

Значения — простой JSON по типу: числа, строки, перечисления строкой, структуры объектом полей
(`{"x": 1, "y": 2, "z": 3}`), `Vector`/`Set` массивом, `Map` массивом `{"key": …, "value": …}`. При записи у структуры
можно передать только часть полей (`{"y": 0.5}`), остальные остаются; неизвестное поле и значение не того вида
(строка для числа, дробное для целого) — ошибка. Ответы
`property.get` и `method.invoke` содержат также `raw` — значение в формате сериализации движка; запись в этом
формате — параметр `raw` вместо `value`. Ссылки на сущности и ресурсы, `Value` и объекты всегда в своем формате сохранения.

### Ввод

Виртуальные нажатия складываются с настоящими и действуют без фокуса окна, поэтому несколько окон можно вести
одновременно. Без фокуса (и с `--no-system-input` всегда) системная клавиатура и мышь не читаются: клавиши, зажатые
до потери фокуса, отпускаются. `press` отвечает после отпускания; таймаут, отмена или отключение клиента отпускают
клавишу. Клавиша, зажатая через `down`, держится до `up`, `input.release` или закрытия соединения. Нажатия считаются:
одна и та же клавиша, зажатая дважды, отпускается после двух отпусканий.

### Редактор

`editor.play` сохраняет редактируемую сцену, как кнопка Play; `editor.open` тоже сначала сохраняет ее
(`save: false` — без сохранения, правки пропадут). `editor.open` принимает путь сцены в ресурсах
(виртуальный путь VFS), абсолютные пути вне ресурсов не открываются; сцена загружается в потоке движка.

## Интеграция с игрой

Движок не знает команд и состояний конкретной игры — игра сообщает их через синглтон `Automation` (AngelScript):

```angelscript
// игрок стоит на земле: тест может продолжать
Automation::Instance().SetFlag("player.spawned");

// событие подписанным клиентам
Automation::Instance().SendEvent("harvest", "{\"item\": \"log\"}");

// ответы на console.execute - в консоли игры, каждый кадр
Automation@ automation = Automation::Instance();
if (automation.IsEnabled()) {
    uint64 request = automation.TakeConsoleRequest();
    while (request != 0) {
        automation.RespondConsole(request, ConsoleCommands::Execute(automation.GetConsoleRequest(request)));
        request = automation.TakeConsoleRequest();
    }
}
```

Без обработчика консольных запросов `console.execute` завершается по таймауту. Флаги лучше ставить на
устойчивые состояния (вошел в игру, загрузил уровень, закончил действие): тест ждет их вместо пауз на глаз.

## Python

Клиент — `CI/Automation/srengine_automation`, только стандартная библиотека:

```python
import sys
sys.path.insert(0, "C:/Work/SREngine/CI/Automation")
from srengine_automation import Engine

with Engine.Launch(project="C:/Work/Game/.srproject", scene="Game/Scenes/Main.scene",
                   commands=["host 27015"], windowRect=(0, 0, 1280, 720)) as engine:
    engine.WaitFlag("player.spawned", timeout=120)
    print(engine.Console("give log 3"))
    engine.Screenshot("C:/Temp/frame.png")
    engine.ExpectNoErrors()
```

- `Engine.Launch(...)` запускает новейший собранный `SREngine*.exe` (или `$SRENGINE_EXE`, параметр `executable`/`build`)
  со своим файлом обнаружения (`--automation-file`) без системного ввода (`systemInput=True` — с ним)
  и без звука (`sound=True` — со звуком), ждет файла и подключается; если подключиться не удалось, процесс завершается. `commands` — команды запуска игры (`+команда`).
- `Engine.Attach(pid=None, mode=None)` — подключиться к уже запущенному движку (например, к редактору пользователя).
- `ExpectNoErrors()` проверяет, что не появилось ошибок, assert и ошибок скриптов: у запущенного движка — с запуска
  процесса, у подключенного — с подключения.
- Выход из `with` и `Stop()` закрывают только запущенный этим объектом движок (`engine.quit`, иначе процесс
  завершается); от подключенного (`Attach`) они только отключаются, его изменения откатываются движком.
- Если ответ не пришел за таймаут клиента, вызов отменяется на движке (`rpc.cancel`).
- Сцена: `Find(name, component)`, `Tree(...)`, `Object(target)`, `Properties`, `GetProperty`/`SetProperty`, `Invoke`;
  `target` — id (строка из `Find`/`Tree` или число) или путь.
- Ввод: `Key("W", seconds=1.5)`, `Mouse("left", seconds=2)`, `Drag(dx, dy, frames)`, `Scroll`, `Text`, `ReleaseInput`.
- Звук: `Sounds(minAudible)` — что играет, `Mute(muted)`.
- Время и редактор: `Pause`, `Resume`, `Step(steps)`, `EditorPlay`, `EditorStop`, `EditorOpen`, `EditorState`.
- Любая команда — `engine.Call("method", {...})`; события — `engine.Subscribe(...)`, `engine.client.WaitEvent(...)`.

Несколько процессов (сервер и клиенты) — несколько `Engine.Launch` с разными `commands` и `windowRect`.

## Сценарные тесты

Сценарий — функция Python с декоратором `@scenario`, получающая `Session`: сессия запускает движки, ведет шаги,
собирает артефакты и в конце закрывает все процессы. Сценарий падает при исключении, таймауте или любой ошибке
и assert в логе любого из движков (`session.allowErrors = True` отключает проверку лога).

```python
from srengine_automation import scenario

@scenario(timeout=420, tags=["network"], project="C:/Work/Game/.srproject", scene="Game/Scenes/Main.scene")
def ItemIsShared(session):
    host = session.Launch("host", commands=["host 27015"])
    host.WaitFlag("player.spawned", timeout=180)
    client = session.Launch("client", commands=["connect 127.0.0.1 27015"])
    client.WaitFlag("player.spawned", timeout=180)

    session.Step("the host drops an item")
    host.Console("drop log")
    session.Eventually(lambda: "log" in client.Console("items"), timeout=20, message="the client does not see the item")
    session.Screenshot("client", "item")
```

- `session.Launch(name, project, scene, commands, arguments, headless)` — движок с логом в артефактах сценария.
- `session.Step(text)` — шаг в отчете и метка `scenario step: …` в логах всех движков.
- `session.Expect(condition, message)`, `session.Eventually(function, timeout, interval, message)` — проверки;
  `Eventually` повторяет функцию, пока она не вернет истинное значение.
- `session.Screenshot(engine, label)` — снимок в артефакты. При падении снимки всех движков делаются сами.

Запуск:

```
python CI/Automation/run_scenarios.py <файлы или папки> [--filter текст] [--tag имя] [--list]
    [--project путь/.srproject] [--build debug|release|release-monolithic | --exe путь]
    [--layout offscreen|grid|headless] [--output папка]
```

Файлы сценариев — `*_scenarios.py` и `scenarios_*.py`. Окна по умолчанию левее всех мониторов (`offscreen`):
отрисовка и снимки работают, экран свободен, фокус и ввод пользователя окна не трогают; `grid` раскладывает окна
на экране, `headless` — без отрисовки (сцена загружается, но игровое время не идет и скрипты не создаются).
Результат — `report.json` и `junit.xml` и папка на сценарий: логи каждого движка (`<движок>/srengine_*.log`,
`console.txt`), краш-дампы, снимки. Код выхода 0 — все прошли.

Сценарии движка — `CI/Automation/scenarios` (тег `headless` выполняется в CI без отрисовки), сценарии игры — в ее проекте.

## MCP

`.claude/mcp/srengine_automation_mcp.py` — MCP-сервер (stdio) на том же клиенте, подключен в `.mcp.json`
репозитория. Инструменты: `engine_launch`, `engine_attach`, `engine_instances`, `engine_call`, `engine_console`,
`engine_wait`, `engine_screenshot` (возвращает изображение), `engine_sounds`, `engine_log`, `engine_events`, `engine_stop`.
Экземпляры именуются (`main`, `host`, `client1`…), что позволяет вести сетевые сценарии. Вызовы выполняются
параллельно. `engine_stop` и завершение сервера закрывают только запущенные им движки; от подключенных
(`engine_attach`) сервер отключается, не закрывая их.

## Безопасность

Сервер слушает только локальный адрес и требует 128-битный токен из файла обнаружения, который доступен
пользователю, запустившему движок. Без опции `--automation-port` сервер не создается.
