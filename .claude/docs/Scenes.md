# Сцены, префабы, UI и материалы (sra)

Сцены удобнее собирать в редакторе. Если файлы пишет агент, пользователь после проверки пересохраняет их в редакторе — тот приводит файл к своему виду. Пользователь может держать сцену открытой и пересохранять: перед ручной правкой перечитай файл и правь точечно (Edit), не переписывая целиком.

Образцы в движке (`Resources/Engine`):
- сцена с физикой, камерой, светом, небом и `Behaviour` — `ModuleTests/RuntimeSmokeTest/test.scene`; простые — `Scenes/simple.scene`, `Scenes/template.scene`;
- кнопка с состояниями — `Prefabs/Button.prefab`, прокрутка — `Prefabs/ScrollView.prefab`, префабы эффектов — `Particles/Presets/*.prefab`, террейн — `Prefabs/Terrain.prefab`.

Материалы движка (`Materials/**/*.mat`) ещё в старом формате с числовой глубиной — как образец не брать.

## Синтаксис

```
sra format
use tabs: true
use numeric depth: false
-r:Root
	-v:entityId
		-i:7340032000000001000
```

- Одна табуляция — один уровень вложенности; значение лежит на уровень глубже своего ключа.
- Ключи: `-v:имя` — значение, `-o:имя` — объект, `-a:имя` — массив; элементы массива — `-k:i` (у переопределений префаба `-k:override`, у путей свойств `-k:property`), внутри элемента `-o:d`.
- Значения: `-i:` целое, `-f:` float, `-d:` double, `-b:` bool, `-s:` строка или имя перечисления (`-s:Center`).
- Сохраняются только значения, отличные от умолчания: пустой `-o:min` — нулевой вектор, отсутствующее поле — значение из кода (новое свойство с умолчанием в файле не появится). Имя поля компонента — имя свойства без `m_` (`m_prefab` → `prefab`).
- Все sra-файлы (сцены, префабы, `.mat`, `.sras`) — в этом формате. Старые файлы с числовой глубиной (`0-r:Root`, без строки `use numeric depth`) движок читает и при сохранении переписывает табами; новые так не писать.

## ID сущностей

- У каждого объекта и компонента свой `-v:entityId` (uint64), уникальный в файле. Ссылка на сущность (`EntityRef`) — `-o:поле` → `-v:entityId` → `-i:ID` того же числа.
- Новые ID брать блоком с общим префиксом под задачу и проверять повторы (см. «Проверка»). Объекты из файла получают свои ID при загрузке, если те свободны, поэтому ссылки внутри файла работают.

## Сцена и объект

Корень сцены: `entityId`, `-o:logic` с `-s:SceneAssetLogic` и пустым `-o:ptr`, `-a:root` — корневые объекты.

Объект (`-k:i` → `-o:d` → `-v:type -s:GameObject` → `-o:ptr`), поля в таком порядке: `entityId`, `-a:components`, `name`, `-a:children`, `isEnabled` (только `-b:false`), `layer` (`-s:UI` у интерфейса), `prefab`, `-o:transform`.

- 3D: `-o:transform` → `-v:type -s:Transform3D` → `-o:ptr` с `-o:translation`, `-o:quaternion`, `-o:scale`.
- Компонент: `-k:i` → `-o:d` → `-v:type -s:ИмяКласса` → `-o:ptr` → `entityId` и свойства.
- Частые компоненты: `SkyboxComponent` (процедурное небо), `DirectionalLight`, `Rigidbody3D` (`isStatic`, `mass`, `useGravity`), `CollisionShape` (`rigidbody` — ссылка на тело, `type` `Box3D` и т.п., размер умножается на масштаб трансформа), `Mesh3D` (`material` из файла, `meshPath`), `CharacterController` (`config`), `Camera` (`far`, `renderParameters`), `Behaviour`.
- Модели движка: `Engine/Models/cube.obj` — от -1 до 1 (масштаб 0.5 — куб 1 м), `capsule.obj` — радиус 1, высота ~4.
- Объекты, порождаемые в рантайме (пулы и т.п.), не должны сохраняться со сценой — `SceneObject::SetChildrenTransient(true)` на родителе (есть и у скриптов). Скрипт, который создаёт объекты и в редакторе (`ExecuteInEditMode`), создаёт их детьми такого объекта: сцена запоминает и приватные поля скрипта, поэтому флаг «уже создано» в поле после загрузки сцены врёт — проверять сами объекты (`GetHierarchyObjectCount() > 1`).
- `Scene::InstanceFromFile` и `Awake` нового объекта: компоненты включаются и регистрируются (`GetActiveComponents`, `CelestialSystem::FindBody`) только следующим проходом `SceneUpdater::Build`, в тот же кадр их ещё не найти.
- Объекты движка в редакторе создаются через ПКМ в иерархии (например World → Terrain берёт `Engine/Prefabs/Terrain.prefab`).

