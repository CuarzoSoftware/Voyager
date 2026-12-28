#include <App/TabBar.h>
#include <CZ/Core/CZEase.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <algorithm>
#include <cmath>

using namespace CZ;
using namespace VY;

static constexpr UInt32 Duration { 240 };
static constexpr CZAdaptiveColor SideShadow[] { { 0x12000000, 0x40000000 }, { 0x06000000, 0x17000000 } }; // Of each pixel, away from the selected tab

/// A column of a pixel, over the tabs.
static std::unique_ptr<AKSolidColor> MakeColumn(const CZAdaptiveColor &color, AKNode *parent) noexcept
{
    auto column { std::make_unique<AKSolidColor>(color, parent) };
    column->setPassive();
    column->setVisible(false);
    column->layout().setPositionType(YGPositionTypeAbsolute);
    column->layout().setPosition(YGEdgeVertical, 0.f);
    column->layout().setWidth(1.f);
    return column;
}

TabBar::TabBar(AKNode *parent) noexcept : AKContainer(YGFlexDirectionRow, true, parent)
{
    layout().setHeight(TabButton::Height);
    layout().setFlexShrink(0.f);
    tabs.layout().setPositionType(YGPositionTypeAbsolute);
    tabs.layout().setPosition(YGEdgeAll, 0.f);

    for (size_t i : { 1, 0, 0, 1 })
        m_shadows.emplace_back(MakeColumn(SideShadow[i], this));

    m_animation.setDuration(Duration);
    m_animation.onUpdate.subscribe(this, [this](CZAnimation *animation){
        const float t { float(CZEase::OutCubic(std::clamp(animation->value(), 0., 1.))) };

        for (Place &place : m_places)
        {
            place.now.left = std::lerp(place.from.left, place.to.left, t);
            place.now.right = std::lerp(place.from.right, place.to.right, t);
        }

        place();
    });
}

TabBar::Gap::Gap(AKNode *parent) noexcept : color(TabButton::Background, parent)
{
    color.setPassive();
    color.layout().setPositionType(YGPositionTypeAbsolute);
    color.layout().setPosition(YGEdgeVertical, 0.f);

    for (const CZAdaptiveColor &shade : TabButton::TopShadow)
    {
        auto &line { *shadow.emplace_back(std::make_unique<AKSolidColor>(shade, &color)) };
        line.setPassive();
        line.layout().setPositionType(YGPositionTypeAbsolute);
        line.layout().setPosition(YGEdgeHorizontal, 0.f);
        line.layout().setPosition(YGEdgeTop, float(shadow.size() - 1));
        line.layout().setHeight(1.f);
    }
}

size_t TabBar::pinnedCount() const noexcept
{
    return size_t(std::count_if(m_places.begin(), m_places.end(), [](const Place &place){ return place.tab->pinned(); }));
}

float TabBar::wideWidth() const noexcept
{
    const size_t pinned { pinnedCount() };
    return std::max(m_width - float(pinned) * TabButton::PinnedWidth, 0.f) / float(std::max<size_t>(m_places.size() - pinned, 1));
}

TabBar::Span TabBar::target(size_t index) const noexcept
{
    const size_t pinned { pinnedCount() };

    if (index < pinned)
        return { float(index) * TabButton::PinnedWidth, float(index + 1) * TabButton::PinnedWidth };

    const float start { float(pinned) * TabButton::PinnedWidth }, wide { wideWidth() };
    return { start + float(index - pinned) * wide, start + float(index - pinned + 1) * wide };
}

void TabBar::arrange(std::vector<TabButton*> buttons, float width) noexcept
{
    const bool resized { width != m_width }, first { m_places.empty() };
    m_width = width;
    std::vector<Place> places;

    for (TabButton *tab : buttons)
    {
        const auto old { std::find_if(m_places.begin(), m_places.end(), [tab](const Place &place){ return place.tab == tab; }) };

        if (old != m_places.end())
        {
            places.emplace_back(*old);
            continue;
        }

        // It grows from the end of the previous one
        const float at { places.empty() ? 0.f : places.back().now.right };
        places.emplace_back(Place { tab, { at, at }, { at, at }, { at, at } });
    }

    m_places = std::move(places);

    if (std::find(buttons.begin(), buttons.end(), m_dragged) == buttons.end())
        m_dragged = nullptr;

    retarget(!resized && !first);
}

void TabBar::forget(TabButton *tab) noexcept
{
    std::erase_if(m_places, [tab](const Place &place){ return place.tab == tab; });

    if (m_dragged == tab)
        m_dragged = nullptr;
}

