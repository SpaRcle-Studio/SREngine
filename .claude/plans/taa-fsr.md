# Задача: TAA, затем FSR в SREngine

## Статус (22.12.2026)

- **Этапы 1–3 сделаны** (`dev`: движок `d79772dc1`, `4cf3bf584`, `2f4e4ffff`; Graphics `c59fc85c`, `0ea5d005`, `6d77fba9`). Устройство — в [.claude/docs/Render.md](../docs/Render.md): пункты «Джиттер проекции», «Сглаживание постобработкой», «Раздельная сборка кадра», «TAA».
- **Отладка:** окно редактора Window → Debug → Render Debugger (`Engine/GUI/RenderDebugger`) — проходы техники в порядке выполнения, входы, выходы, превью буферов.
- **Цена TAA** (Debug, `EngineDevelopment.scene`, 1280×676, неподвижная камера, по 2 захвата): кадр GPU 2.06 мс с FXAA → 2.12 мс с TAA (+0.06 мс, шум между захватами ≤ 0.01 мс). Добавляются `SceneColorPass` 0.044, `TAAResolvePass` 0.068, `TAAHistoryPass` 0.007, `MotionVectorsPass` 0.010 мс; уходит `FXAAPass` 0.021 мс, `PostProcessPass` дешевеет с 0.057 до 0.014 мс. Без TAA проходы не создаются.
- **Осталось проверить вживую:** выбор мышью и гизмо при TAA (не должны дрожать — проекция без джиттера), сброс истории по `ResetMotionHistory` на картинке, частицы Rubble и дым/огонь, рантайм WebGPU (WGSL вариантов с макросами проверен валидатором через выгрузку `SRSLTest`).
- **Не сделано (опционально):** повышение резкости после TAA.

## Что уже есть (ветка `dev`, коммиты `14aef9027`, `35f0b2551`, сабмодуль Graphics `655b133b`)

Прочитай заметки «Векторы движения» и «Прошлый кадр» в [.claude/docs/Render.md](../docs/Render.md), пункт про нулевые выходы в [.claude/docs/Shaders.md](../docs/Shaders.md) и пункты `render.*` в [.claude/docs/Automation.md](../docs/Automation.md). Кратко:

- **Настройка.** `ActiveGraphicsSettings::motionVectors`, по умолчанию выкл, только с post process, задаёт макрос `SR_MOTION_VECTORS`. Пока галочка выключена, проходы, слои и история не создаются.
- **Буфер `MotionVectors`.** RG16F в разрешении сцены, значение — uv прошлого кадра минус uv текущего, то есть `uvИстории = uv + mv`. Пишет его `MotionVectorsPass` (`Resources/Engine/Shaders/MotionVectors/motion-vectors.srsl`): берёт вектор объекта из слоя 4 G-buffer (RGBA16F: rg = вектор × вес, b = вес), а остаток веса добирает вектором камеры по позиции G-buffer.
- **Прошлый кадр:**
  - `Camera::UpdateMotionHistory`, `GetPreviousViewTranslate`, `GetPreviousProjection`, `GetMotionOffset`, `IsMotionHistoryReset`, `ResetMotionHistory()` (`@method`);
  - `PREVIOUS_MODEL_MATRIX` через `IRenderComponent::UseMotionUniforms` и очередь `RenderScene::QueueMotionHistory`;
  - кости — `Skeleton::GetPreviousBonesSSBO`, свой буфер на кадр;
  - ветер — `previousWind*`, `windBendOf`;
  - меши-частицы — `ParticleMeshMotionLayout` и `ParticleBuffer::previous*`.
- **Кто пишет свой вектор:** `standard`/`standard-instanced` (в том числе со скелетом и ветром), `hair`, `terrain-grass`, `terrain-grass-cards`, `particle-mesh`. Полупрозрачные частицы и вода G-buffer не пишут, они идут в буфер `Transparent` (rgb premultiplied, a — покрытие).
- **Отладка:**
  - вид векторов — макрос `SR_DEBUG_MOTION_VECTORS` (меню Options → Motion vectors): серый — нет движения, 16 px — полная яркость канала;
  - Automation: `render.settings.set {value: {motionVectors: true}}`, `render.macro {name: "SR_DEBUG_MOTION_VECTORS"}`. Изменения не пишутся в файлы пользователя и откатываются при отключении;
  - скелет удобно проверять прыжком персонажа (Space) в `EngineDevelopment.scene`, Play без gameMode.

## Ограничения (из CLAUDE.md и найденные в работе)

