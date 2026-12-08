# Рендер

Небо, атмосфера, облака, туман, свет и форма мира — [Sky.md](Sky.md). Подводные камни SRSL — [Shaders.md](Shaders.md).

## Камеры и куллинг

- `RenderScene::GetMainCamera()` отдаёт редакторную камеру, пока она есть, — и в режиме игры в редакторе. Видимость проверять по обеим (`GetMainCamera`, `GetGameCamera`), наблюдатель игры — `GetGameCamera` (как `Terrain::GetObserver`).
- Фрустум-куллинг (`RenderQueue::UpdateFrustumCulling`) с гистерезисом: смена видимости любого объекта → `Pipeline::SetDirty` → перезапись командных буферов всех кадров. Скрытый появляется по точной проверке, видимый скрывается только за фрустумом, раздвинутым на `FrustumCullingHideMargin` (`Frustum::IsAABBVisible(box, expandFactor)`: доля сечения пирамиды, работает и для ортографии каскадов). В этой полосе объекты рисуются и обновляют UBO.
- AABB и `FrustumCullingType` кешируются в `RenderStrategy` (`RenderObjectCullingData` по `poolId`) и пересчитываются в `RenderStrategy::Prepare` только для помеченных `IRenderComponent::MarkCullingDirty` (`OnMatrixDirty`, `SetAABB`, `SetAABBDirty`). Компонент, у которого меняются `GetCustomBounds` или `GetFrustumCullingType`, обязан вызвать `SetAABBDirty`.
- Состояние объекта в очереди (шейдер, грязные кадры UBO, видимость) — `RenderQueue::ObjectState`; у компонента только `RenderQueueLink` (очередь + индекс), `MeshInfo::objectIndex` указывает туда же.

## Регистрация и буферы

