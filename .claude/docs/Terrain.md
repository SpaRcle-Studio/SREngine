# Террейн (Engine/World)

Трава и объекты на поверхности — [TerrainSurface.md](TerrainSurface.md).

## Координаты и наблюдатель

- Координаты террейна — локальные пула чанков (`Terrain::GetTerrainOrigin` = мировая позиция пула, без поворота и масштаба). В них октодерево, наблюдатель (`GetObserver`), `m_sphereCenter`, плотность, правки, `InvalidateRegion`, трава, поэтому сдвиг `FloatingOrigin` террейн не замечает. Мировые входы переводит `ToTerrainSpace`: `AddDeformation` — сразу при добавлении, `GetUpDirection` — через `GetLocalUpDirection`. Приминатели и следы травы — в мировых координатах (следы сдвигает `TerrainGrass::OnOriginShifted`).
- `Terrain` работает и в редакторе (`ExecuteInEditMode`). Наблюдатель без `m_camera`: в режиме редактора (`Scene::IsEditorMode`) — `RenderScene::GetMainCamera`, иначе `GetGameCamera`, даже при открытом окне сцены.
- Форма — `Terrain::m_shape` (`Flat`/`Sphere`). Для сферы узлы вне оболочки `[sphereInnerRadius, sphereOuterRadius]` отбрасываются (`IsNodeAllowed` → `IsVolumeIntersects`), «вверх» — `GetUpDirection` (трава берёт одно направление на чанк LOD0).

## Чанки и замена LOD

- Чанки — листья `SR_MATH_NS::LodOctree` (`Utils/Math/LodOctree.h`), позиция узла — в единицах чанков LOD0, размер `2^level`.
- `TerrainChunkCubeGenerator`: листья — `m_chunks`, ожидающие замены — `m_replacedChunks`. Заменяемый виден, пока замена не готова, и ещё `replaceDelayFrames` кадров (объект сцены начинает рисоваться не в кадр включения). Счётчик сбрасывается, пока замена не готова: при редактировании замена пересоздаётся каждый кадр.
- Замена готова, когда меш реально в рендере (`ITerrainChunkData::IsRenderReady`: компонент активен, зарегистрирован, не ждёт перерегистрации): объект из пула остаётся зарегистрированным со старым мешом (`SetEnabled(false)` + `SetEnabled(true)` в одном кадре — no-op), а новый меш уходит в перерегистрацию.
- В зоне физики замена готова только с коллизией в мире (`IsPhysicsReady`: тело создано, форма скукана), а заменяемый до освобождения держит свою (`UpdatePhysics`) — иначе на время генерации и кукинга под ногами дыра. Ждём только при `PhysicsScene::IsSimulating` (выставляет `EngineScene`): в редакторе тела в мир не попадают.
- Новый чанк, пересекающий заменяемый, загружается скрытым (`IsHidden`, объект выключен) и показывается в `RevealHiddenChunks`, когда загружена вся область каждого пересекающего его заменяемого — иначе дети появляются поверх родителя по одному и видны два LOD сразу. Скрытый чанк при выходе из дерева освобождается сразу (`RetireChunk`), в `m_replacedChunks` не попадает.
- Запросы по области узла (`IsReady`, `IsAreaLoaded`, `IntersectsReplaced`, `IsCoveredByReplaced`) — через `SR_MATH_NS::OctreeNodeSet` (узел + предки, O(уровней)), не перебором `m_chunks`.
  - Множества неготовых и незагруженных пересобирает `UpdateChunkSets` раз за кадр в `LoadNextChunk`, и только из чанков, пересекающих `GetReplacedSet()` (без заменяемых — пусто): спрашивают их только по узлам заменяемых. Новый запрос по другим узлам требует снять этот фильтр. `ReleaseReplacedChunks` вызывается там же после `UpdateChunkSets` и множества не обновляет.
  - Множество заменяемых пересобирается лениво по `m_isReplacedSetDirty` — ставить при любом изменении `m_replacedChunks`. Узлы чанков, пересекающих заменяемые, кешируются в `m_replacedAreaNodes` (пересборка при смене `m_replacedSetVersion` или в `RebuildTree` через `m_isReplacedAreaDirty`); чанк под узлом ищется в `m_chunks`, так как `RegenerateChunk` меняет его без смены ключа.
- Юбки (`CalculateLodBorders`) ищут соседа того же уровня одним поиском, перебор уровней (`FindLeafAt`) — только на стыках LOD.
- `RebuildTree` создаёт новые листья после освобождения ушедших, чтобы они брались из пула, и заменяемые не освобождает (они ждут `replaceDelayFrames`). Пул C++-чанков не меньше числа активных.
- Объекты сцены (`ITerrainChunkGenerator::AcquireChunkObject`) получают только чанки с геометрией, из пула; сверх `maxFreeObjects` уничтожаются по одному за кадр (`TrimFreeObjects`): клонирование прототипа дорогое, а объекты освобождаются и снова нужны пачками. Пул помечен `SceneObject::SetChildrenTransient`.
- Очередь `m_chunksToLoad` чистится лениво: `ReleaseChunk` записи не удаляет, `SelectNearestChunks` (раз за кадр выбирает до `chunksPerFrame` ближайших) выбрасывает записи не в статусе `Created`, а `loaderFn`, вернув true, всегда уводит чанк из `Created`. Добавлять только через `QueueChunkLoad` (флаг `TerrainChunkCube::IsInLoadQueue`): чанк из пула может ещё лежать в очереди старой записью.
- Меш на месте не обновлять: `ProceduralMesh::SwapIndices/SetIndexedVertices` перерегистрирует меш, и он пропадает на кадр. Перегенерация — всегда в новый чанк.

