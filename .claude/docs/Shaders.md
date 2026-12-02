# Шейдеры SRSL: подводные камни

Синтаксис SRSL — [Documentation/SRSL.md](../../Documentation/SRSL.md).

## Ошибки транслятора

- `>=`/`<=` в инициализации ломаются: `float x = a >= b ? c : d;` → `float x = a; (b ? c : d);` (то же с `bool s = a >= b;`). В `if`/`for` работают. Пиши `float x = (a > b) ? c : d;`.
- Составное присваивание со swizzle от вызова: `a *= texture(t, uv).r` → `(a *= texture(t, uv)).r`. Пиши `a = a * texture(t, uv).r`.
- То же в бинарном выражении: `return a + b * f().x;` → `return (a + (b * f())).x;` (тип выражения меняется, ошибка компиляции без текста в логе). Swizzle от вызова — только в простом присваивании (`float v = f().x;`), иначе через локальную переменную.
- `int * ivec3` пиши как `ivec3(x) * v` — WGSL не расширяет скаляр неявно.
- Поля uniform-блоков (`[[uniform]]`, включая `[public]`-параметры материала) в GLSL глобальные — не называй так же локальные переменные и параметры функций (напр. `float roughness` при uniform `roughness`), в т.ч. в общих include вроде `pcf-utils.inl.srsl`.
- Выходы `COLOR_INDEX_*` объявляются **после** пользовательских функций, перед `main()` — писать в них только из `fragment()`. Хелперы возвращают значение (`vec4 trace() {...}`, `COLOR_INDEX_0 = trace();`), иначе glslang: «failed to parse shader».
- Цикл с границей из uniform (`for (i < SOME_COUNT)`) — только с константной границей и `break` по счётчику. Draw записывается в `Render()`, а UBO заполняется позже в `Update()` прохода, который может выйти раньше (шейдер не `Ready`, нет камеры) — кадр рисуется с незаполненным буфером, мусорный счётчик вешает GPU (`VK_ERROR_DEVICE_LOST` всплывает потом, например на пересоздании swapchain). Индекс массива тоже ограничивать его размером.
- Сгенерированный код: `Resources/Cache/Shaders/<путь к srsl>/<хеш>/shader.frag`. Проверка — `glslangValidator -V shader.frag` (Vulkan SDK, `C:/VulkanSDK/<версия>/Bin`), номер строки указывает на сгенерированный код. Это компилятор — **только с разрешения пользователя**.

## Текстуры

- Для незаданной/незагруженной текстуры (`!Texture::CanBeUsed()`, включая асинхронную загрузку) `Shader::SetSampler2D` подставляет `RenderContext::GetNoneTexture()` — PNG 1×1 из base64 в `RenderContext::Init`. Должен быть непрозрачный белый (255, 255, 255, 255), иначе объекты с `HAS_ALPHA` становятся прозрачными. `GetDefaultTexture()` (`Engine/Textures/default_improved.png`) подставляет `SamplersPassData`.
- Тип текстуры — в `<файл>.meta` рядом (`imageType`). Без `.meta` — `Albedo` (sRGB). Карты нормалей — `Normal` (грузятся RG8: синего канала нет, z восстанавливать), ARM/ORM — `ORM` (линейные). Нормаль, загруженная как sRGB-альбедо, тихо искажает освещение.

## Хуки standard.srsl

