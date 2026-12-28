#include <App/StartPage.h>
#include <App/App.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKImageFrame.h>
#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Ream/RImage.h>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace VY;

static constexpr float TileWidth { 92.f }, TileGap { 12.f }, SquareSize { 64.f };
static constexpr int Columns { 7 };
static constexpr size_t MaxFrequent { 14 };

/// A site: its icon on a white square, or its first letter on a gray one, and its name below.
class StartPage::Tile final : public AKPressable
{
public:
    Tile(StartPage &page, const Site &site, bool favorite, AKNode *parent) noexcept :
        AKPressable(CZBorderRadius::Make(10), parent), m_page(page), m_uri(site.uri), m_favorite(favorite)
    {
        layout().setWidth(TileWidth);
        layout().setFlexDirection(YGFlexDirectionColumn);
        layout().setAlignItems(YGAlignCenter);
        layout().setPadding(YGEdgeVertical, 8.f);
        layout().setGap(YGGutterRow, 7.f);

        m_square.setPassive();
        m_square.layout().setWidth(SquareSize);
        m_square.layout().setHeight(SquareSize);
        m_square.layout().setAlignItems(YGAlignCenter);
        m_square.layout().setJustifyContent(YGJustifyCenter);
        m_square.setStrokeWidth(1);
        m_square.setStrokeColor(CZAdaptiveColor(0x1A000000, 0x1FFFFFFF));

        const std::string host { App::HostOf(site.uri) };
        const char *first { host.empty() ? "?" : host.c_str() };
        m_letter.setPassive();
        m_letter.setText(std::string(1, char(std::toupper(static_cast<unsigned char>(*first)))));
        m_letter.setFontSize(30.f);
        m_letter.setTextColor(CZAdaptiveColor(0x8C000000, 0xB3FFFFFF));

        m_name.setPassive();
        m_name.setText(site.title.empty() ? host : site.title);
        m_name.setFontSize(11.f);
        m_name.setTruncates(true);
        m_name.setTextColor(AKTheme::Label);
        m_name.layout().setMaxWidth(TileWidth - 8.f);

        Library::Get()->onIconsChanged.subscribe(this, [this]{ updateIcon(); });
        updateIcon();
        updateState();
    }

protected:
    void updateState() noexcept override
    {
        setBackgroundColor(hovered() ? CZAdaptiveColor(0x0F000000, 0x14FFFFFF) : CZAdaptiveColor(0));
    }

    void clicked(const CZPointerButtonEvent &) noexcept override { m_page.onOpen.notify(std::string(m_uri)); }

    void pointerButtonEvent(const CZPointerButtonEvent &e) override
    {
        AKPressable::pointerButtonEvent(e);

        if (e.button == BTN_RIGHT && e.pressed)
            m_page.onContextMenu.notify(m_uri, m_favorite, e);
        else if (e.button == BTN_MIDDLE && !e.pressed)
            m_page.onOpenInTab.notify(std::string(m_uri));
    }

private:
    void updateIcon() noexcept
    {
        const auto image { Library::Get()->icon(m_uri) };
        m_letter.setVisible(!image);
        m_icon.setVisible(bool(image));
        m_square.setBackgroundColor(image ? CZAdaptiveColor(0xFFFFFFFF, 0xFFF2F2F2) : CZAdaptiveColor(0xFFDEDEE2, 0xFF4A4A4E));

        if (!image)
            return;

        // Small ones aren't stretched much
        const float side { std::clamp(float(image->size().width()), 32.f, 40.f) };
        m_icon.layout().setWidth(side);
        m_icon.layout().setHeight(side);
        m_icon.setImage(image);
    }

    StartPage &m_page;
    std::string m_uri;
    bool m_favorite;
    AKRoundSolidColor m_square { CZAdaptiveColor(0), CZBorderRadius::Make(14), this };
    AKImageFrame m_icon { &m_square };
    AKText m_letter { "", &m_square };
    AKText m_name { "", this };
};

StartPage::Section::Section(const std::string &text, AKNode *parent) noexcept :
    box(YGFlexDirectionColumn, false, parent), title(text, &box), grid(YGFlexDirectionRow, false, &box)
{
    title.setPassive();
    title.setFontSize(17.f);
    title.setFontStyle(SkFontStyle(SkFontStyle::kBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    title.setTextColor(AKTheme::Label);
    title.layout().setMargin(YGEdgeLeft, 14.f);
    title.layout().setMargin(YGEdgeBottom, 8.f);
    box.layout().setMargin(YGEdgeBottom, 26.f);
    box.layout().setWidthPercent(100.f);
    grid.layout().setFlexWrap(YGWrapWrap);
    grid.layout().setGap(YGGutterAll, TileGap);
}

StartPage::StartPage(AKNode *parent) noexcept : AKSolidColor(CZAdaptiveColor(0xFFF5F5F7, 0xFF1E1E1E), parent)
{
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setPosition(YGEdgeAll, 0.f);
    enableChildrenClipping(true);

    m_scroll.layout().setWidthPercent(100.f);
    m_scroll.layout().setHeightPercent(100.f);
    m_page.layout().setWidthPercent(100.f);
    m_page.layout().setAlignItems(YGAlignCenter);
    m_page.layout().setPadding(YGEdgeHorizontal, 24.f);
    m_column.layout().setWidthPercent(100.f);
    m_column.layout().setMaxWidth(Columns * TileWidth + (Columns - 1) * TileGap);

    m_empty.setPassive();
    m_empty.setText("The pages you add with Bookmarks > Add Bookmark appear here.");
    m_empty.setFontSize(13.f);
    m_empty.setTextColor(AKTheme::SecondaryLabel);
    m_empty.layout().setMargin(YGEdgeLeft, 14.f);

    // Not for each page loaded in other tabs
    m_fillTimer.setCallback([this](CZTimer*){ fill(); });
    Library::Get()->onBookmarksChanged.subscribe(this, [this]{ m_fillTimer.start(0); });
    Library::Get()->onHistoryChanged.subscribe(this, [this]{ m_fillTimer.start(500); });
    fill();
}

StartPage::~StartPage() noexcept = default;

void StartPage::setTopInset(float inset) noexcept { m_page.layout().setPadding(YGEdgeTop, inset + 36.f); }

void StartPage::fillSection(Section &section, const std::vector<Site> &sites, bool favorites) noexcept
{
    section.tiles.clear();

    for (const Site &site : sites)
        section.tiles.emplace_back(std::make_unique<Tile>(*this, site, favorites, &section.grid));
}

void StartPage::fill() noexcept
{
    const auto frequent { Library::Get()->frequent(MaxFrequent) };
    fillSection(m_favorites, Library::Get()->bookmarks(), true);
    fillSection(m_frequent, frequent, false);
    m_empty.setVisible(m_favorites.tiles.empty());
    m_frequent.box.setVisible(!frequent.empty());
}
