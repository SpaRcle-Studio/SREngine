//
// Created by Monika on 05.07.2022.
//

#ifndef SR_ENGINE_SCENERUNNER_H
#define SR_ENGINE_SCENERUNNER_H

#include <Graphics/GUI/Widget.h>

#include <Utils/World/Scene.h>
#include <Utils/Input/InputEvents.h>

namespace SR_CORE_NS {
    class Engine;
}

namespace SR_CORE_GUI_NS {
    class EditorGUI;

    /// @hidden
    class SceneRunner : public SR_GRAPH_NS::GUI::Widget {
        SR_CLASS()
    public:
        SceneRunner();
        ~SceneRunner() override = default;

    public:
        bool PlayScene();
        /// Как кнопка Stop: снимает паузу и запуск, возвращает редактируемую сцену
        void StopScene();
        void ReturnScene();

    private:
        void Draw() override;

        SR_NODISCARD EditorGUI* GetEditor() const;

    private:
        bool m_isActive = false;
        bool m_isPaused = false;

        SR_UTILS_NS::Path m_lastPath;
        SR_UTILS_NS::Path m_scenePath;

    };
}

#endif //SR_ENGINE_SCENERUNNER_H