- `RenderQueue` фиксирует VBO при регистрации. Изменение меша ставит объект в перерегистрацию (`RenderStrategy::Prepare`); пока `IsWaitReRegister`, объект не рисуется.
- `IsActive()` компонента ложен раньше `OnDisable` (`SetEnabled` меняет флаг сразу, `OnDisable` — в `CheckActivity`; у `Mesh` ещё `m_hasErrors`). Такой объект, ждущий перерегистрации, `Prepare` снимает с регистрации целиком (`SetRegistrationInfo({})`): со старым `poolId` `OnDisable` удалил бы из пула объект, уже занявший слот.
- `IndexedMesh::Calculate` при каждом пересчёте освобождает всё (`FreeVideoMemory`: VBO, IBO, UBO, дескриптор) и выделяет заново. `ProceduralMesh` выделяет с запасом ×1.5 и пишет на месте (`Pipeline::UpdateVBO/UpdateIBO`) — VBO сохраняется, перерегистрация (`CreateRegistrationInfo`) нужна только при смене layout или перевыделении. При перевыделении освобождаются только VBO/IBO: UBO и дескриптор от них не зависят, а новый дескриптор требует перепривязки материала.
- `UpdateVBO/UpdateIBO` в Vulkan создают новый буфер той же ёмкости под тем же ID (старый может читать GPU, удаляется отложенно); в WebGPU — `queue.WriteBuffer`, упорядочен с командами. Частичная запись на месте — `Pipeline::WriteVBO`. `AllocateVBO` с существующим ID того же размера пишет в живой буфер (WebGPU при другом размере — новый буфер под тем же ID).
- Vulkan удаляет VBO/IBO/UBO и дескрипторные сеты через `swapchainImages + maxFramesInFlight + 1` кадров (`VulkanTools::MemoryManager::RetireBuffer`, `m_retiredDescriptorSets`, `OnFrameEnd` из `VulkanPipeline::DrawFrame`) — это покрывает кадры в полёте и закешированные командные буферы, поэтому `FreeVBO/FreeIBO` и `AllocateVBO` не ждут GPU. `MemoryManager::Free` ждёт простоя устройства перед удалением очереди.
- UBO (`MemoryManager::AllocateUBO`) замаплены постоянно (`VMA_ALLOCATION_CREATE_MAPPED_BIT`): `Map/Unmap` пустые, `CopyToDevice` — memcpy и flush, память освобождает `vmaDestroyBuffer`.
- Командные буферы кешируются: `Draw()`/`Bind()` объекта вызываются только при их перезаписи. Покадровые данные загружать из обновления, а не из `Draw()`.
- Меняющееся число инстансов без перезаписи командного буфера — `Pipeline::SetDrawIndirectBuffer(VBO)` перед `Draw`/`DrawIndices` (аргументы в раскладке `VkDrawIndexedIndirectCommand`, VBO обоих бэкендов с indirect-usage), после — `SR_ID_INVALID`. Буфер аргументов, как и инстансов, — свой на кадр.
- `VertexLayoutDescription::AddAttribute` выравнивает **каждый** атрибут по 16 байт (`vec3` + `vec4` = шаг 32). Ручная запись — по `Find(attr)->offset` и `GetStride()`. В WebGPU каждый `VertexLayoutDescription` — отдельный `VertexBufferLayout` (слот = индекс layout, как в `BindVBO` и Vulkan binding), offset'ы — внутри своего layout (сведение атрибутов в один буфер даёт `Attribute offset ... must be <= the vertex buffer stride`).
- Инстансинг мешей — `standard-instanced.srsl` (макрос `SR_STANDARD_VERTEX_INSTANCED` в `standard-vertex.srsl`): слот 0 — инстансы (`CUSTOM0..2` — строки матрицы 3x4), слот 1 — геометрия. Пример — `TerrainScatterRenderer`.
- `CascadedShadowMapPass` рисует каскады через номер инстанса (`SetDrawInstancesCount` прохода). Объект со своим инстансингом пропускает такой вызов (`Pipeline::GetDrawInstancesCount() != 1`) и после своего draw восстанавливает счётчик прохода, а не `ResetDrawInstancesCount` — иначе следующие объекты очереди рисуются в один каскад.
- Сэмплеры прохода мешей (`MeshDrawerPass::GetSamplersData`; кадровые буферы — по изображению свапчейна) пишутся в дескриптор объекта только при его создании (`DrawRenderObject`: `Duplicated` или `dirtyMaterial`). После `OnResize`/`OnMultisampleChanged` `MeshDrawerPass::PrepareSamplers` помечает материалы объектов грязными; размер меняется и посреди сборки кадра, поэтому `MeshDrawerPass::Render` повторяет подготовку устаревших сэмплеров. Смену не определять по ID текстур: пересозданный буфер получает те же ID с другими `VkImageView`. Симптом под валидацией — `imageView 0x0 ... invalid or has been destroyed` у сэмплера прохода.
- `SSBOInstance::ResetCounter()` на незамапленном буфере сам мапит, флашит и анмапит — `FlushCounter()` после него без `Map` → ассерт `SSBO is not mapped`.
- `Pipeline::GetPixelRangeResult` отдаёт каналы байтовых форматов в **0..255**, даже в `FColor`: `IColorBufferPass::GetMeshByColor` декодирует ID целочисленно (нормализуется только цвет в шейдер, `GetMeshColor`).

## Компьют

- `ComputeShader::EndCompute()` вызывает `WaitComputeIdle()` — SSBO можно читать сразу. Асинхронно — между `Pipeline::BeginAsyncCompute` и `SubmitAsyncCompute` (Vulkan: свой пул семейства compute, фенс на задачу); готовность — `IsAsyncComputeComplete`, затем `ReleaseAsyncCompute`. Ресурсы задачи (SSBO, дескрипторы экземпляра `ComputeShader`) до завершения не трогать; между зависимыми диспатчами — `WriteMemoryBarrier(ComputeToCompute)`. `BeginAsyncCompute` вернул `SR_ID_INVALID` — API не поддерживает, вычисления синхронные.
- WebGPU: компьют вне кадра (до `OnFrameBuildBegin`) идёт в отдельный encoder из `BeginCompute` и отправляется в `WaitComputeIdle`. `ComputeShader::BeginCompute` при отказе пайплайна сбрасывает своё состояние, иначе следующий вызов падает с `already in compute state`.

