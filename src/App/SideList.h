#ifndef VY_SIDELIST_H
#define VY_SIDELIST_H

#include <App/Library.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKSearchField.h>
#include <CZ/AK/Nodes/AKSidebarList.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZTimer.h>
#include <string>
#include <vector>

namespace VY
{
    /// What the sidebar shows: the tabs of the window, or the bookmarks or the history once they're chosen at its bottom.
    class SideList final : public CZ::AKContainer
    {
    public:
        enum Mode { Tabs, Bookmarks, History };

        struct Tab
        {
            void *tab { nullptr };
            std::string uri, title;
            bool selected { false };
        };

        SideList(CZ::AKNode *parent) noexcept;

        void setTabs(const std::vector<Tab> &tabs) noexcept;
        void setMode(Mode mode) noexcept;
        Mode mode() const noexcept { return m_mode; }

        CZ::CZSignal<void*> onTab, onCloseTab;
        CZ::CZSignal<const std::string&> onOpen;
        CZ::CZSignal<const std::string&, bool /*favorite*/, const CZ::CZPointerButtonEvent&> onContextMenu;

    private:
        void fillTabs() noexcept;
        void fillPages() noexcept;
        void updateIcons() noexcept;

        CZ::AKSidebarList m_tabs { this };
        CZ::AKContainer m_header { YGFlexDirectionRow, false, this };
        CZ::AKIconButton m_back { "chevron_left", 22, &m_header };
        CZ::AKText m_title { "", &m_header };
        CZ::AKSearchField m_search { "Search", this };
        CZ::AKSidebarList m_pages { this };
        CZ::AKSidebarList m_collections { this };
        std::vector<Tab> m_items;
        CZ::CZTimer m_fillTimer;
        Mode m_mode { Tabs };
    };
}

#endif // VY_SIDELIST_H
