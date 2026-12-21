//
// Created by Monika on 21.12.2026.
//

#ifndef SR_ENGINE_EXPORT_REFERENCE_EXPORTER_H
#define SR_ENGINE_EXPORT_REFERENCE_EXPORTER_H

#include <Engine/stdInclude.h>

#include <Utils/FileSystem/Path.h>

namespace SR_CORE_NS::ReferenceExporter {
    /// JSON для справочника документации: классы рефлексии с подписями инспектора, типами, подсказками и значениями
    /// по умолчанию, enum и API скриптов. Работает без окна и проекта, в том же окружении, что и тесты
    SR_NODISCARD bool Export(const SR_UTILS_NS::Path& path);
}

#endif