## Скрипты (`Behaviour`)

`-v:behaviourName -s:ИмяКласса`, поля скрипта — в `-o:data`. Сохраняются поля, отличные от умолчания, включая приватные поля сериализуемых типов.

```
-o:data
	-o:camera
		-v:type
			-s:EntityRef<GameObject>
		-v:scriptType
			-s:EntityRef<GameObject>
		-v:entityId
			-i:...
	-o:client
		-v:type
			-s:EntityRef<NetworkSession>
		-v:scriptType
			-s:EntityRef<NetworkSession>
		-v:entityId
			-i:...
		-v:typeName
			-s:NetworkSession
```

Ссылка на компонент — с `typeName`, на `GameObject` — без. Примитивное поле — `type`, `scriptType` и `-v:value` (`-b:`, `-f:`, `-i:`, `-s:`); строку `type` при сомнении брать из файла, сохранённого редактором.

## Префабы

```
-r:Root
	-v:entityId
		-i:<ID префаба>
	-o:logic
		-v:type
			-s:ScenePrefabLogic
		-o:ptr
	-o:info
		-v:type
			-s:GameObject
	-o:data
		<поля корневого объекта: entityId, components, name, children, layer, transform>
```

- Объект без `layer` (слой по умолчанию) берёт слой родителя. Меш с обычным шейдером внутри эффекта на слое `Particles` попадает в прозрачный буфер без глубины и виден сквозь всё: ему нужен свой `layer` (`Opaque`, `OpaqueNoShadow`).
- Экземпляр в сцене — корневой объект только с `entityId` (равен `entityId` корня в `-o:data` префаба), `name`, `layer`, `prefab` (путь от ресурсов), `-o:transform` и при необходимости `-a:prefabOverrides`. Содержимое префаба в сцену не копируется.
- У корня экземпляра ID, имя, включённость, слой и трансформ берутся из сцены (`@loadCondition(!IsPrefabLoadingState())`), у компонентов и детей — ID из файла префаба (при коллизии `EntityController::Register` выдаёт новый с предупреждением). Поэтому ссылки внутри префаба и из префаба на объекты сцены работают, а второй экземпляр получит другие ID — на внутренности экземпляра из сцены не ссылаться.
- Один префаб можно вложить в файл несколько раз (у корней экземпляров — разные ID): занятые ID внутренностей `Scene::RegisterSceneObject` перенумеровывает в пределах экземпляра и переписывает поля-ссылки (`EntityRef`). Обработчики кнопок такой строки надёжнее назначать из её скрипта (`UIButton::SetClickReceiver`).
- Префаб из объекта сцены в C++: `ScenePrefabLogic::SetCustomSOData` + `SaveScene` пишут пустой файл — данные попадают в сцену-префаб только в `InitLogic` (при открытии сцены движком). Без открытия — `Scene::Save` сцены-префаба и `ScenePrefabLogic::SaveSOAsPrefab` в один сериализатор, затем `SaveToFile`.

## UI

Корень интерфейса — объект с `Canvas`, `CanvasScaler`, `layer UI` и `TransformRect`; всё содержимое — его дети.