- **Без цены при выключенной галочке:** новые проходы, буферы, униформы и история создаются только при включённой настройке.
- **Покадровые данные для GPU, которые пишет CPU,** держать в отдельном буфере на каждый кадр: включены `MultiFrameResources` и `MultiFrameSSBOResources`. Общий буфер CPU перезаписывает раньше, чем GPU его дочитает. Из-за этого уже был баг с нулевым вектором скелета, заметный при двух камерах.
- **`UpdateMeshesOnDemand` включён:** UBO объекта обновляется только когда он «грязный», и у каждого кадра свой слот UBO.
- **Изменил генерацию SRSL — подними `ShaderCache::GetVersion`.**
- **Атрибут, которого нет в раскладке вершин,** транслятор подставляет нулём. Невыведенное вложение кадрового буфера получает ноль.
- **Depth prepass:** у участвующих шейдеров вершинный код и позиции обязаны совпадать с основным проходом.
- **Командные буферы кешируются:** привязки SSBO и сэмплеров меняются только при их перезаписи.
- **После правок C++ и шейдеров:** `/build`, `/run`, `python .claude/scripts/validate_shaders.py`. В выгрузке `SRSLTest` есть вариант MotionVectors (вместе с `HAS_WIND` и `HAS_SKELETON`) и варианты отдельных полноэкранных шейдеров (`shaderVariants`: post-process, сборка кадра, TAA) — новые ветки с макросами добавлять туда же.
- **Проверка вживую** — через Automation MCP (`engine_launch`, `engine_call`, `capture.screenshot`). Скриншоты сравнивать численно, не на глаз.

## Этап 1. Джиттер проекции — сделано

Решения: enum `AntiAliasing { None, FXAA, TAA }` вместо `FXAA`, старый формат настроек отбрасывается без миграции. Проекция камеры (`GetProjection`) без сдвига; сдвиг — `GetRenderProjection` у проходов с `SetProjectionJitter` (`MeshDrawerPass` кадра сцены, а также SSAO, SSR и `MotionVectorsPass` — им нужна та же проекция, что у G-buffer). `PREVIOUS_PROJECTION_MATRIX` этих проходов — прошлая проекция с текущим сдвигом (`GetRenderPreviousProjection`): джиттер в векторе сокращается без правок шейдеров.

1. Добавить в `ActiveGraphicsSettings` режим сглаживания (например, enum None / FXAA / TAA вместо bool `FXAA`, со сменой `FXAA` в коде и сохранённых настройках) или отдельный bool `temporalAA`. Если меняется формат настроек, сохранить совместимость загрузки.
2. Джиттер по Halton(2,3) с периодом 8–16 кадров, сдвиг ±0.5 пикселя буфера сцены (учесть `renderScale`). Включать только при TAA или апскейлере.
3. Применять к проекции рендера в `Camera`: члены [2][0]/[2][1] для перспективы, включая `PerspectiveReverseInfinite` и reverse-Z. Не применять к проекции отсечения, `ColorBufferPass` (выбор мышью), гизмо и UI в SceneView.
4. Векторы движения должны быть без джиттера. Хранить текущий джиттер в `Camera`, а для `MotionVectorsPass` и шейдеров с `motionVectorsLayer` вычитать джиттер (текущий и прошлый) или передавать проекцию без него. Иначе в векторе статичной сцены появится дрожь размером с джиттер.
5. Проверка: при включённом джиттере и неподвижной камере вектор ровно ноль (отклонение ≤ 1/255 в отладочном виде), выбор мышью и гизмо не дрожат.

## Этап 2. Разделение post-process — сделано

Решения: сборка кадра (`SceneColorPass`, `Common/scene-composite.srsl`) отдельным проходом только при TAA; без TAA её делает post-process тем же include, порядок проходов и картинка прежние (сравнено бит в бит). Экспозиция и bloom в обоих режимах читают `Offscreen` (+ `Transparent` у bloom): режим сглаживания не должен менять яркость. Учёт облаков и тумана в экспозиции — отдельная задача для обоих режимов.

1. Сейчас `post-process.srsl` за один проход делает всё: SSAO, SSR, волюметрики, `Transparent`, bloom, экспозицию, тонмаппинг и виньетку. Разделить на:
   - сборку HDR-кадра в разрешении сцены (новый буфер, например `SceneColor`, RGBA16F или B10G11R11): SSAO, SSR, волюметрики, `Transparent`;
   - TAA (этап 3);
   - bloom, экспозицию, тонмаппинг и виньетку уже по результату TAA.
