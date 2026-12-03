# Сцены, префабы, UI и материалы в формате sra

Как писать `.scene`, `.prefab` и `.mat` вручную. Удобнее всего собирать сцены в редакторе; если файлы пишет агент,
после проверки пользователь пересохраняет их в редакторе — редактор приводит файл к своему виду.

Рабочие образцы, проверенные в игре:
- сцена с физикой, игроком и UI — `SREngineProjects/Voidworks/Resources/Voidworks/Scenes/Test.scene`;
- UI: панели, кнопки с состояниями, поля ввода, тексты, события — `Voidworks/Prefabs/UI.prefab`;
- маленький префаб — `Voidworks/Prefabs/RemotePlayer.prefab`;
- файловые UI-материалы — `Voidworks/Materials/UI/*.mat`.

## Синтаксис

```
sra format
use tabs: true
use numeric depth: false
-r:Root
	-v:entityId
		-i:7340032000000001000
```

- Одна табуляция — один уровень вложенности. Значение лежит на уровень глубже своего ключа.
- Ключи: `-v:имя` — значение, `-o:имя` — объект, `-a:имя` — массив, элементы массива — `-k:i` (у переопределений
  префаба `-k:override`, у путей свойств `-k:property`), внутри элемента `-o:d`.
- Значения: `-i:` целое, `-f:` float, `-d:` double, `-b:` bool, `-s:` строка или имя перечисления (`-s:Center`).
- Нулевые и стандартные значения не записываются: пустой `-o:min` — нулевой вектор, отсутствующее поле — значение
  по умолчанию из кода. У компонентов имя поля — имя свойства без `m_` (`m_prefab` → `prefab`).
- Все файлы sra (сцены, префабы, `.mat`, `.sras`) — в этом формате. Старые файлы с числовой глубиной
  (`0-r:Root`, `1-o:asset`, без строки `use numeric depth` — ее отсутствие и значит числовую глубину) движок
  читает и при сохранении переписывает табами; новые так не писать и старые как образец формата не копировать.
  Образец материала — `Voidworks/Materials/UI/Panel.mat`.

## ID сущностей

- У каждого объекта и компонента свой `-v:entityId` (uint64), уникальный в файле. Ссылка на сущность
  (`EntityRef`) — `-o:поле` → `-v:entityId` → `-i:ID` того же числа.
- Новые ID удобно брать блоком с общим префиксом под задачу (как `7340032000000001xxx` в Test.scene) и проверять
  повторы определений (см. «Проверка»).
- Объекты из файла сцены получают свои ID при загрузке, если они свободны, поэтому ссылки между объектами одного
  файла работают.

## Сцена и объект

Корень сцены: `entityId`, `-o:logic` с `-s:SceneAssetLogic` и пустым `-o:ptr`, `-a:root` — корневые объекты.

Объект (`-k:i` → `-o:d` → `-v:type -s:GameObject` → `-o:ptr`), поля в таком порядке: `entityId`, `-a:components`,
`name`, `-a:children`, `isEnabled` (только `-b:false`), `layer` (`-s:UI` у интерфейса), `prefab`, `-o:transform`.

- 3D: `-o:transform` → `-v:type -s:Transform3D` → `-o:ptr` с `-o:translation`, `-o:quaternion`, `-o:scale`.
- Компонент: `-k:i` → `-o:d` → `-v:type -s:ИмяКласса` → `-o:ptr` → `entityId` и свойства.

Компоненты, которые есть в Test.scene: `SkyboxComponent` (процедурное небо), `DirectionalLight`, `Rigidbody3D`
(`isStatic`, `mass`, `useGravity`), `CollisionShape` (`rigidbody` — ссылка на тело, `type` `Box3D` и т.п., размер
умножается на масштаб трансформа), `Mesh3D` (`material` из файла, `meshPath`), `CharacterController` (`config`),
`Camera` (`far`, `renderParameters`).

Модели движка: `Engine/Models/cube.obj` — от -1 до 1 (масштаб 0.5 — куб 1 м), `capsule.obj` — радиус 1, высота ~4.

## Скрипты (`Behaviour`)

`-v:behaviourName -s:ИмяКласса`, поля скрипта — в `-o:data`. Сохраняются только поля, отличные от значений
по умолчанию, и приватные поля сериализуемых типов (`m_cursorLock` у `PlanetPlayer`).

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