## Модели

- `RawMesh` грузит через `ReadFileFromMemory`: внешние файлы (`.bin` у `.gltf`) не находятся — использовать `.glb`/FBX. Формат assimp определяет по расширению-подсказке; без неё `.glb` уходит импортеру OBJ (`OBJ: Invalid face index`).
- Кеш моделей (`FastModelsLoad`, `%LOCALAPPDATA%/SpaRcle-Studio/SREngine/AppCache/Models/...`: `.cache` + `.hash`) проверяется по хешу файла с солью `SR_RAW_MESH_CACHE_VERSION` (`RawMesh::LoadMeshData`). Изменил импорт — подними версию, иначе остаётся прежний результат. Сброс одной модели — удалить её `.hash`.
- `VertexDataBuffer::GetVertex` есть только с `SR_UTILS_ASSIMP` (`Vertices.cpp`) — без него работать с `data` по `layout`.

## Частицы

- `ParticleUpdater`: `PrepareUpdate`, `EmitSubEmitterParticles`, `FinishUpdate` — в вызывающем потоке; `SimulateParticles` и `PrepareInstances` — параллельно на рабочих потоках, где нельзя трогать `AssetSlot` (эффект кадра кешируется в `m_pUpdateEffect`), трансформ, рендер и другие эмиттеры. Буферы загружаются в `FinishUpdate` → `UpdateBuffers`; VBO инстансов и аргументов (`m_indirectVBOs`) — свои на кадр. Время — `Time::DeltaTime() × Scene::GetSpeed()`.
- Видимость для режимов culling (`ParticleSystem::IsVisibleForCulling`) — по камерам (см. выше) и `GetCustomBounds` (форма излучения + частицы, в локальных осях), сразу по всем эмиттерам эффекта (от верхнего предка с `ParticleSystem`): эмиттеры, замирающие по отдельности, безвозвратно сдвигают циклы друг относительно друга.
- Ribbon рисуется без инстансинга: раскладка инстансов, но `instanced = false`, `BindVBO` с `VertexInputRate::Vertex`, 6 вершин на сегмент без индексов, indirect-аргументы `{вершины, 1, 0, 0}`. Ёмкость — в вершинах (`maxParticles × 6`), смена режима перерегистрирует объект. Пишется только заполненная часть через `WriteVBO`.
- Тени: indirect-объект не может отдать номер инстанса под каскад — `ParticleSystem::DrawIndirect` при `GetDrawInstancesCount() > 1` рисует каждый каскад отдельным вызовом с `PC_SHADOW_CASCADE_INDEX` и возвращает -1; шейдер частиц в проходе теней берёт каскад и `gl_Layer` только из push-константы, без `apply-cascades-transform`.
- Полупрозрачные частицы — слой `Particles` (см. «Полупрозрачные слои»). Непрозрачные частицы-меши (`Particle/particle-mesh.srsl`, макрос `PARTICLE_OPAQUE` поверх `particle.srsl`) — слой `Default`: пишут глубину и G-buffer, получают туман, SSAO и самоперекрытие.

## Техника рендера (srptech)

