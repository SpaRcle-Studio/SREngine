# Игровые проекты, сцены и скрипты

Примеры: `C:\Work\SREngineProjects\DeathLovers` (новелла, UI), `C:\Work\SREngineProjects\Voidworks` (планета: террейн-сфера, гравитация, игрок на AngelScript).

## Принцип

Движок остаётся движком: под игру в движке ничего не «подпирать». Нужна возможность — делается общий инструмент движка (компонент, свойство, `@method` для скриптов, параметр шейдера), а игровая логика и данные лежат в проекте: скрипты `.as`, шейдеры `.srsl`, сцены, префабы. Пример: `Terrain::m_shape = Sphere` + `GravityField` — движок, `PlanetDensity.srsl` + `PlanetPlayer.as` + `Planet.scene` — игра.

## Проект

```
<Project>/
  .srproject              ProjectSettings (sra): projectName, mainScene, packages, enableCppScripts, buildExcludedPaths, buildProfiles
  Resources/
    as.predefined         генерируется движком (объявления API для скриптов), руками не править
    <Project>/Scenes/...  ресурсы игры - в подпапке с именем проекта
    <Project>/Scripts/...
    <Project>/Shaders/...
```

- Запуск: путь к `.srproject` аргументом командной строки (`CLIManager`: аргумент, оканчивающийся на `.srproject`). `Resources` проекта монтируется в VFS поверх ресурсов движка (приоритет 100 против 0, движок — только чтение), поэтому пути ресурсов единые: `Engine/Shaders/...` из движка, `Voidworks/Scenes/...` из проекта. Своё имя-подпапка — чтобы не перекрыть файлы движка.
- Минимальный `.srproject` — см. `Voidworks/.srproject`. `mainScene` — путь относительно `Resources`. Без C++ скриптов `enableCppScripts: false`.

## Сцены и префабы (sra)

- Текстовый формат `sra format`, табы. Строки: `-o:` объект, `-v:` значение, `-a:` массив, `-k:i` элемент массива, типы значений `-s:` строка, `-i:` int, `-f:` float, `-b:` bool. Объект сцены: `-v:type -s:GameObject`, `-o:ptr` с `entityId`, `-a:components`, `name`, `-a:children`, `-o:transform` (`Transform3D`, только отличные от умолчания поля). Компонент: `-v:type -s:<Класс>`, `-o:ptr` с `entityId` и `@property` полями (имя = serializeName, без `m_`).
- Сохраняются только свойства, отличные от значения по умолчанию. Новое свойство с умолчанием в файле не появится — это нормально.
- Ссылки между объектами — по `entityId` (int64). При ручном добавлении объекта нужен уникальный `entityId`; ссылки на него (`EntityRef`) — тем же числом.
- Сцену пользователь может держать открытой в редакторе и пересохранять: перед ручной правкой файла перечитай его, правь точечно (Edit), не переписывай целиком. Если пользователь сказал, что правил сцену, — свежая версия на диске важнее того, что помнишь.
- Создание объектов движка в редакторе: ПКМ в иерархии (например World → Terrain берёт префаб `Engine/Prefabs/Terrain.prefab` с настройками по умолчанию).
- Объекты, порождаемые в рантайме (пулы чанков и т.п.), не должны сохраняться со сценой: `SceneObject::SetChildrenTransient(true)` на родителе.
- Префаб (`.prefab`): `-r:Root` (`entityId`, `logic` = `ScenePrefabLogic`, `info` = тип корня, `data` = содержимое корневого объекта). Экземпляр в сцене — объект с `entityId`, `name`, `prefab` (путь от `Resources`), `transform` и `prefabOverrides`, без компонентов и детей. У корня экземпляра id, имя, включённость, слой и трансформ — из сцены (`@loadCondition(!IsPrefabLoadingState())`), у компонентов и детей — id из файла префаба (при коллизии `EntityController::Register` выдаёт новый с предупреждением). Поэтому ссылки внутри префаба и из префаба на объекты сцены (`parent` тела → Солнце) работают, а второй экземпляр того же префаба получит другие id — ссылки на его внутренности из сцены не делать.

## Скрипты AngelScript

