# Физика (PhysX)

## Очереди PhysicsScene

- `PhysicsScene::Flush` сначала добавляет тела, потом удаляет. `Register` убирает тело из очереди удаления — выключение и включение в одном кадре тело не теряют.
- `Remove` не ставит дубли: `Flush` освобождает уничтоженное тело (`AutoFree`) на первой записи, вторая стала бы nullptr (ассерт). В редакторе физика на паузе, `Flush` не зовётся до запуска/выгрузки сцены — очереди копятся.
- `AddRigidbody/RemoveRigidbody` проверяют `pActor->getScene()`: удаление приходит дважды (`OnDisable`, затем `OnDestroy`).
- `Rigidbody::OnDestroy` сразу обнуляет родителя, а актор уходит из мира PhysX только в `Flush`: запросы к миру между ними (рейкаст из скрипта) видят тело без родителя — фильтр рейкаста такие тела пропускает (`TryGetParent`), `GetSceneObject` у них ассертит.
- Включённый `CharacterController` есть в реестре активных компонентов сцены (`Scene::GetActiveComponents<CharacterController>()`); снимается до `SetParent(nullptr)` в `OnDestroy`, после него сцены у компонента уже нет.
- `CharacterController` при выключении удаляется из мира и освобождает impl (`ReleaseController`); уничтожение выключенного снова ставит его в очередь — `RemoveCharacterController` без impl штатен.

- Мир без единого актора не шагает (`PhysXPhysicsWorld::StepSimulation`), отдельной настройки выключения физики нет. После удаления последнего тела выполняется ещё один шаг: в нём PhysX отдаёт события потери контакта удалённых тел.

## Тела и формы

- Выключение/включение `CollisionShape` (`DetachShape`/`AttachShape`) ставит `m_isBodyDirty` → `InitBody` пересоздаёт актор. Формы цепляются к актору только в `UpdateShapeInternal`, а `Rigidbody::UpdateShape` зовёт его лишь при пересозданной форме, поэтому `PhysXRigidbody3DImpl::InitBody` прикрепляет формы всегда — иначе повторно включённое тело с уже закуканным мешем остаётся без коллизии, без ошибок и с `IsPhysicsReady` = true.
- `Rigidbody::UpdateShape` сбрасывает грязный флаг, даже если `PhysXCollisionShape::UpdateShape` вернул `false` (не `IsUpdatable`, кукинг не удался): форма молча не создаётся и больше не перестраивается.
- Кукинг (`PhysXCollisionShape::CreateTriangleMesh`): `createTriangleMesh` с insertion callback без сериализации, BVH34 при `PX_SSE2`, `suppressTriangleMeshRemapTable`. `PhysXPhysicsWorld::SynchronizeStatic` кукает ≤ `maxCookPerFrame` мешей за кадр; позиция статических тел обновляется до проверки лимита — иначе тело из пула остаётся на старом месте.
- `Convex3D` и `TriangleMesh3D` из модели (`meshPath`) читают вершины из `RawMesh::GetVertexBuffer`: шаг — `layout.GetStride()`, а не `sizeof(FVector3)` — позиция занимает 16 байт. Масштаб объекта к ним не применяется. Перезагрузка такой модели в запущенной игре пересоздаёт форму, пока модель ещё грузится: ассерт и тело без коллизии до перезапуска сцены.
- Динамическое тело синхронизируется приращениями: `Synchronize` прибавляет к трансформу смещение актора с прошлого шага, трансформ уходит в физику, только если смещение было. Двигать тело трансформом каждый кадр — только с `isKinematic`: тогда трансформ лишь отправляется в физику (`setKinematicTarget`, тела на пути толкаются). Флаг переключается без пересоздания актора (`UpdateKinematic`), ставший динамическим актор будится.
- Пары кинематических и статических тел создаются ради уведомлений (`kineKineFilteringMode = eKEEP`), но без `eSOLVE_CONTACT` (иначе PhysX каждый шаг пишет `Resolving contacts between two kinematic objects is invalid`). Пары фильтруются при создании, поэтому при переключении `isKinematic` актор перефильтровывается (`resetFiltering`).
- `ShapeType::Boxes3D` — тело из коробок (`CollisionShape::SetBoxes`, `AABB` в осях объекта, масштаб объекта не учитывается). Формы пересоздаёт следующий `UpdateShape`, до него `UpdateMatrix` новый набор не трогает.