- Основная — `Resources/Engine/Render/Render.srptech` (`FileRenderTechniquePresetResource`), собирается интеграциями `RenderTechniquePresetIntegration*` (`RenderTechniquePreset.cpp`) в порядке файла. `MainView` создаёт `Offscreen` FBO и `PostProcessPass`; эффекты вставляют `FrameBufferPass` через `pMainGroup->InsertPass(..., IndexOfPass(offscreenControllerName) + 1)` — вставленный позже оказывается раньше — и добавляют сэмплер в `PostProcessPass`. Новый эффект = интеграция + запись в `Render.srptech`.
- Техника клонируется рефлексией (`CloneTo`): параметры прохода, которые задаёт интеграция, должны быть `@property`.
- Качество: `Quality` (None..Extreme) в `ActiveGraphicsSettings`, пользовательский файл `User/GraphicsSettings.sra`; пресеты — `RenderSettings` (`Resources/Engine/Configs/RenderSettings.sras`), выбор `FindSuitableQuality`; макросы `SR_SSAO`, `SR_BLOOM` и т.п. — `RenderContext::SetGraphicsSettings` (`SwitchMacro`); переопределения камеры — `CameraRenderParameters`.
- `PostProcessPass` + `SetShader(path)` — база полноэкранных проходов. Свои uniform'ы — в `UseSharedUniforms` (`[[uniform(SHARED)]]`), дефайны — `GetMaterial()->GetMaterialData()->AddShaderDefine` в `Init()` до `Super::Init()`. SSBO экспозиции — `AddSSBOUsageFromPass(AutoExposurePass::GetClassStaticName())` и `[[ssbo(exposure)]] float[] exposure;`.
- Кадровый буфер без глубины: Vulkan создает вложение глубины по `DepthLayer::aspect`, поэтому `Framebuffer::Update` при `SetDepthEnabled(false)` передает `ImageAspect::None`. WebGPU создает глубину всегда. Конвейер Vulkan в таком буфере выключает смешивание.
- `FrameBufferController`: размер = окно/камера × `preScale`, минимум 1 px. FBO без глубины — `SetDepthEnabled(false)` у контроллера и `SetClearDepth(Optional<float_t>())` у `FrameBufferPassData` (глубина по умолчанию включена; без clear depth `RenderFrameBuffer` падает с «depth is not set»).
- Сэмплеры кадровых буферов — **NEAREST** + clamp (оба бэкенда). Апсемпл и размытие — вручную выборками в центры текселей (`sampleLowRes` в `post-process.srsl`, `Bloom/bloom.srsl`).
- Блендинг: `BlendMode` в `.srsl` (`Alpha` по умолчанию, `Additive`, `Premultiplied`; `SRShaderCreateInfo::blendMode` → `EvoVulkan::Complexes::Shader::SetBlendFactors` до `Compile` / `blendState` в WebGPU) действует только на вложение 0. Остальные вложения (G-buffer) всегда `SRC_ALPHA / ONE_MINUS_SRC_ALPHA` по альфе своего выхода: нулевой выход их не меняет, `a = 1` перезаписывает. Разные состояния вложений в Vulkan требуют `independentBlend`. Без глубины Vulkan-конвейер смешивание выключает (`blendEnabled && depthEnabled`).
- Вариант шейдера с другим режимом — файл с `#include` исходного и строкой `BlendMode ...` (`Particle/particle-additive.srsl`). `blendMode` входит в формат кеша шейдеров — при новых полях поднимать `ShaderCache::GetVersion`.

## Глубина и reverse-Z

- `RenderSettings::reverseDepth` (по умолчанию выключен, включается оверлеем `Engine/Configs/RenderSettings.sras`) читается один раз в `RenderContext::PreInit` → `Pipeline::SetReverseDepth`; макрос шейдеров `SR_REVERSE_DEPTH`. Смена — только с перезапуском.
- Движок и `.srsl` мыслят обычной глубиной (1 — дальняя, `Less*`, очистка 1). Перевод — `Pipeline::ResolveDepthCompare` при создании программы и `ResolveDepthValue` во всех точках очистки (включая значения по умолчанию кадрового буфера EvoVulkan); новые точки очистки и сравнения в бэкендах — через них же.
- Камера: `PerspectiveReverseInfinite` (`depth = near / distance`), far — только в `m_cullingProjection` для фрустума. Ортографические матрицы домножаются на `Matrix4x4::ReverseDepth()`. Лучи (`GetScreenRay`, `grid.srsl`) — от z = 1 к z = 0.5: точка z = 0 бесконечна.
- Каскады: матрицы в шейдеры домножаются на `ReverseDepth()` после извлечения фрустумов. Читающие shadow map шейдеры (`pcf-utils`, `Common/fog.srsl`, отладка каскадов) переводят координату и выборку (`1 - x`) и дальше сравнивают по обычной глубине; пишущие от режима не зависят.
- Шейдер на дальней плоскости (`.xyww` у skybox) при `SR_REVERSE_DEPTH` пишет z = 0. Полноэкранные проходы с `DepthTest false` не затронуты.