- Любой `.as` в `Resources` (кроме кеша) подхватывается и перекомпилируется на лету (`ScriptSystem::HandleFileEvent`). Класс поведения: `class Name : ScriptBehaviour`; на объекте — компонент `Behaviour` с `behaviourName` = имя класса. Доступны поля `gameObject`, `sceneObject`, `transform`.
- Колбэки (точные сигнатуры, иначе не вызовутся — `AngelScriptBehaviourInstance::CacheCallbacks`): `void Awake()`, `void Start()`, `void OnEnable()`, `void OnDisable()`, `void OnAttached()`, `void OnDetached()`, `void OnDestroy()`, `void FixedUpdate()`, `void Update(float dt)`, `bool ExecuteInEditMode() const`, `OnCollision/OnTrigger Enter/Stay/Exit(ScriptCollisionData@)` (или без аргумента).
- Поля класса сериализуются в сцену в `-o:data` компонента `Behaviour` (в том числе приватные). Ссылка на объект сцены — поле `EntityRef<GameObject> name;`, в скрипте `name.get()`; в сцене — `entityId` объекта.
- Компоненты: `cast<CharacterController@>(gameObject.GetComponent("CharacterController"))`. Синглтоны: `Input::Instance()`, `Time::Instance()`, `GameClock::Instance()`.
- Перед использованием API смотри `Resources/as.predefined` проекта (генерирует движок при запуске). Чего там нет — нет в скриптах. C++ метод становится доступен после тега `/// @method` (см. Codegen.md) и пересборки движка; затем `as.predefined` обновится сам.
- Все `.as` проекта собираются в один модуль: классы, интерфейсы и глобальные функции одного файла видны в других без include. Глобальные переменные при перезагрузке скриптов сбрасываются, а `Awake` вызывается снова — глобальные реестры заполнять в `Awake` (пример — `ConsoleCommands` в `Voidworks/Scripts/DevConsole.as`). Получить скриптовый объект другого `Behaviour` нельзя — общаться через такие реестры/интерфейсы или `Behaviour::InvokeEvent` (только `void Name()`).
- Синглтон получает в скриптах `Instance()`, только если он `SRClass` с `SR_CLASS` и создан до регистрации биндингов: новый синглтон создавать статически в своем `cpp` (`SR_MAYBE_UNUSED auto&& x = T::Instance();`, как `GameClock`).
- При перезагрузке скриптов экземпляр пересоздается, поля-значения (в том числе приватные флаги вроде `m_isInitialized`) переносятся, а хендлы (`@` на компоненты, синглтоны) - null. Ленивая инициализация по флагу после этого не повторяется, и `Update` падает каждый кадр (`Null pointer access` в логе) - проверять сами хендлы или брать их в `Awake`.
- Строки в скриптах (`String`, `StringView`, движок — `Utils/Types/StringScriptApi.h`): позиции и длины в байтах UTF-8, `find` возвращает -1; `Trim`, `Split(sep)` (пустые части сохраняет), `SplitWords()`, `Replace`, `ToLower/ToUpper` (копия, ASCII), `IsNumber/IsInteger`, `ToInt/ToFloat/ToDouble(fallback)` (строго десятичное число без пробелов), `"x" + 5` и `5 + "x"`, `String::FromFloat(value, precision)`, `String::Join(parts, sep)`. Синглтоны `StringUtils`/`MathUtils` скриптам не видны (`@dontScript`, остаются для узлов Flux).
- Время мира — `GameClock` (обнуляется в `Engine::SetActive`, идет только в симуляции, скорость/пауза — у него). `CelestialSystem::universeTime` — эпоха сцены: время вселенной = эпоха + игровое время (`GetUniverseTimeAt`). Детерминированные во времени системы (погода) считать от `GameClock`, а не копить по кадрам — тогда перемотка времени (читы) честная.
- Ввод текста: `UIInputField` на время редактирования захватывает клавиатуру (`Input::CaptureKeyboard`) — `GetKey*` для игры возвращают false, мышь не захватывается. Скрипт, которому клавиши нужны и во время ввода (история консоли), читает `GetKeyDownRaw`. Символы — `Input::GetTextInput()` (Win32: `WM_CHAR` → `AddTextEvent`).
- Производительность скриптов: `@method` с аргументами и результатом из арифметики, enum, математики, `String`, `StringAtom` (`Input::GetKey`, `Time::DeltaTime`, сеттеры) вызывается напрямую (`AngelScriptBindingHelpers::InvokeDirect`); методы с хендлами `SRClass` (`GetTransform`, `GetComponent`), `Ref<T>`, `Value` идут через упаковку в `Reflection::Value` — ~3 мкс в Debug, в сотни раз дороже арифметики скрипта; `Instance()` — тоже такой вызов. Функции `@script` (операторы и методы `FVector3`, `Math::Sin`, методы `Path`) вызываются без упаковки в `Reflection::Value` и намного дешевле, но это всё равно нативный вызов. Скрипт с вызовами в циклах на каждом кадре легко съедает 10 мс. Кешировать синглтоны и компоненты в полях, в горячих циклах считать на float без `FVector3`, clamp/smoothstep писать на скрипте, медленно меняющееся пересчитывать по порогу (пример — `Voidworks/Scripts/Weather.as`). Зона `Behaviour::Update` в Tracy подписана именем поведения.
- Данные игры в шейдеры (климат, погода) — `ShaderGlobals` + поля `[[uniform(SHARED)]]` в шейдерах проекта, которые подключают движковые через хуки (см. Shaders.md). Материал игры остается одним на всю планету, а местные различия шейдер считает сам по мировой позиции (пример — `Voidworks/Shaders/Climate.srsl`, данные задает `WeatherEffects.as`).
- Интенсивность эффекта частиц из скрипта — `ParticleSystem::SetEmissionScale` (общий ассет эффекта не трогать). Эмиттер у наблюдателя на сфере: объект в корне сцены, позиция каждый кадр, локальная Y — вверх планеты; пресеты движка (`Engine/Particles/Presets`) копировать в проект и настраивать там. Слой корня экземпляра префаба берется из сцены: экземпляру эффекта частиц нужен `-v:layer -s:Particles` (прозрачный слой, `Configs/Layers.sras`), иначе он на `Default` и в непрозрачном проходе не виден.
- Отладчик AngelScript (DAP, порт 4711 в редакторе) ставит построчный callback только при подключенном клиенте; без клиента выполнение не замедляет.
- Математика в скриптах: у `FVector2/3/4`, `Quaternion`, `FColor` есть конструкторы (`FVector3(x, y, z)`), операторы (`+ - * /`, `+=`..., унарный `-`, `==`) и методы (`Length`, `Dot`, `Cross`, `Normalized`, `Lerp`...), статические — через имя типа (`FVector3::Up()`, `Quaternion::Identity()`); скалярные функции — `Math::Sin/Cos/Asin/Atan2/Sqrt/Clamp/Lerp/LerpAngle/Min/Max/Abs/Pow`. Скаляр слева (`2.0f * v`) не поддержан — `v * 2.0f`. `Normalized()` у почти нулевого вектора возвращает ноль. Возврат по значению предпочтительнее ссылок на временные объекты в биндингах.

## Шейдеры проекта

- `.srsl` проекта подключаются свойствами компонентов (например `densityShader` у генератора террейна) путём относительно `Resources`. Общие include движка — `#include <Engine/Shaders/...>`.
- Параметры из игры без правок движка: `TerrainChunkDataMarchingCubesGenerator::m_densityParameters` (имя → vec4 uniform). Ошибки компиляции — в логе (`%LOCALAPPDATA%\SpaRcle-Studio\SREngine\Logs\srengine.log`); после смены сигнатуры функции ищи все вызовы — старый вызов в шейдере ломает всю компиляцию.

## Редактор и игровой режим

- Компоненты, работающие без Play (`ExecuteInEditMode() → true`), должны брать камеру наблюдателя как `Terrain::GetObserver`: в режиме редактора — `RenderScene::GetMainCamera()` (редакторная), иначе `RenderScene::GetGameCamera()`.
- В редакторе физика стоит на паузе, а компоненты включаются/выключаются — `OnDisable`+`OnDestroy` подряд не должны дважды удалять объект из физики (см. Physics.md).
