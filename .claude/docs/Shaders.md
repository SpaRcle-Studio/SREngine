# Шейдеры SRSL: подводные камни

Синтаксис — [Documentation/SRSL.md](../../Documentation/SRSL.md). G-buffer, блендинг и проходы — [Render.md](Render.md), небо и форма мира — [Sky.md](Sky.md).

## Транслятор

- `>=`/`<=` в инициализации ломаются: `float x = a >= b ? c : d;` → `float x = a; (b ? c : d);` (и `bool s = a >= b;`). В `if`/`for` работают. Пиши `float x = (a > b) ? c : d;`.
- Swizzle от вызова — только в простом присваивании (`float v = f().x;`), иначе через локальную переменную: `a *= texture(t, uv).r` → `(a *= texture(t, uv)).r`, `a + b * f().x` → `(a + (b * f())).x` (ошибка компиляции без текста в логе).
- `int * ivec3` пиши как `ivec3(x) * v` — WGSL не расширяет скаляр.
- Поля uniform-блоков (`[[uniform]]`, включая `[public]`-параметры материала) в GLSL глобальные — не называй так же локальные переменные и параметры, в том числе в общих include (`pcf-utils.inl.srsl`).
- Выходы `COLOR_INDEX_*` объявляются после пользовательских функций, перед `main()`: пиши в них только из `fragment()`, хелперы возвращают значение (`COLOR_INDEX_0 = trace();`), иначе glslang «failed to parse shader».
- `#define` применяется безусловно, даже внутри ложного `#ifdef`, и попадает во все варианты шейдера. Условный макрос не заводить — повторять исходные `#ifdef` вложенными блоками.
- Раскладка push-констант на CPU (каждое поле `vec3`/`ivec3` и группа скаляров — по 16 байт) не совпадает с GLSL, где скаляры ложатся в хвост `vec3`: шейдер с `ivec3` + `vec3` + двумя `int` даёт на GPU 96 байт против 112 на CPU — ассерт `Push constants size is too big` в `VulkanPipeline::PushConstants`. Компьют, получающий чужой набор констант (уровень воды от `SetDensityConstants`), объявляет тот же набор полей, что исходный шейдер.
- Изменяемые глобальные переменные не использовать (поддержка, особенно в WGSL, не проверена): общие для хуков величины считать в каждом хуке и передавать параметрами.
- Цикл с границей из uniform — только с константной границей и `break` по счётчику; индекс массива ограничивать размером. Draw записывается в `Render()`, а UBO заполняется позже в `Update()`, который может выйти раньше (шейдер не `Ready`, нет камеры): кадр рисуется с незаполненным буфером, мусорный счётчик вешает GPU (`VK_ERROR_DEVICE_LOST` всплывает позже, например на пересоздании swapchain).
- В проходе теней (`SR_DEFINE_CASCADED_SHADOW_MAP_PASS`) и color-pass транслятор выбрасывает тело `fragment()` (`SRSLAnalyzedTree::PostProcess`) и вызывает только `fragment_depth_buffer_discard()` / `fragment_color_buffer_discard()`. Альфа-тест теней — только в этом хуке, код в `fragment()` под `#ifdef SR_DEFINE_CASCADED_SHADOW_MAP_PASS` мёртвый. `FRAG_COORD` объявляется по использованию в `fragment()` — в хуке не использовать.
- Сгенерированный код: `Resources/Cache/Shaders/<путь к srsl>/<хеш>/shader.frag`. Проверка — `glslangValidator -V shader.frag` (`C:/VulkanSDK/<версия>/Bin`), строки ошибок — по сгенерированному коду.

## Текстуры

- Незаданная или незагруженная текстура (`!Texture::CanBeUsed()`, включая асинхронную загрузку) в `Shader::SetSampler2D` заменяется `RenderContext::GetNoneTexture()` — PNG 1×1 из base64 в `RenderContext::Init`, обязан быть непрозрачным белым, иначе объекты с `HAS_ALPHA` прозрачны. `GetDefaultTexture()` (`Engine/Textures/default_improved.png`) подставляет `SamplersPassData`.
- Тип текстуры — `imageType` в `<файл>.meta`; без `.meta` — `Albedo` (sRGB). Нормали — `Normal` (RG8, z восстанавливать), ARM/ORM — `ORM` (линейные). Нормаль, загруженная как sRGB-альбедо, тихо искажает освещение.

## Хуки движковых шейдеров

