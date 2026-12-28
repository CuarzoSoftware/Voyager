#include <App/TabOverview.h>
#include <App/SiteIcon.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKImageFrame.h>
#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>

using namespace CZ;
using namespace VY;

static constexpr float TileWidth { 260.f }, PictureHeight { 168.f }, Gap { 26.f };
static constexpr UInt32 BlankSize { 56 };

class TabOverview::Tile final : public AKPressable
{
public:
    Tile(TabOverview &overview, const Item &item, AKNode *parent) noexcept :
        AKPressable(CZBorderRadius::Make(9), parent), tab(item.tab), m_overview(overview), m_selected(item.selected)
    {
        layout().setWidth(TileWidth);
        layout().setFlexDirection(YGFlexDirectionColumn);
        layout().setAlignItems(YGAlignCenter);
        layout().setGap(YGGutterRow, 9.f);

        m_frame.setPassive();
        m_frame.layout().setWidth(TileWidth);
        m_frame.layout().setHeight(PictureHeight);
        m_frame.layout().setPadding(YGEdgeAll, 3.f);
        m_picture.setPassive();
        m_picture.layout().setFlex(1.f);
        m_picture.layout().setWidthPercent(100.f);
        m_picture.setSizeMode(AKImageFrame::SizeMode::Cover);
        m_picture.setAlignment(static_cast<CZAlignment>(CZAlignTop | CZAlignLeft));
        m_site.setPassive();
        m_site.setURI(item.uri);
        m_site.layout().setPositionType(YGPositionTypeAbsolute);
        m_site.layout().setPosition(YGEdgeLeft, (TileWidth - BlankSize) / 2.f);
        m_site.layout().setPosition(YGEdgeTop, (PictureHeight - BlankSize) / 2.f);
        m_hasSite = !item.uri.empty();
        setPicture(item.picture);
        m_blank.setPassive();
        m_blank.setVisible(item.uri.empty());
        m_blank.setColor(AKTheme::TertiaryLabel);
        m_blank.layout().setPositionType(YGPositionTypeAbsolute);
        m_blank.layout().setPosition(YGEdgeLeft, (TileWidth - BlankSize) / 2.f);
        m_blank.layout().setPosition(YGEdgeTop, (PictureHeight - BlankSize) / 2.f);

        m_row.setPassive();
        m_row.layout().setAlignItems(YGAlignCenter);
        m_row.layout().setGap(YGGutterColumn, 6.f);
        m_row.layout().setMaxWidth(TileWidth - 10.f);
        m_icon.setURI(item.uri);
        m_icon.setVisible(!item.uri.empty());
        m_title.setPassive();
        m_title.setText(item.title);
        m_title.setFontSize(12.f);
        m_title.setTruncates(true);
        m_title.setTextColor(AKTheme::Label);
        m_title.layout().setFlexShrink(1.f);

        m_close.layout().setPositionType(YGPositionTypeAbsolute);
        m_close.layout().setPosition(YGEdgeLeft, 8.f);
        m_close.layout().setPosition(YGEdgeTop, 8.f);
        m_close.onClick.subscribe(this, [this](const auto &){ m_overview.onClose.notify(tab); });
        updateState();
    }

    void setPicture(std::shared_ptr<RImage> picture) noexcept
    {
        m_site.setVisible(m_hasSite && !picture);
        m_picture.setVisible(bool(picture));
        m_picture.setImage(std::move(picture));
    }

    void *const tab;

protected:
    void updateState() noexcept override
    {
        setBackgroundColor(CZAdaptiveColor(0));
        m_frame.setBackgroundColor(CZAdaptiveColor(0xFFFFFFFF, 0xFF2C2C2E));
        m_frame.setStrokeWidth(m_selected ? 3 : 1);
        m_frame.setStrokeColor(m_selected ? AKTheme::ControlAccent : hovered() ? CZAdaptiveColor(0x59000000, 0x73FFFFFF) : CZAdaptiveColor(0x26000000, 0x33FFFFFF));
        m_close.setTreeOpacity(hovered() || m_close.hovered() ? 1.f : 0.f);
    }

    void clicked(const CZPointerButtonEvent &) noexcept override
    {
        if (!m_close.isPointerOver())
            m_overview.onChosen.notify(tab);
    }

private:
    TabOverview &m_overview;
    bool m_selected, m_hasSite { false };
    AKRoundSolidColor m_frame { CZAdaptiveColor(0), CZBorderRadius::Make(9), this };
    AKImageFrame m_picture { &m_frame };
    SiteIcon m_site { Int32(BlankSize), &m_frame }; // Not shown yet: there's no picture
    AKFontIcon m_blank { "star", BlankSize, &m_frame }; // The start page: the favorites
    AKContainer m_row { YGFlexDirectionRow, false, this };
    SiteIcon m_icon { 16, &m_row };
    AKText m_title { "", &m_row };
    AKIconButton m_close { "cancel", 20, this };
};

TabOverview::TabOverview(AKNode *parent) noexcept : AKSolidColor(CZAdaptiveColor(0xFFE9E9EC, 0xFF1A1A1C), parent)
{
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setPosition(YGEdgeAll, 0.f);
    enableChildrenClipping(true);
    setVisible(false);
    m_scroll.layout().setWidthPercent(100.f);
    m_scroll.layout().setHeightPercent(100.f);
    m_grid.layout().setWidthPercent(100.f);
    m_grid.layout().setFlexWrap(YGWrapWrap);
    m_grid.layout().setJustifyContent(YGJustifyCenter);
    m_grid.layout().setGap(YGGutterAll, Gap);
    m_grid.layout().setPadding(YGEdgeAll, Gap);
}

TabOverview::~TabOverview() noexcept = default;

void TabOverview::setTopInset(float inset) noexcept { m_grid.layout().setPadding(YGEdgeTop, inset + Gap); }

void TabOverview::setItems(const std::vector<Item> &items) noexcept
{
    m_tiles.clear();

    for (const Item &item : items)
        m_tiles.emplace_back(std::make_unique<Tile>(*this, item, &m_grid));
}

void TabOverview::setPicture(void *tab, std::shared_ptr<RImage> picture) noexcept
{
    for (const auto &tile : m_tiles)
        if (tile->tab == tab)
            tile->setPicture(picture);
}