2. Bloom prefilter и `AutoExposurePass` сейчас читают `Offscreen` и `Transparent`. Решить, читают ли они собранный кадр до TAA или после; после — стабильнее.
3. Без TAA порядок и картинка должны остаться прежними. Сравнить скриншоты до и после при выключенном TAA.
4. Учесть интеграции в `RenderTechniquePreset.cpp`: они ищут `PostProcessPass` по имени и вставляют проходы за `Offscreen`. Порядок интеграций в `Resources/Engine/Render/Render.srptech` важен.

## Этап 3. TAA-проход — сделано

Решения: вместо двух буферов истории (ping-pong) — один буфер `TAAHistory` и копия результата `TAAResolve` (+0.007 мс): командные буферы кешируются по изображениям свапчейна, а порядок изображений не связан с чётностью кадра. TAA сам включает векторы движения (`ActiveGraphicsSettings::IsMotionVectorsEnabled`). Параметры смешивания — свойства `TemporalAAPass`. Найдено и исправлено в работе: дребезжание SSAO вдали из-за проекции без джиттера в SSAO.

1. История — два буфера RGBA16F (ping-pong) в разрешении сцены, сброс при `Camera::IsMotionHistoryReset`, ресайзе и смене `renderScale`.
2. Разрешение:
   - вектор берётся с ближайшей по глубине точки в окне 3×3 (dilation), чтобы силуэты не тянули фон;
   - перепроекция истории с бикубической или Catmull-Rom выборкой;
   - ограничение истории цветами соседей (variance clipping в YCoCg);
   - вес текущего кадра около 0.05–0.1, больше при сильном движении.
3. Reactive mask — альфа `transparentMap`: где много полупрозрачного, история весит меньше. Это убирает шлейфы частиц и воды.
4. При TAA выключать FXAA. Возможно, лёгкое повышение резкости после TAA.
5. Проверки через Automation:
   - статичная сцена сходится без дрожи;
   - вращение камеры и бег персонажа без шлейфов;
   - частицы Rubble (свои векторы) и дым/огонь (reactive mask);
   - трава на ветру в проекте Voidworks (`C:\Work\SREngineProjects\Voidworks`);
   - телепорт: вызвать `ResetMotionHistory` через `method.invoke` на компоненте `Camera`;
   - WebGPU — хотя бы валидатором;
   - цена в Tracy (`/tracy-record`, Debug): проход TAA и с выключенной настройкой ноль.

## Этап 4. FSR (после TAA) — в работе

Решения (22.12.2026):
- **Поставка.** Движок — один exe/elf, а DLL апскейлера AMD весит 36 МБ (gzip — 32 МБ, сам Release-exe — 26,5 МБ), поэтому DLL не встраиваются. `FidelityFXLibrary` при первом включении скачивает `amd_fidelityfx_loader_vk.dll` и `amd_fidelityfx_upscaler_vk.dll` из репозитория AMD по коммиту тега `v2.4.0`, проверяет размер и SHA-256 и кладёт в `AppCache/FidelityFX/2.4.0`. Лоадер грузится по полному пути, DLL эффекта он находит в своей папке. Сами мы DLL AMD не распространяем, подпись и подмена версии драйвером AMD сохраняются.
- **Сборка.** Опция `SR_RENDER_USE_FIDELITYFX` (Graphics, по умолчанию ON, действует только на Windows с Vulkan) — только заголовки ffx-api (MIT) в `Engine/libs/Graphics/libs/FidelityFX`, без линковки.
- **Режим.** `AntiAliasing::FSR`; разрешение рендера — существующий `renderScale`, вывод — разрешение окна. Пока DLL не загружены, при MSAA > 1, без интеграции векторов движения и на других платформах вместо FSR работает TAA; после загрузки техники пересобираются (`RenderContext::Update`).
- **Командные буферы.** FSR пишет константы и дескрипторы кадра при записи, поэтому его вызов не кешируется: `Pipeline::DispatchUpscaler` во время построения делит закешированный буфер кадра на части, а `VulkanPipeline::AppendFrameCommandBuffers` при отправке каждый кадр пишет между ними вызов FSR (`VulkanFSRUpscaler`). Проход `UpscalerPass` (общий для апскейлеров, FSR — только реализация `VulkanFSRUpscaler`) без GPU-зоны группы (`BasePass::HasGpuZone`), своя Tracy-зона «FSR» — в покадровом буфере.
- **Входы.** Цвет `SceneColor`, глубина `Offscreen` (при FSR — `depthShaderRead`, на время вызова переводится в `SHADER_READ_ONLY`), `MotionVectors` с масштабом `renderSize` (uv), выход `UpscalerOutput` (RGBA16F, `colorStorage`). Экспозиция — авто-экспозиция FSR, reactive mask не передаётся. Джиттер — свой Halton с числом фаз `ceil(8 / renderScale²)`, в FSR уходит без смены знака в пикселях `SceneColor` (из NDC).

