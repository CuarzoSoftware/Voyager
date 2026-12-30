#include <App/DownloadsButton.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/skia/core/SkPath.h>
#include <algorithm>
#include <cmath>

using namespace CZ;
using namespace VY;

static constexpr UInt32 StepMs { 16 };
static constexpr float StepAngle { 360.f * StepMs / 1000.f }, PieceAngle { 90.f }; // Around in a second

DownloadsButton::DownloadsButton(AKNode *parent) noexcept : AKToolbarButton("arrow_circle_down", parent)
{
    // Over the icon, in the middle too
    m_ring.setPassive();
    m_ring.layout().setPositionType(YGPositionTypeAbsolute);
    m_ring.layout().setPosition(YGEdgeLeft, (Width - IconSize) * 0.5f);
    m_ring.layout().setPosition(YGEdgeTop, (Height - IconSize) * 0.5f);
    m_ring.layout().setWidth(IconSize);
    m_ring.layout().setHeight(IconSize);
    m_ring.setVisible(false);
    m_timer.setCallback([this](CZTimer*){ step(); });
}

void DownloadsButton::setRunning(bool running, std::optional<double> progress) noexcept
{
    icon.setVisible(!running);
    m_ring.setVisible(running);
    const bool spins { running && !progress };

    if (progress)
        set(0.f, 360.f * float(std::clamp(*progress, 0., 1.)));

    if (spins == m_spinning)
        return;

    m_spinning = spins;

    if (spins)
    {
        set(0.f, PieceAngle);
        m_timer.start(StepMs);
    }
    else
        m_timer.stop();
}

void DownloadsButton::set(float start, float sweep) noexcept
{
    if (m_ring.start == start && m_ring.sweep == sweep)
        return;

    m_ring.start = start;
    m_ring.sweep = sweep;
    m_ring.redraw();
}

void DownloadsButton::step() noexcept
{
    if (!m_spinning)
        return;

    set(std::fmod(m_ring.start + StepAngle, 360.f), PieceAngle);
    m_timer.start(StepMs);
}

void DownloadsButton::Ring::draw(SkCanvas &c, const SkSize &size)
{
    // The icon's own measures: it's drawn in a square of 24
    c.scale(size.width() / 24.f, size.height() / 24.f);
    const SkRect circle { SkRect::MakeLTRB(3.f, 3.f, 21.f, 21.f) };
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(2.f);

    paint.setColor(AKTheme::SecondaryLabel.resolve(colorScheme()));
    SkPath arrow; // Only one: the color is translucent
    arrow.moveTo(12.f, 8.f);
    arrow.lineTo(12.f, 14.6f);
    arrow.moveTo(8.7f, 11.3f);
    arrow.lineTo(12.f, 14.6f);
    arrow.lineTo(15.3f, 11.3f);
    c.drawPath(arrow, paint);

    paint.setColor(AKTheme::SystemFill.resolve(colorScheme()));
    c.drawOval(circle, paint);

    if (sweep <= 0.f)
        return;

    paint.setStrokeCap(SkPaint::kRound_Cap);
    paint.setColor(AKTheme::ControlAccent.resolve(colorScheme()));
    c.drawArc(circle, start - 90.f, sweep, false, paint);
}
