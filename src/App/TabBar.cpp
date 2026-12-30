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
            if (place.tab == m_lifted)
                continue;

            place.now.left = std::lerp(place.from.left, place.to.left, t);
            place.now.right = std::lerp(place.from.right, place.to.right, t);
        }

        place();
    });

    m_spring.onUpdate.subscribe(this, [this](CZAnimation*){ place(); });
    m_spring.onFinish.subscribe(this, [this](CZAnimation*){
        if (!m_held)
            m_lifted = nullptr;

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

    if (std::find(buttons.begin(), buttons.end(), m_lifted) == buttons.end())
    {
        m_lifted = nullptr;
        m_held = false;
    }

    retarget(!resized && !first);
}

void TabBar::forget(TabButton *tab) noexcept
{
    std::erase_if(m_places, [tab](const Place &place){ return place.tab == tab; });

    if (m_lifted == tab)
    {
        m_lifted = nullptr;
        m_held = false;
    }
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
        m_spring.pause();

        if (!m_held)
            m_lifted = nullptr;

        for (Place &place : m_places)
            place.from = place.now = place.to;
    }
    else if (changed)
        restart();

    place();
}

/// The ones that aren't lifted, from where they are.
void TabBar::restart() noexcept
{
    for (Place &place : m_places)
        place.from = place.now;

    if (m_animation.isRunning())
        m_animation.reset();
    else
        m_animation.start();
}

TabBar::Place *TabBar::lifted() noexcept
{
    const auto it { std::find_if(m_places.begin(), m_places.end(), [this](const Place &place){ return m_lifted && place.tab == m_lifted; }) };
    return it == m_places.end() ? nullptr : &*it;
}

/// Where the lifted one goes: the pointer takes it anywhere between the others like it, and a bit further.
TabBar::Span TabBar::aim(const Place &place) const noexcept
{
    static constexpr float Stretch { 14.f };

    if (!m_held)
        return place.to;

    const bool pinned { place.tab->pinned() };
    const float pins { float(pinnedCount()) * TabButton::PinnedWidth }, width { pinned ? TabButton::PinnedWidth : wideWidth() };
    const float start { pinned ? 0.f : pins }, end { std::max(start, (pinned ? pins : m_width) - width) };
    const float left { m_dragX - m_grab * width }, held { std::clamp(left, start, end) }, past { std::abs(left - held) };
    const float at { held + std::copysign(Stretch * past / (past + 2.f * Stretch), left - held) };
    return { at, at + width };
}

/// The lifted one goes from where it is to its new aim.
void TabBar::bounce(const Place &place) noexcept
{
    m_aim = aim(place);
    m_off = { place.now.left - m_aim.left, place.now.right - m_aim.right };
    m_spring.setVelocity(0.);

    if (m_spring.isRunning())
        m_spring.reset();
    else
        m_spring.start();
}

void TabBar::drag(TabButton *tab, float x, float grab) noexcept
{
    const bool taken { !m_held || m_lifted != tab };

    // The previous one goes on like the others
    if (m_lifted && m_lifted != tab)
        restart();

    m_lifted = tab;
    m_held = true;
    m_dragX = x;
    m_grab = grab;

    if (const Place *it { taken ? lifted() : nullptr })
        bounce(*it);

    place();
}

void TabBar::drop() noexcept
{
    if (!std::exchange(m_held, false))
        return;

    if (const Place *it { lifted() })
        bounce(*it);
}

void TabBar::place() noexcept
{
    Span over;

    if (Place *it { lifted() })
    {
        const Span to { aim(*it) };

        // It was pinned or unpinned, or its place is another one now. Otherwise only the pointer moved, and it goes with it
        if (std::abs((to.right - to.left) - (m_aim.right - m_aim.left)) > 0.01f || (!m_held && std::abs(to.left - m_aim.left) > 0.01f))
            bounce(*it);

        m_aim = to;
        const float left { m_spring.isRunning() ? 1.f - float(m_spring.value()) : 0.f };
        it->now = { to.left + m_off.left * left, to.right + m_off.right * left };

        // Not too narrow when it bounces
        const float lacking { std::max((to.right - to.left) * 0.85f - (it->now.right - it->now.left), 0.f) };
        it->now.left -= lacking * m_grab;
        it->now.right += lacking * (1.f - m_grab);
        over = { std::round(it->now.left), std::round(it->now.right) };
    }

    std::vector<Part> shown;

    for (Place &place : m_places)
    {
        const Span whole { std::round(place.now.left), std::round(place.now.right) };
        Span span { whole };

        // It covers the others: they're only seen at the side where there's more of them
        if (m_lifted && place.tab != m_lifted && span.left < over.right && span.right > over.left)
        {
            if (over.left - span.left > span.right - over.right)
                span.right = std::max(over.left, span.left);
            else
                span.left = std::min(over.right, span.right);
        }

        place.tab->setSpan(span.left, span.right - span.left, whole.left - span.left, whole.right - whole.left);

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
