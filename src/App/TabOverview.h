#ifndef VY_TABOVERVIEW_H
#define VY_TABOVERVIEW_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKScroll.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Ream/Ream.h>
#include <memory>
#include <string>
#include <vector>

namespace VY
{
    /// All the tabs of a window at once, with a picture of each page.
    class TabOverview final : public CZ::AKSolidColor
    {
    public:
        struct Item
        {
            void *tab { nullptr };
            std::string uri, title;
            std::shared_ptr<CZ::RImage> picture;
            bool selected { false };
        };

        /// In pixels, enough for 2x screens.
        static constexpr CZ::Int32 PictureWidth { 520 };

        TabOverview(CZ::AKNode *parent) noexcept;
        ~TabOverview() noexcept;

        void setTopInset(float inset) noexcept;
        void setItems(const std::vector<Item> &items) noexcept;
        void setPicture(void *tab, std::shared_ptr<CZ::RImage> picture) noexcept;

        CZ::CZSignal<void*> onChosen, onClose;

    private:
        class Tile;
        CZ::AKScroll m_scroll { this };
        CZ::AKContainer m_grid { YGFlexDirectionRow, false, &m_scroll };
        std::vector<std::unique_ptr<Tile>> m_tiles;
    };
}

#endif // VY_TABOVERVIEW_H