## G-buffer

- Слои `Offscreen` (число — `mainRenderColorLayers`), кодирование — `Shaders/Common/gbuffer.srsl`: 0 — HDR-цвет (`B10G11R11_UFLOAT` при `hdr`); 1 — RGBA8 (r покрытие, g metallic, b roughness); 2 — RGBA16F позиция **относительно камеры** (мировая − `VIEW_POSITION`: в half-float мировые координаты теряют точность уже на километрах); 3 — RGBA8 нормаль в `[0, 1]`.
- Позиция: `gbufferRelativePosition` (view space — `VIEW_MATRIX * vec4(rel, 0.0)`) или `gbufferPosition` (мировая). Небо пишет 0 — точку камеры: выборки без проверки покрытия (SSAO `sampleViewDepth`) считают 0 бесконечностью. Проход, рисующий в G-buffer, задаёт `VIEW_POSITION` (`MeshDrawerPass`, `DebugPass`).
- Всё, кроме покрытия, хранится умноженным на покрытие и при чтении делится на него (`gbufferPosition/Normal/Metallic/Roughness`): MSAA resolve и блендинг усредняют слои. «Есть геометрия» — `gbufferHasGeometry(coverage)` (> 0.02), не `a > 0.5`. Покрытие в r, а не a: блендинг даёт `a²`.
- Запись: `COLOR_INDEX_1 = vec4(1.0, metallic, roughness, alpha); COLOR_INDEX_2 = vec4(position - VIEW_POSITION, alpha); COLOR_INDEX_3 = vec4(normal * 0.5 + 0.5, alpha);`. Без записи объект невидим для волюметриков и SSR. Пишут: `standard`, `hair`, `bubble`, `gizmo`, `wire-mesh`, `line`, `terrain-grass`, `image-on-mesh`, `MarchingCubes/MeshShader`; skybox и UI — нули.
- Полупрозрачное без записи в G-buffer — `BlendEnabled true` и `COLOR_INDEX_1..3 = vec4(0.0)` (без блендинга нули стирают G-buffer). Облака и туман тогда ложатся поверх объекта как поверх неба, а запись с весом альфы ломает объёмные эффекты (одна дистанция на тексель пониженного разрешения) — для этого слой `Transparent`.
- Сэмплеры G-buffer (`coverageMap`, `positionMap`, `normalMap`) — через `AddGBufferSamplers` (`RenderTechniquePreset.cpp`), он пропускает уже добавленные.
- Цена: 4 слоя на пиксель + MSAA resolve — форматы без нужды не поднимать; в циклах с десятками выборок не вызывать `gbufferPosition` с отдельным чтением покрытия.

## Полупрозрачные слои