## Генерация (marching cubes)

- Асинхронная: `Terrain::Update` сначала забирает готовые задачи (`ITerrainChunkDataGenerator::UpdateChunkData` → `OnChunkLoaded`), потом `LoadNextChunk` начинает новые (`BeginChunkData`, статус `Generating`; loader возвращает false, если свободных задач нет). `maxGenerationsInFlight` слотов, у каждого свои SSBO и экземпляры `ComputeShader` — по экземпляру на этап, потому что дескрипторы, привязанные в записываемом командном буфере, перезаписывать нельзя. Три диспатча — одна задача `Pipeline::BeginAsyncCompute` с барьерами `ComputeToCompute`; без поддержки API (WebGPU) всё синхронно.
- Ёмкости слота: вершины — число рёбер сетки 3·N³ (вершины дедуплицируются по рёбрам), индексы — (N−2)³·15, таблица рёбер ≥ 3·N³ и очищается на GPU этапом 2 `MarchingCubes.srsl`. Сборка готовых чанков на CPU ограничена `finishBudgetMs`.
- Размеры буферов фиксируются при создании слотов (`m_slots*`). Смена `densityCountAxis`/`vertexHashTableSize`/`maxGenerationsInFlight`/шейдеров → `IsSlotsOutdated`: новые задачи не начинаются, пока идут старые, затем `Init` пересоздаёт слоты — иначе запись за границы старых буферов портит счётчики соседних слотов. Шейдер получает `maxVertexCount`/`maxIndicesCount` и за границы не пишет; CPU обрезает счётчики и проверяет индексы < числа вершин.
- Чанк, уходящий в пул во время генерации, отменяется (`CancelChunkData` в `ReleaseChunk`): его объект может достаться другому узлу. Деформация во время генерации помечает чанк `IsDirty` — перегенерация после загрузки.
- `Terrain::OnDestroy` → `Shutdown` генератора ждёт задачи в полёте, иначе SSBO уничтожаются под GPU. `RenderContext::ReloadShaders` (смена пресета качества, в том числе при ресайзе окна) освобождает и compute-программы, поэтому `VulkanPipeline::FreeShader` ждёт и `WaitAllAsyncComputes`. Ассерт `BuildChunk` «indices count 1 is not a multiple of 3» сразу после `Shader::Init` MarchingCubes/плотности — вероятно, задача на освобождённой программе.
- Плотность вокселей — только на GPU. Вершина `TerrainMeshVertex` — 64 байта; CPU-структура повторяет 16-байтное выравнивание атрибутов (`VertexLayoutDescription::AddAttribute`) паддингами.
- Шейдер плотности — `densityShader`; получает `voxelSize`, `terrainUp` (xyz — центр, w = 1 для сферы) и vec4 из `densityParameters`. Точка плотности `d` любого LOD в мире — `(d - 0.5) * voxelSize`, `voxelSize = chunkScale` (`ITerrainChunkGenerator::GetVoxelSize`).
- Совмещение LOD (`Density.srsl`): чанк с `lodScale = s` берёт воксель `v` в точке `c * (N - 2) + 1 + (v - 1) * s`; объект сдвинут на `-0.5 * (s - 1) * chunkScale` (`GetChunkWorldPosition`).
- Щели между LOD закрывают юбки (`AddSkirts`) на всех гранях с соседом другого LOD (`TerrainChunkCube::GetLodBorders`), с обеих сторон стыка: вытягиваются против нормали вершины (на сфере нет «боковых» граней), односторонние, лицом наружу; в коллизию не идут (только первые `m_collisionIndicesCount` индексов).
- Материалы — интерполируемые веса `MATERIAL_WEIGHTS` (vec4): целочисленные атрибуты (`MATERIAL_ID*`) генератор GLSL делает `flat`, это даёт резкие швы.
- Коллизия — лениво: только LOD0, при входе в зону физики, ≤ `maxPhysicsBuildsPerFrame` за кадр, меш предварительно упрощается meshoptimizer.

## Деформации

- `Terrain::AddDeformation` только кладёт в `m_pendingDeformations`; `Terrain::LateUpdate` впекает всё за кадр в `m_editBlocks` и перегенерирует область одним `InvalidateRegion`.
- Правки — добавка к плотности в точках сетки LOD0 блоками `SR_TERRAIN_EDIT_BLOCK_SIZE`³, только там, где была деформация; переживают выгрузку чанков, со сценой не сериализуются, кеша вокселей у чанков нет. `strength` (м) переводится в воксели делением на размер вокселя.
- Правки только складываются, без ограничений сверху и снизу, — результат не зависит от порядка, по сети их можно применять в любом порядке. Между процессами передавать координаты террейна (`ToTerrainSpace`, `AddLocalDeformation`): мировые зависят от сдвигов `FloatingOrigin` и опорного тела.
- Генератор собирает правки для сетки чанка (воксель `v`: `chunkCoord * (N - 2) + 1 + (v - 1) * lodScale`) в SSBO `densityOffsets`, `Density.srsl` прибавляет их; LOD-чанк берёт одну точку LOD0 на воксель. `Terrain::HasDensityOffsets` перебирает меньшее из двух — блоки области или список правок: дальний LOD-чанк покрывает порядка 10⁹ блоков.
- `InvalidateRegion`: загруженные чанки — через замену (без моргания), пустые — на месте. Если место ещё занято заменяемым, текущий помечается `IsDirty` и перегенерируется в `ReleaseReplacedChunks`; выбрасывать его нельзя — геометрия моргает. `ClearDeformations` перегенерирует общий AABB всех блоков правок — дорого, если правки разнесены далеко.
