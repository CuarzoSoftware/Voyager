#ifndef VY_STARTPAGE_H
#define VY_STARTPAGE_H

#include <App/Library.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKScroll.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZTimer.h>
#include <memory>
#include <string>
#include <vector>

namespace VY
{
    /// What a new tab shows: the favorites (the bookmarks) and the sites visited the most.
    class StartPage final : public CZ::AKSolidColor
    {
    public:
        StartPage(CZ::AKNode *parent) noexcept;
        ~StartPage() noexcept;

        /// The height covered by the toolbar: its contents start below it, and go under it when it's scrolled.
        void setTopInset(float inset) noexcept;

        CZ::CZSignal<const std::string&> onOpen;
        CZ::CZSignal<const std::string&> onOpenInTab; ///< Clicked with the middle button
        CZ::CZSignal<const std::string&, bool /*favorite*/, const CZ::CZPointerButtonEvent&> onContextMenu;

    private:
        class Tile;
        struct Section
        {
            Section(const std::string &title, CZ::AKNode *parent) noexcept;
            CZ::AKContainer box;
            CZ::AKText title;
            CZ::AKContainer grid;
            std::vector<std::unique_ptr<Tile>> tiles;
        };

        void fill() noexcept;
        void fillSection(Section &section, const std::vector<Site> &sites, bool favorites) noexcept;

        CZ::AKScroll m_scroll { this };
        CZ::AKContainer m_page { YGFlexDirectionColumn, false, &m_scroll };
        CZ::AKContainer m_column { YGFlexDirectionColumn, false, &m_page };
        Section m_favorites { "Favorites", &m_column }, m_frequent { "Frequently Visited", &m_column };
        CZ::AKText m_empty { "", &m_favorites.box };
        CZ::CZTimer m_fillTimer;
    };
}

#endif // VY_STARTPAGE_H