- `standard.srsl`: `STANDARD_SHADER_CUSTOM_FRAGMENT` — свои `fragment_uv/diffuse/normal`; `STANDARD_SHADER_CUSTOM_WORLD_NORMAL` — `vec3 fragment_world_normal(vec2)` в мировых осях (освещение получает `transpose(TBN) * n`, TBN ортонормирован); `STANDARD_SHADER_CUSTOM_ORM` — `vec3 fragment_orm(vec2)` вместо текстуры `ORM`. Пример — `MarchingCubes/triplanar.srsl`.
- Хуки для шейдеров проекта — функции и свои include объявляются до `#include` движкового файла (у `world-shape.srsl` guard):
  - `TRIPLANAR_CUSTOM_SURFACE` (`MarchingCubes/triplanar.srsl`): `triplanarSurfaceColor/Normal/Orm` — покров поверх итоговых значений материалов;
  - `TERRAIN_GRASS_CUSTOM_SEASON` (`terrain-grass.srsl`, `terrain-grass-cards.srsl`): `terrainGrassSeason(root)`, `terrainGrassColor(color, t, season)`; у пучков цвет хука — тон перекраски текстуры;
  - `STANDARD_SHADER_CUSTOM_SHADOW_ALPHA` (`standard-instanced.srsl`): `fragment_shadow_alpha(uv)` для своего `fragment_diffuse`, меняющего альфу (в проходе теней `fragment()` не выполняется).
- Цена хуков умножается: трипланар вызывает их по разу на канал (цвет, нормаль, ORM), траву — на каждую вершину травинки и каскад теней, альфу листвы — на слой overdraw и каскад. Циклы, тригонометрию и шум держать минимальными; почти постоянное у наблюдателя передавать готовым значением.
- Значения от игры — `SR_GRAPH_NS::ShaderGlobals` (скрипты: `ShaderGlobals::Instance().SetVector/SetArrayElement`): шейдер объявляет `[[uniform(SHARED)]] vec4 name;` / `vec4[N] name;` (N ≤ 64), заполняют `MeshDrawerPass`, `SkyboxPass`, `PostProcessPass`. Удалённое значение в UBO не обнуляется — выключать эффект значением-флагом, а не `Remove`.

## Освещение и тени

- `standard.srsl` — metallic-roughness (glTF 2.0). `metallic`/`roughness` умножаются на текстуры (`ORM`: r AO, g roughness, b metallic; либо `roughnessMap` при `HAS_ROUGHNESS`). `specular` (0.5) → F0 = 0.08 × specular для диэлектриков. Эмиссия = `emissionColor × emissionIntensity` (× `emission` при `HAS_EMISSION`). Все выборки по `tiledUV`. Без `HAS_NORMAL` нормаль в пространстве TBN — `(0, 0, 1)`.
- Освещение — `CalculateShadow` в `Common/pcf-utils.inl.srsl`: GGX, height-correlated Smith, Шлик; окружение — полусфера небо/земля с `EnvBRDFApprox`. Солнце нормировано: ламбертовская часть = `baseColor × NdotL × SUN`, зеркальная × π. У `hair.srsl` и `terrain-grass.srsl` свои модели блика.
- Прямой свет считает `EvaluateDirectBRDF` из `Common/local-lights.srsl` (guard `SR_LOCAL_LIGHTS_SRSL`) — и для солнца, и для локальных источников (`EvaluateLocalLights`, вызывается в конце `CalculateShadow` и в упрощенной ветке `standard.srsl` без каскадов). Файл подключается из `pcf-utils.inl.srsl`, а без `SR_DEFINE_USE_CASCADED_SHADOW_MAP` — из `standard-header.srsl`.
- Трава (`terrain-grass`, `terrain-grass-cards`) получает локальный свет через `EvaluateLocalLightsFoliage` (wrap-диффуз и просвечивание, без блика); затухание, конус и тень — общая `LocalLightAttenuation`. `SR_NO_PCF_FILTER` действует и на локальные тени — одна выборка.
- `filterPCF` (только во фрагментном шейдере): 4 выборки по краям фильтра (целиком в тени/на свету — выход), иначе `cascadeSamples[i]` выборок по спирали Фогеля со случайным поворотом на пиксель (`FRAG_COORD`) в радиусе `cascadeRange × cascadeScale` текселей. Полная сетка `(2r+1)²` слишком дорога.
- Тени локальных источников: `LocalShadowMapPass` в интеграции `Shadows` (только при `gl_Layer` из вершинного шейдера), массив глубины `LocalShadowMap`, сэмплер `localShadowMap` и макрос `SR_LOCAL_SHADOWS` у основного прохода. Слоты раздает `LightSystem::UpdateLocalShadows` в `Prepare` прохода (до отсечения): прожектор — 1 слой, номер в `PC_SHADOW_CASCADE_INDEX`; точечный — 6 граней (+X, -X, +Y, -Y, +Z, -Z) одним вызовом, слой — номер инстанса (`firstInstance` = первый слой). Шейдеры, трансформирующие вершины в проходе теней сами, ветвятся по `SR_DEFINE_LOCAL_SHADOW_MAP_PASS` и берут `LOCAL_SHADOW_MATRICES` (`apply-cascades-transform`, `image-on-mesh`, частицы). Смена набора источников с тенью меняет ревизию и перезаписывает командные буферы; без них `LocalShadowFrameBufferPass` не пишет ничего, даже очистку.
- Матрицы каскадов (`CascadedShadowMapPass::UpdateCascades`) пересчитываются в `PostUpdate` по камере кадра. Каскад выбирается по квадрату проекции shadow map; сферический выбор — поле `sphericalCascadeSelection` пресета теней → макрос `SR_CASCADE_SPHERICAL_SELECTION`.