- Слои с `RenderLayerInfo::transparent` (`Particles`): при `RenderTechniquePresetIntegrationTransparent` `MainView::AddLayers` их пропускает, интеграция рисует их `MeshDrawerPass` с `SR_DEFINE_TRANSPARENT_PASS` в буфер `Transparent` (RGBA16F, rgb premultiplied, a — покрытие, очистка нулём, своя пустая глубина). Post-process накладывает его после объёмных эффектов (`SR_TRANSPARENT_BUFFER` ставит `PostProcessPass::Init` по наличию `transparentMap`), prefilter bloom прибавляет к источнику. Перекрытие сценой и мягкое исчезновение шейдер считает сам по `positionMap`/`coverageMap`.
- Интеграция в `.srptech` — последней, чтобы bloom и экспозиция шли после буфера. Без неё слой рисуется в основном проходе — шейдер должен работать в обоих случаях.
- Туман до частицы в этом буфере считает шейдер частиц (`SR_VOLUMETRIC_FOG`: `renderFogToPoint` + `renderAerialPerspective` по вершинам, без шума и теней; uniform'ы тумана даёт `MeshDrawerPass`, без компонента — `VolumetricFog::UseDisabledUniforms`). В основном проходе туман ложится на частицы вместе с фоном, свой туман удвоил бы его. Облака на частицы не действуют.

## Пониженное разрешение (облака, туман, SSR)

- Дистанция до сцены считается один раз: `SceneDistancePass` (`Common/scene-distance.srsl`, ½ разрешения, R32F) хранит ближайшую поверхность в блоке 2×2 (`gbufferLowResDistance`), 1e6 — небо. Создаётся `EnsureSceneDistancePass` первой нуждающейся интеграцией. Проходы читают `gbufferSceneDistance(sceneDistanceMap, ...)`, а не G-buffer.
- Проходы пишут во второй слой (R32F) дистанцию пикселя; `sampleLowRes` в `post-process.srsl` читает её как `*DepthMap`: при совпадении глубин 4 ближайших выборок — билинейка, на силуэтах — joint bilateral 4×4, объект и небо смешиваются по покрытию.
- Размер буфера прохода — `TARGET_RESOLUTION`, камеры — `RESOLUTION`.
- Облака и туман — один `VolumetricsPass` (`Volumetrics/volumetrics.srsl`, буфер `Volumetrics`, в post-process — `volumetricsMap`/`volumetricsDepthMap`). Создаёт его первая из интеграций `VolumetricClouds`/`VolumetricFog` (`EnsureVolumetricsPass`), разрешение — по большему качеству, туман добавляет тени. Код — `Common/clouds.srsl` (`renderClouds`), `Common/fog.srsl` (`renderFog`, `renderAerialPerspective`); состав — макросы `SR_VOLUMETRIC_CLOUDS/FOG`, включение — компоненты (uniform `volumetricsFlags`). Слои складываются от дальнего к ближнему: воздух у поверхности → облака → туман (`volumetricsOver`).
- Атмосферная перспектива (`VolumetricFog::airDensity`, 0 — выкл): модель неба (Rayleigh + Mie) по длине луча до поверхности, 8 выборок высоты со сгущением к камере; только для геометрии. Пропускание в буфере скалярное, посинение дали даёт inscatter.

## Эффекты

- Bloom (`RenderTechniquePresetIntegrationBloom` + `BloomPass`): prefilter (мягкий порог по экспонированной яркости, Karis average, tent 4×4) → downsample → upsample (`mix(mip, up, scatter)`) → `bloomMap` в `post-process.srsl` до тонмаппинга. Качество — `BloomPreset` (preScale, mipCount, HQ, RGBA16F), пустой `bloomQualityPresets` → `RenderSettings::GetBloomPreset`. Нужен `hdr`.
- SSAO (`RenderTechniquePresetIntegrationSSAO`): `SSAOPass` (`SSAO/ssao.srsl`) → `BlurPass` (`BlurPass/BlurPass.srsl`) → `SSAO`/`SSAODepth` в `post-process.srsl` через `sampleLowRes`. Оба буфера — AO + R32F дистанция пикселя (1e6 — небо), без глубины. Шум 4×4 масштабируется по `TARGET_RESOLUTION`, а блюр — окно 4×4 с весом по дистанции: при несовпадении размеров узор шума не гасится и «ползет» по движущимся объектам. Ядро из 64 выборок упорядочено по радиусу: при меньшем `sampleCount` выборки берутся с шагом, делитель — `sampleCount`.
- SSR (`RenderTechniquePresetIntegrationSSR` + `SSRPass`, `SSR/ssr.srsl`): Trace (экранная трассировка с перспективно-корректной интерполяцией и бинарным уточнением; rgb × достоверность, a — достоверность) → Resolve (bilateral, радиус от roughness) → `ssrMap`. Смешивается по Френелю (F0 = mix(0.04, 1, metallic)) после SSAO, до облаков, тумана и bloom. Качество — `SSRPreset`, дефолты `RenderSettings::GetSSRPreset`.