- `Cylinder3D` — выпуклый меш единичного цилиндра (радиус 1, половина высоты 1), размер и масштаб объекта задаются `PxMeshScale` в `UpdateMatrix`. `PxShape::setGeometry` снимает ссылку со старого меша раньше, чем берёт новый: при передаче того же меша без своей ссылки (`acquireReference`) он освобождается.

- Статическая коллизия для других систем (навигация): `CollisionShape` регистрируется в `Scene::RegisterActiveComponent` и сама пишет в `PhysicsScene::AddStaticChange` старую и новую мировую область, когда статическое тело появляется, исчезает, сдвигается или меняет форму (по `m_isStaticBoundsDirty` в `Update`). Это работает без `Flush`, то есть и в редакторе. `ForEachWorldBox` раскладывает форму на коробки по тем же размерам, что `PhysXCollisionShape::UpdateMatrix`; формы из меша (`TriangleMesh3D`, `Convex3D`) коробок не дают.

## Триггеры

- PhysX не сообщает о продолжающемся пересечении с триггером: `ContactReportCallback` хранит пары (`PxShape*` триггера и другой формы) и после `fetchResults` рассылает `OnTriggerStay` (`DispatchTriggerStay`). Обе стороны получают одни и те же `OnTrigger*`.
- Пара удаляется только по событию потери пересечения, в том числе с флагом удалённой формы (тогда колбэки не зовутся, формы не разыменовываются). Поэтому `PhysXPhysicsWorld::Flush` вызывает `flushSimulation(true)`: с `false` PhysX выбрасывает эти события, пара остаётся с освобождённой формой и `OnTriggerStay` падает. Контактные отчёты, отданные при этом сбросе, `onContact` пропускает (`SetFlushing`) — их компоненты уже могут быть уничтожены.

## Лучи

- Луч, начатый внутри коробки, сферы, капсулы или выпуклой формы, сразу попадает в неё с `distance` 0: «пропустить попадание и продолжить» из такой формы не выводит. Ненужные тела исключаются тегом (`LayerMask::ExcludeTag`): `LayerMask` в запросах физики — маска тегов объекта, а не слоёв. Меш треугольников изнутри луч не видит.

## Персонаж

- После шага `PhysXCharacterControllerImpl::Synchronize` пишет позицию контроллера в трансформ. Трансформ, сдвинутый извне (не равен последнему записанному), переносит контроллер (`setPosition`) — иначе телепорт откатился бы на следующем шаге; перемещение `Move` этого шага теряется.

- `CharacterController` толкает динамические тела через общий `PxUserControllerHitReport` (`PhysXCharacterControllerImpl::GetHitReport`): до скорости персонажа × `pushStrength`, только вдоль поверхности. Отчёт приходит изнутри `move`, шаг — из последнего `Move`.
- Кинематические тела не толкаются. С `SetCollectKinematicPush` `Rigidbody` запоминает наибольшую скорость, до которой персонаж разогнал бы тело (`TakeKinematicPush` забирает) — чтобы передать толчок тому, кто тело симулирует. Хранится скорость, а не импульс: импульсы, накопленные до ответа симулирующего, разогнали бы тело многократно.

## Сдвиг начала координат

- `Scene::ShiftOrigin` → `PhysicsScene::OnOriginShifted` → `PhysicsWorld::ShiftOrigin`, трансформы уже сдвинуты. PhysX: `PxScene::shiftOrigin` + `PxControllerManager::shiftOrigin`, затем у динамических тел сдвигается прошлая поза `m_rigidbodyTranslation` (иначе `Synchronize` сдвинет трансформ второй раз), у контроллеров — позиции интерполяции; статические выставляются по трансформу (`UpdateMatrix`). Другие бэкенды не сдвигают ничего: тела догоняют трансформ через грязную матрицу.
- `BoneDynamicsSystem` хранит частицы в мире и на сдвиг переносит солвер (`XPBDSolver::Translate`): сдвиг больше `teleportDistance` иначе сбросил бы симуляцию.
