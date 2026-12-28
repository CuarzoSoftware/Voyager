#include <App/Suggestions.h>
#include <App/App.h>
#include <App/SiteIcon.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace VY;

static constexpr size_t MaxSites { 7 };

class Suggestions::Row final : public AKRoundSolidColor
{
public:
    Row(Suggestions &panel, int index, const std::string &uri, const std::string &name, const std::string &where, bool search) noexcept :
        AKRoundSolidColor(CZAdaptiveColor(0), CZBorderRadius::Make(5), &panel), uri(uri), m_panel(panel), m_index(index)
    {
        layout().setFlexDirection(YGFlexDirectionRow);
        layout().setAlignItems(YGAlignCenter);
        layout().setHeight(26.f);
        layout().setPadding(YGEdgeHorizontal, 8.f);
        layout().setGap(YGGutterColumn, 7.f);

        if (search)
            m_icon.icon.setIconFromName("search");
        else
            m_icon.setURI(uri);

        for (AKText *text : { &m_name, &m_where })
        {
            text->setPassive();
            text->setFontSize(13.f);
            text->setTruncates(true);
            text->layout().setFlexShrink(1.f);
        }

        m_name.setText(name);
        m_where.setText(where.empty() ? "" : "— " + where);
        m_where.setVisible(!where.empty());
        m_where.layout().setFlexShrink(4.f);
        setSelected(false);
    }

    void setSelected(bool selected) noexcept
    {
        setBackgroundColor(selected ? AKTheme::ControlAccent : CZAdaptiveColor(0));
        m_name.setTextColor(selected ? AKTheme::White : AKTheme::Label);
        m_where.setTextColor(selected ? CZAdaptiveColor(0xCCFFFFFF) : AKTheme::SecondaryLabel);
        m_icon.setIconColor(selected ? AKTheme::White : AKTheme::SecondaryLabel);
    }

    const std::string uri;

protected:
    // With the press: it takes the keyboard focus from the field, which closes the panel
    void pointerButtonEvent(const CZPointerButtonEvent &e) override
    {
        AKRoundSolidColor::pointerButtonEvent(e);

        if (e.button == BTN_LEFT && e.pressed)
            m_panel.onChosen.notify(std::string(uri));
    }

    // Not when it only appears below the pointer
    void pointerMoveEvent(const CZPointerMoveEvent &e) override
    {
        AKRoundSolidColor::pointerMoveEvent(e);
        m_panel.select(m_index);
    }

private:
    Suggestions &m_panel;
    int m_index;
    SiteIcon m_icon { 16, this };
    AKText m_name { "", this }, m_where { "", this };
};

Suggestions::Suggestions(AKNode *parent) noexcept : AKRoundSolidColor(CZAdaptiveColor(0), CZBorderRadius::Make(8), parent)
{
    setStrokeColor(CZAdaptiveColor(0x33000000, 0x33FFFFFF));
    setStrokeWidth(1);
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setFlexDirection(YGFlexDirectionColumn);
    layout().setPadding(YGEdgeAll, 5.f);
    setCursor(CZCursorShape::Default);
    setVisible(false);
    addBackgroundEffect(&m_blur);
    m_blur.setMaterial(CZColorScheme::Light, { 1.8f, { 0.97f, 0.97f, 0.975f, 0.88f } });
    m_blur.setMaterial(CZColorScheme::Dark, { 1.8f, { 0.14f, 0.14f, 0.15f, 0.88f } });
    onLayoutChanged.subscribe(this, [this](const CZLayoutEvent&){
        const SkISize size { SkISize::Make(Int32(layout().calculatedWidth()), Int32(layout().calculatedHeight())) };
        m_blur.setRoundRectClip(CZRRect(SkIRect::MakeSize(size), 8, 8, 8, 8));
    });
}

Suggestions::~Suggestions() noexcept = default;

void Suggestions::addTitle(const std::string &title) noexcept
{
    auto text { std::make_unique<AKText>(title, this) };
    text->setPassive();
    text->setFontSize(11.f);
    text->setTextColor(AKTheme::SecondaryLabel);
    text->setFontStyle(SkFontStyle(SkFontStyle::kSemiBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    text->layout().setMargin(YGEdgeLeft, 8.f);
    text->layout().setMargin(YGEdgeTop, 6.f);
    text->layout().setMargin(YGEdgeBottom, 3.f);
    m_titles.emplace_back(std::move(text));
}

void Suggestions::setText(const std::string &text) noexcept
{
    m_rows.clear();
    m_titles.clear();
    m_selected = -1;
    setVisible(!text.empty());

    if (text.empty())
        return;

    // Where Enter goes, first
    const std::string address { App::AddressFor(text) }, search { App::AddressFor("? " + text) };
    int index { 0 };

    if (App::SearchOf(address).empty() && !address.empty())
        m_rows.emplace_back(std::make_unique<Row>(*this, index++, address, "Go to “" + text + "”", "", false));

    addTitle(App::CurrentEngine().name + " Search");
    m_rows.emplace_back(std::make_unique<Row>(*this, index++, search, text, "", true));

    if (const auto sites { Library::Get()->matches(text, MaxSites) }; !sites.empty())
    {
        addTitle("Bookmarks and History");

        for (const Site &site : sites)
            m_rows.emplace_back(std::make_unique<Row>(*this, index++, site.uri, site.name(), App::HostOf(site.uri), false));
    }
}

void Suggestions::select(int index) noexcept
{
    if (index == m_selected)
        return;

    m_selected = index;

    for (size_t i = 0; i < m_rows.size(); i++)
        m_rows[i]->setSelected(int(i) == index);
}

void Suggestions::step(int by) noexcept
{
    const int count { int(m_rows.size()) };

    if (count > 0)
        select(m_selected < 0 ? (by > 0 ? 0 : count - 1) : (m_selected + by + count) % count);
}

std::string Suggestions::selected() const noexcept { return visible() && m_selected >= 0 ? m_rows[size_t(m_selected)]->uri : ""; }