- `STANDARD_SHADER_CUSTOM_FRAGMENT` — свои `fragment_uv/diffuse/normal`. `STANDARD_SHADER_CUSTOM_WORLD_NORMAL` — `vec3 fragment_world_normal(vec2)` в мировых осях (освещение получает `transpose(TBN) * n`, TBN ортонормирован). `STANDARD_SHADER_CUSTOM_ORM` — `vec3 fragment_orm(vec2)` вместо текстуры `ORM`. Пример — `MarchingCubes/triplanar.srsl`.
- Хуки для шейдеров проекта поверх движковых (функции объявляются до `#include` движкового файла; свои include — тоже до него, например `world-shape.srsl`, у него guard): `TRIPLANAR_CUSTOM_SURFACE` в `MarchingCubes/triplanar.srsl` (`triplanarSurfaceColor/Normal/Orm` — покров поверх итоговых значений материалов), `TERRAIN_GRASS_CUSTOM_SEASON` в `terrain-grass.srsl` и `terrain-grass-cards.srsl` (`terrainGrassSeason(root)`, `terrainGrassColor(color, t, season)`; у пучков цвет хука — тон перекраски текстуры), `STANDARD_SHADER_CUSTOM_SHADOW_ALPHA` в `standard-instanced.srsl` (`fragment_shadow_alpha(uv)` — для своего `fragment_diffuse`, меняющего альфу: в проходе теней `fragment()` не выполняется). Пример — `Voidworks/Shaders/PlanetTerrain.srsl`, `PlanetGrass.srsl`, `Seasonal.srsl`. Цена хуков умножается: хуки трипланара вызываются по разу на канал (цвет, нормаль, ORM — общее не передать, глобальных переменных нет), хук травы — на каждую вершину травинки и в каждом каскаде теней, альфа листвы — на каждый слой overdraw и каскад. Циклы, тригонометрию и шум в них держать минимальными; что почти постоянно у наблюдателя — передавать готовым значением.
- Значения от игры для любых шейдеров — `SR_GRAPH_NS::ShaderGlobals` (скрипты: `ShaderGlobals::Instance().SetVector/SetArrayElement`): шейдер объявляет поле `[[uniform(SHARED)]] vec4 name;` / `vec4[N] name;` (N ≤ 64), заполняют `MeshDrawerPass`, `SkyboxPass`, `PostProcessPass`. Удаленное значение в UBO не обнуляется — выключать эффект значением-флагом, а не `Remove`.
- Без `HAS_NORMAL` нормаль в пространстве TBN — `(0, 0, 1)`. Раньше там была мировая `NORMAL`, которую `CalculateShadow` ещё раз поворачивал на TBN (свет на материалах без карты нормалей был не с той стороны).
- `#define` в `.srsl` применяется безусловно, даже внутри `#ifdef`, который ложен (макрос попадает во все варианты шейдера). Условный макрос не заводить — повторять исходные `#ifdef` (вложенными блоками). Так туман частиц включался в варианте без `fog.srsl`, и шейдер не компилировался.
- В проходе теней (`SR_DEFINE_CASCADED_SHADOW_MAP_PASS`) и color-pass транслятор выбрасывает тело `fragment()` (`SRSLAnalyzedTree::PostProcess`) и вызывает только хук `fragment_depth_buffer_discard()` / `fragment_color_buffer_discard()`. Альфа-тест для теней — только в хуке; код в `fragment()` под `#ifdef SR_DEFINE_CASCADED_SHADOW_MAP_PASS` мёртвый (тени частиц были сплошными квадратами). `FRAG_COORD` объявляется по использованию в теле `fragment()`, в хуке его не используй.
- Изменяемые глобальные переменные в `.srsl` нигде не используются (поддержка транслятором, особенно WGSL, не проверена) — общие для хуков величины считать в каждом хуке и передавать параметрами.

## Освещение и тени

- `standard.srsl` — metallic-roughness (glTF 2.0). Скаляры `metallic`/`roughness` умножаются на текстуры (`ORM`: r AO, g roughness, b metallic; либо `roughnessMap` при `HAS_ROUGHNESS`), без текстур — значения. `specular` (0.5) → F0 = 0.08 × specular для диэлектриков. Эмиссия = `emissionColor × emissionIntensity` (× RGB `emission` при `HAS_EMISSION`). Все выборки по `tiledUV`.
- Освещение — `CalculateShadow` в `Common/pcf-utils.inl.srsl`: GGX, height-correlated Smith, Шлик; окружение — полусфера небо/земля с `EnvBRDFApprox`. Солнце нормировано: ламбертовская часть = `baseColor × NdotL × SUN`, зеркальная домножена на π. У `hair.srsl` и `terrain-grass.srsl` свои модели блика.
- `filterPCF`: сначала 4 выборки по краям фильтра (целиком в тени/на свету — выход), иначе `cascadeSamples[i]` выборок по спирали Фогеля со случайным поворотом на пиксель (`FRAG_COORD`) в радиусе `cascadeRange × cascadeScale` текселей. Не возвращать сетку `(2r+1)²` — была главным потребителем кадра. Только из фрагментного шейдера.
- Матрицы каскадов (`CascadedShadowMapPass::UpdateCascades`) пересчитываются в `PostUpdate` по камере кадра. Каскад выбирается по квадрату проекции shadow map; сферический режим — поле `sphericalCascadeSelection` пресета теней → макрос `SR_CASCADE_SPHERICAL_SELECTION` (по аналогии с `SR_SHADOWS_QUALITY_EXTREME`).
