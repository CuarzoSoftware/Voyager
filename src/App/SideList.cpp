#include <App/SideList.h>
#include <App/App.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKSidebarItem.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <ctime>

using namespace CZ;
using namespace VY;

static constexpr size_t MaxPages { 200 };

SideList::SideList(AKNode *parent) noexcept : AKContainer(YGFlexDirectionColumn, true, parent)
{
    layout().setFlex(1.f);
    layout().setMinHeight(0.f);

    for (AKSidebarList *list : { &m_tabs, &m_pages })
    {
        list->layout().setFlex(1.f);
        list->layout().setMinHeight(0.f);
    }

    m_header.layout().setAlignItems(YGAlignCenter);
    m_header.layout().setPadding(YGEdgeHorizontal, 8.f);
    m_header.layout().setGap(YGGutterColumn, 4.f);
    m_header.layout().setMargin(YGEdgeBottom, 6.f);
    m_back.onClick.subscribe(this, [this](const auto &){ setMode(Tabs); });
    m_title.setPassive();
    m_title.setFontSize(13.f);
    m_title.setFontStyle(SkFontStyle(SkFontStyle::kSemiBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    m_title.setTextColor(AKTheme::Label);
    m_search.layout().setMargin(YGEdgeHorizontal, 10.f);
    m_search.layout().setMargin(YGEdgeBottom, 8.f);
    m_search.onTextChanged.subscribe(this, [this](const std::string &){ m_fillTimer.start(0); });

    m_collections.layout().setFlexGrow(0.f);
    m_collections.layout().setFlexShrink(0.f);
    m_collections.layout().setHeight(2.f * AKSidebarItem::Height + 12.f);

    for (const auto &[text, icon, mode] : { std::tuple { "Bookmarks", "bookmark_border", Bookmarks }, { "History", "history", History } })
    {
        AKSidebarItem &item { m_collections.addItem(text, icon, CZAdaptiveColor(0)) };
        item.setIconColor(AKTheme::ControlAccent);
        item.onClicked.subscribe(this, [this, mode = mode]{ setMode(mode); });
    }

    m_fillTimer.setCallback([this](CZTimer*){ fillPages(); });
    Library::Get()->onBookmarksChanged.subscribe(this, [this]{ if (m_mode == Bookmarks) m_fillTimer.start(0); });
    Library::Get()->onHistoryChanged.subscribe(this, [this]{ if (m_mode == History) m_fillTimer.start(500); });
    Library::Get()->onIconsChanged.subscribe(this, [this]{ updateIcons(); });
    setMode(Tabs);
}

void SideList::setMode(Mode mode) noexcept
{
    m_mode = mode;
    const bool pages { mode != Tabs };
    m_tabs.setVisible(!pages);
    m_header.setVisible(pages);
    m_search.setVisible(pages);
    m_pages.setVisible(pages);
    m_title.setText(mode == Bookmarks ? "Bookmarks" : "History");
    m_search.setText("");
    const auto collections { m_collections.items() };
    m_collections.setSelectedItem(pages ? collections[mode == Bookmarks ? 0 : 1] : nullptr);

    if (pages)
        fillPages();
}

void SideList::setTabs(const std::vector<Tab> &tabs) noexcept
{
    // Only which one is shown, or a title, unless they're others
    const auto rows { m_tabs.items() };
    bool same { tabs.size() == m_items.size() && rows.size() == tabs.size() + 1 };

    for (size_t i = 0; same && i < tabs.size(); i++)
        same = tabs[i].tab == m_items[i].tab;

    m_items = tabs;

    if (!same)
        return fillTabs();

    for (size_t i = 0; i < tabs.size(); i++)
    {
        rows[i + 1]->label.setText(tabs[i].title);
        rows[i + 1]->tile.setImage(tabs[i].uri.empty() ? nullptr : Library::Get()->icon(tabs[i].uri));

        if (tabs[i].selected)
            m_tabs.setSelectedItem(rows[i + 1]);
    }
}

void SideList::fillTabs() noexcept
{
    m_tabs.clear();
    AKSidebarItem &window { m_tabs.addItem(m_items.size() == 1 ? "1 Tab" : std::to_string(m_items.size()) + " Tabs", "computer", CZAdaptiveColor(0)) };
    window.setIconColor(AKTheme::ControlAccent);
    window.setPassive();

    for (const Tab &tab : m_items)
    {
        AKSidebarItem &item { m_tabs.addItem(tab.title, "public", CZAdaptiveColor(0)) };
        item.setLevel(1);
        item.tile.setSize(16);
        item.tile.setImage(tab.uri.empty() ? nullptr : Library::Get()->icon(tab.uri));
        item.label.layout().setFlexGrow(1.f);
        item.setAccessory("close");
        item.onClicked.subscribe(this, [this, tab = tab.tab]{ onTab.notify(tab); });
        item.onAccessoryClicked.subscribe(this, [this, tab = tab.tab]{ onCloseTab.notify(tab); });

        if (tab.selected)
            m_tabs.setSelectedItem(&item);
    }
}

void SideList::updateIcons() noexcept
{
    const auto rows { m_tabs.items() };

    for (size_t i = 0; i < m_items.size() && i + 1 < rows.size(); i++)
        rows[i + 1]->tile.setImage(m_items[i].uri.empty() ? nullptr : Library::Get()->icon(m_items[i].uri));

    if (m_mode != Tabs)
        for (AKSidebarItem *row : m_pages.items())
            row->tile.setImage(Library::Get()->icon(row->id));
}

/// "Today", "Yesterday", or the date.
static std::string DayName(Int64 time) noexcept
{
    const auto day { [](std::time_t t){
        std::tm local {};
        localtime_r(&t, &local);
        local.tm_hour = 12; // Days with a change of hour
        local.tm_min = local.tm_sec = 0;
        return std::pair { std::mktime(&local), local };
    } };

    const std::time_t now { std::time(nullptr) };
    const auto [noon, date] { day(std::time_t(time)) };
    const double days { std::difftime(day(now).first, noon) / 86400. };

    if (days < 0.5)
        return "Today";
    if (days < 1.5)
        return "Yesterday";

    char text[64];
    std::strftime(text, sizeof(text), "%A, %B %-d", &date);
    return text;
}

void SideList::fillPages() noexcept
{
    if (m_mode == Tabs)
        return;

    const bool favorites { m_mode == Bookmarks };
    std::vector<Site> sites;

    if (!favorites)
        sites = Library::Get()->recent(MaxPages, m_search.text());
    else if (m_search.text().empty())
        sites = Library::Get()->bookmarks();
    else
        for (const Site &site : Library::Get()->matches(m_search.text(), MaxPages))
            if (Library::Get()->bookmarked(site.uri))
                sites.emplace_back(site);

    m_pages.clear();
    std::string day;

    for (const Site &site : sites)
    {
        if (const std::string name { favorites ? "" : DayName(site.time) }; name != day)
            m_pages.addSection(day = name);

        AKSidebarItem &item { m_pages.addItem(site.name(), "public", CZAdaptiveColor(0), site.uri) };
        item.setEmphasizesSelection(false);
        item.tile.setSize(16);
        item.tile.setImage(Library::Get()->icon(site.uri));
        item.onClicked.subscribe(this, [this, uri = site.uri]{ onOpen.notify(uri); });
        item.onContextMenu.subscribe(this, [this, favorites, uri = site.uri](const CZPointerButtonEvent &e){ onContextMenu.notify(uri, favorites, e); });
    }
}
