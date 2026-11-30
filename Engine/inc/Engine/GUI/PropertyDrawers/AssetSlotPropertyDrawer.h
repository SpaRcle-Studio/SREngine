//
// Created by Monika on 30.11.2026.
//

#ifndef SR_ENGINE_GUI_ASSET_SLOT_PROPERTY_DRAWER_H
#define SR_ENGINE_GUI_ASSET_SLOT_PROPERTY_DRAWER_H

#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>

namespace SR_UTILS_NS {
    class AssetSlot;
}

namespace SR_CORE_GUI_NS {
    class AssetSlotPropertyDrawer : public ObjectPropertyDrawer {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::SharedPtr<AssetSlotPropertyDrawer>;

    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        void DrawSource(const PropertyDrawerContext& context, SR_UTILS_NS::AssetSlot& slot, PropertyDrawerFeedback& feedback);
        void DrawData(const PropertyDrawerContext& context, SR_UTILS_NS::AssetSlot& slot, PropertyDrawerFeedback& feedback);

        SR_NODISCARD static SR_UTILS_NS::Path PickFile(const SR_UTILS_NS::AssetSlot& slot, bool save);
        static void BeginChange(const PropertyDrawerContext& context, PropertyDrawerFeedback& feedback);

    private:
        bool m_isOpened = true;
        SR_UTILS_NS::StringAtom m_lastDataType;
        ObjectPropertyDrawer::Ptr m_dataDrawer;

    };
}

#endif //SR_ENGINE_GUI_ASSET_SLOT_PROPERTY_DRAWER_H