void TabBar::retarget(bool animated) noexcept
{
    bool changed { false };

    for (size_t i = 0; i < m_places.size(); i++)
    {
        const Span to { target(i) };
        changed |= std::abs(to.left - m_places[i].to.left) > 0.01f || std::abs(to.right - m_places[i].to.right) > 0.01f;
        m_places[i].to = to;
    }

    if (!animated)
    {
        m_animation.pause();

        for (Place &place : m_places)
            place.from = place.now = place.to;
    }
    else if (changed)
    {
        for (Place &place : m_places)
            place.from = place.now;

        if (m_animation.isRunning())
            m_animation.reset();
        else
            m_animation.start();
    }

    place();
}

void TabBar::drag(TabButton *tab, float x, float grab) noexcept
{
    m_dragged = tab;
    m_dragX = x;
    m_grab = grab;
    place();
}

void TabBar::drop() noexcept
{
    if (!std::exchange(m_dragged, nullptr))
        return;

    // From where it was left
    for (Place &place : m_places)
        place.from = place.now;

    if (m_animation.isRunning())
        m_animation.reset();
    else
        m_animation.start();
}

void TabBar::place() noexcept
{
    Span over;

    // The pointer takes it anywhere between the others like it
    if (const auto it { std::find_if(m_places.begin(), m_places.end(), [this](const Place &place){ return place.tab == m_dragged; }) }; it != m_places.end())
    {
        const size_t pinned { pinnedCount() };
        const float width { it->now.right - it->now.left };
        const float start { m_dragged->pinned() ? 0.f : float(pinned) * TabButton::PinnedWidth };
        const float end { m_dragged->pinned() ? float(pinned) * TabButton::PinnedWidth : m_width };
        const float left { std::clamp(m_dragX - m_grab * width, start, std::max(start, end - width)) };
        it->now = over = { left, left + width };
    }

    std::vector<Part> shown;

    for (Place &place : m_places)
    {
        Span span { place.now };

        // It covers the others: they're only seen at the side where there's more of them
        if (place.tab != m_dragged && m_dragged && span.left < over.right && span.right > over.left)
        {
            if (over.left - span.left > span.right - over.right)
                span.right = std::max(over.left, span.left);
            else
                span.left = std::min(over.right, span.right);
        }

        span = { std::round(span.left), std::round(span.right) };
        place.tab->setSpan(span.left, span.right - span.left);
        
        if (span.right - span.left >= 1.f)
            shown.emplace_back(Part { span, place.tab->selected() });
    }

    std::sort(shown.begin(), shown.end(), [](const Part &a, const Part &b){ return a.span.left < b.span.left; });
    shown.emplace_back(Part { { m_width, m_width }, false });
    std::vector<Part> parts; // Also the gaps
    float end { 0.f };
    size_t gaps { 0 };

    for (const Part &part : shown)
    {
        if (part.span.left - end >= 1.f)
        {
            if (gaps == m_gaps.size())
                m_gaps.emplace_back(std::make_unique<Gap>(&tabs));

            AKSolidColor &gap { m_gaps[gaps++]->color };
            gap.layout().setPosition(YGEdgeLeft, end);
            gap.layout().setWidth(part.span.left - end);
            gap.setVisible(true);
            parts.emplace_back(Part { { end, part.span.left }, false });
        }

        if (part.span.right > part.span.left)
            parts.emplace_back(part);

        end = std::max(end, part.span.right);
    }

    for (; gaps < m_gaps.size(); gaps++)
        m_gaps[gaps]->color.setVisible(false);

    separate(parts);
}

/// A shadow at the sides of the selected tab, a line between the others.
void TabBar::separate(const std::vector<Part> &parts) noexcept
{
    const auto show { [](AKSolidColor &column, float left){
        column.layout().setPosition(YGEdgeLeft, left);
        column.setVisible(true);
    } };

    for (const auto &shadow : m_shadows)
        shadow->setVisible(false);

    size_t lines { 0 };

    for (size_t i = 1; i < parts.size(); i++)
    {
        const float at { parts[i].span.left };

        if (parts[i].selected)
        {
            show(*m_shadows[0], at - 2.f);
            show(*m_shadows[1], at - 1.f);
        }
        else if (parts[i - 1].selected)
        {
            show(*m_shadows[2], at);
            show(*m_shadows[3], at + 1.f);
        }
        else
        {
            if (lines == m_lines.size())
                m_lines.emplace_back(MakeColumn(AKTheme::Separator, this));

            show(*m_lines[lines++], at);
        }
    }

    for (; lines < m_lines.size(); lines++)
        m_lines[lines]->setVisible(false);
}

void TabBar::layoutEvent(const CZLayoutEvent &e)
{
    AKContainer::layoutEvent(e);

    // With the window: they don't lag behind it
    if (const float width { float(worldRect().width()) }; width > 0.f && width != m_width)
    {
        m_width = width;
        retarget(false);
    }
}