Ссылка на компонент — с `typeName`, на `GameObject` — без. Примитивное поле — `type`, `scriptType` и `-v:value`
(`-b:`, `-f:`, `-i:`, `-s:`); строку `type` при сомнении брать из файла, сохраненного редактором.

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

Экземпляр в сцене — корневой объект только с `entityId` (равен `entityId` корня в `-o:data` префаба, как во всех
сценах Voidworks), `name`, `layer`, `prefab` (путь от ресурсов), `-o:transform` и при необходимости
`-a:prefabOverrides` (образец — `Rain` в `Planet.scene`). Содержимое префаба в сцену не копируется.

## UI

Корень интерфейса — объект с `Canvas`, `CanvasScaler`, `layer UI` и `TransformRect`; всё содержимое — его дети.

`TransformRect` (как в Unity): `anchors` (`min`/`max` от 0 до 1 в родителе; без поля — центр 0.5), `pivot`
0.5, `translation`, `size`, `offsetMin`/`offsetMax` (лево-низ и право-верх), `localPriority` (порядок отрисовки
среди соседей: подпись над подложками).
- Якоря в точке (по умолчанию центр): `translation` — позиция от якоря, `size` — размер,
  `offsetMin = translation - size/2`, `offsetMax = translation + size/2`. Редактор хранит все три — писать
  согласованно.
- Растянутые якоря (`min` пустой, `max` 1/1): `offsetMin`/`offsetMax` — отступы от краев родителя,
  `size = offsetMax - offsetMin` (у заполнения без отступов редактор пишет пустой `-o:size`).

Элементы:
- `Sprite`: `material` из файла и `pixelsPerUnitMultiplier` 5.68 для текстуры
  `Engine/Textures/UI/Rounded Filled 512px Border.png`. Цвет — в материале, поэтому на каждый цвет свой `.mat`
  (шейдер `Engine/Shaders/UI/sliced.srsl`, uniform `color` Vec4, sampler `diffuse`). Встроенный материал
  (`-v:mode -s:Embedded`) работает, но раздувает файл.
- `TextMesh`: `text`, `fontSize`, `horizontalAlignment`/`verticalAlignment` (`Left|Center|Right`,
  `Top|Middle|Bottom`), `wordWrap`, материал `Engine/Materials/UI/text-mesh.mat` (белый).
- `UIButton`: объекты состояний `idle`/`hovered`/`pressed`/`selected`/`disabled` — включен только объект текущего
  состояния (заданный объект выключать в файле: `isEnabled false`). Подложка — `Sprite` на самой кнопке,
  `hovered`/`pressed` — дочерние спрайты на все поле кнопки, подпись — дочерний `TextMesh` с `localPriority 2`.
- `UIInputField`: `textComponent` — ссылка на дочерний `TextMesh`, `maxLength`, `deactivateOnSubmit`.
- События (`UIButton::onClickEvents`, `UIInputField::onSubmitEvents`/`onValueChangedEvents`,
  `UIControl::onCancelEvents`): элементы `-k:i` → `-o:d` → `-o:object` (`-v:entityId` компонента `Behaviour`) и
  `-v:method -s:ИмяМетода`. Так кнопки вызывают методы скрипта без регистрации в коде.

## Проверка

Без запуска — отступы и повторы ID (только чтение файлов):

```bash
awk 'FNR<=4 {prev=0; next} { match($0, /^\t*/); d=RLENGTH; if (d>prev+1) print FILENAME ": jump at " FNR; if ($0 ~ /^\t*-[ifbds]:/ && d!=prev+1) print FILENAME ": value not nested at " FNR; prev=d }' файлы
awk '/-o:ptr$/{p=1; next} p && /-v:entityId$/{getline; print $1} {p=0}' файл | sort | uniq -d
```

Вторая команда печатает ID, определенные больше одного раза. Первая не видит поле, вставленное на уровень выше
нужного (уменьшение отступа допустимо), — новое поле сверять по отступу с соседними полями того же объекта
(`grep -n поле -B2 -A1 файл | sed 's/\t/→/g'`). Дальше — открыть в редакторе, проверить, пересохранить.