Проверено (Debug, RX с FSR 4.1.2, `EngineDevelopment.scene`): DLL скачиваются и берутся из кеша; знак джиттера (4K, renderScale 0.75, пауза, разница соседних кадров левой/правой половины): «+/+» 0.13–0.20 и самые резкие линии; с минусом по x правая половина дрожит (до 2.4), с минусом по y мягче горизонтальные линии; ранний замер «с минусом лучше» на 1280×676 был неверен (камера не на паузе, размеры вьюпорта и буфера расходились); ресайз окна и смена `renderScale` пересоздают контекст без зависаний; переключения FSR/TAA/FXAA без утечки контекстов; под `--validation` своих ошибок нет (остались внутри шейдеров AMD); юнит-тесты 29/29.

Осталось: цена в Tracy (FSR против TAA), движение камеры и частицы на глаз, NVIDIA/Intel (ожидается FSR 3.1 из той же DLL), окно сцены редактора, reactive mask из `transparentMap.a` (нужен проход в R8), отрицательный LOD bias текстур при апскейле.

Отложено — **FSR на Linux.** У AMD нет `.so`. Кандидат — [ffx-vk-linux](https://github.com/DuIslingr/ffx-vk-linux) (загрузчик Windows-DLL в процессе), проверен 22.12.2026: экспериментальный (12 коммитов, одна проверенная видеокарта RX 7900 XTX + RADV), при неподдержанном импорте или исключении в DLL AMD вызывает `abort()` всего процесса, переписывает SPIR-V AMD при запуске, собран на дизассемблировании DLL AMD (лицензия SDK это запрещает), собирается как `.so` с OpenSSL, SPIRV-Tools и libdrm_amdgpu. Если брать — только отдельной опцией CMake, выключенной по умолчанию, с явным согласием в настройках; интеграция (`VulkanFSRUpscaler`) общая, меняется только загрузка DLL.

Исходный план этапа:

Точка подключения: `RenderTechniquePresetIntegrationMainView::Integrate` — при TAA за `SceneColor` создаются `TAAResolve`/`TAAHistory`, а post-process читает `postProcessSourceName`. FSR встаёт на место этой пары; `IsSceneColorSeparate` и `IsProjectionJitterEnabled` нужно расширить на апскейлер.

1. FSR SDK 2.4 (FSR 4.1 на Vulkan, откат на 3.1) как необязательная библиотека: опция CMake без сборки, линковки и заголовков при выключенной; `cpp` не исключать из CMake, а закрывать код SDK макросом внутри. Типы SDK не протекают в публичный API. DLL поставляются с игрой; условия распространения проверить.
2. Нужен доступ к нативным `VkImage`/`VkImageView`/`VkCommandBuffer` через EvoVulkan. Выходному изображению нужен storage usage. Сейчас storage-изображений в Graphics нет совсем.
3. Входы:
   - цвет до тонмаппинга (выход этапа 2);
   - глубина `Offscreen` с флагом reverse-Z;
   - `MotionVectors` в uv-пространстве. Знак сверить с документацией FSR: наш `mv = uvПрошлый − uvТекущий`, при необходимости множитель −1;
   - reactive mask из `transparentMap.a`;
   - экспозиция из SSBO `AutoExposurePass`;
   - джиттер — генератор FSR, в отрицательном направлении, как требует FSR;
   - сброс — `IsMotionHistoryReset`.
4. FSR заменяет TAA-проход и выводит в разрешение окна; bloom и тонмаппинг идут уже в полном разрешении. Без FSR (WebGPU, не поддерживается) остаётся TAA.

## Известные ограничения векторов движения (можно чинить по ходу)

- Трава: приминание и разворот травинки к камере в прошлом кадре берутся текущими.
- Часы ветра заворачиваются примерно раз в 1,7 часа: на этом кадре вектор листвы неверный.
- Движение эмиттера с локальным пространством симуляции в вектор частиц не входит.
- SSBO прошлых костей при выключении галочки не освобождается (его читают кадры в полёте), освобождается со скелетом.
- Вживую не проверены: WGSL в рантайме и случай «объект двигался за пределами кадра» (логика — очередь `RenderScene::QueueMotionHistory`).