`TransformRect` (как в Unity): `anchors` (`min`/`max` от 0 до 1 в родителе; без поля — центр 0.5), `pivot` 0.5, `translation`, `size`, `offsetMin`/`offsetMax` (лево-низ и право-верх), `localPriority` (порядок отрисовки среди соседей).
- Якоря в точке: `translation` — позиция от якоря, `size` — размер, `offsetMin = translation - size/2`, `offsetMax = translation + size/2`. Редактор хранит все три — писать согласованно.
- Перекрывающимся элементам нужен разный приоритет (`localPriority` прибавляется к приоритету родителя): при равном порядок отрисовки случаен от запуска к запуску. Кнопки под курсором выбираются по тому же приоритету, поэтому окно закрывает собой то, что под ним, только со своим `UIButton` на подложке.
- Место элемента на экране из скрипта — `layoutRect` (общие координаты холста, `x`/`y` — левый нижний угол): `GetGlobalTranslation` у `TransformRect` положения не содержит.
- Растянутые якоря (`min` пустой, `max` 1/1): `offsetMin`/`offsetMax` — отступы от краёв родителя, `size = offsetMax - offsetMin` (при заполнении без отступов — пустой `-o:size`).

Элементы:
- `Sprite`: `material` из файла и `pixelsPerUnitMultiplier` 5.68 для текстуры `Engine/Textures/UI/Rounded Filled 512px Border.png`. Цвет — в материале, поэтому на каждый цвет свой `.mat` (см. «Материал»). Встроенный материал (`-v:mode -s:Embedded`) работает, но раздувает файл.
  Картинка без рамки — `spriteMode Simple`, текстура из скрипта — `SetTexturePath`; в `.meta` текстуры интерфейса нужен `imageType UI`, без него она читается как sRGB и темнеет.
- `TextMesh`: `text`, `fontSize`, `horizontalAlignment`/`verticalAlignment` (`Left|Center|Right`, `Top|Middle|Bottom`), `wordWrap`, материал `Engine/Materials/UI/text-mesh.mat` (белый); перевод и разметка — `textId` и `richText` ([Localization.md](Localization.md)).
- `UIButton` (образец — `Engine/Prefabs/Button.prefab`): объекты состояний `idle`/`hovered`/`pressed`/`selected`/`disabled` — включён только объект текущего состояния (заданные выключать в файле: `isEnabled false`). Подложка — `Sprite` на самой кнопке, `hovered`/`pressed` — дочерние спрайты на всё поле кнопки, подпись — дочерний `TextMesh` с `localPriority 2`.
- `UIInputField`: `textComponent` — ссылка на дочерний `TextMesh`, `maxLength`, `deactivateOnSubmit`.
- События (`UIButton::onClickEvents`, `UIInputField::onSubmitEvents`/`onValueChangedEvents`, `UIControl::onCancelEvents`): элементы `-k:i` → `-o:d` → `-o:object` (`-v:entityId` компонента `Behaviour`) и `-v:method -s:ИмяМетода`. Так кнопки вызывают методы скрипта без регистрации в коде.

## Материал

```
sra format
use tabs: true
use numeric depth: false
-r:Root
	-o:asset
		-v:type
			-s:FileMaterialResource
		-o:ptr
			-o:data
				-v:type
					-s:MaterialData
				-o:ptr
					-o:defaultShader
						-v:shaderPath
							-s:Engine/Shaders/UI/sliced.srsl
						-a:uniforms
							-k:i
								-o:d
									-v:id
										-s:color
									-v:type
										-s:Vec4
									-o:value
										-v:x
											-f:0.03
										-v:y
											-f:0.04
										-v:z
											-f:0.06
										-v:w
											-f:0.88
						-a:samplers
							-k:i
								-o:d
									-v:id
										-s:diffuse
									-v:type
										-s:Sampler2D
									-v:value
										-s:Engine/Textures/UI/Rounded Filled 512px Border.png
```

## Проверка

Без запуска — отступы и повторы ID:

```bash
awk 'FNR<=4 {prev=0; next} { match($0, /^\t*/); d=RLENGTH; if (d>prev+1) print FILENAME ": jump at " FNR; if ($0 ~ /^\t*-[ifbds]:/ && d!=prev+1) print FILENAME ": value not nested at " FNR; prev=d }' файлы
awk '/-o:ptr$/{p=1; next} p && /-v:entityId$/{getline; print $1} {p=0}' файл | sort | uniq -d
```

Вторая команда печатает ID, определённые больше одного раза. Первая не видит поле, вставленное на уровень выше нужного, — новое поле сверять по отступу с соседями (`grep -n поле -B2 -A1 файл | sed 's/\t/→/g'`). Дальше — открыть в редакторе, проверить, пересохранить.
