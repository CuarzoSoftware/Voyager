#include <App/TabButton.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/Input/AKPointer.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <CZ/Marco/Roles/MHelpTag.h>
#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace VY;

static constexpr float DragThreshold { 5.f };

TabButton::TabButton(AKNode *parent) noexcept : AKPressable(CZBorderRadius::Make(0), parent)
{
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setPosition(YGEdgeTop, 0.f);
    layout().setHeight(Height);
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setAlignItems(YGAlignCenter);
    layout().setPadding(YGEdgeHorizontal, 5.f);
    enableChildrenClipping(true);

    m_box.setPassive();
    m_box.layout().setPositionType(YGPositionTypeAbsolute);
    m_box.layout().setPosition(YGEdgeAll, 0.f);
    m_box.layout().setPadding(YGEdgeHorizontal, 26.f);
    m_box.layout().setAlignItems(YGAlignCenter);
    m_box.layout().setJustifyContent(YGJustifyCenter);
    m_box.layout().setGap(YGGutterColumn, 6.f);
    m_title.setPassive();
    m_title.setFontSize(11.5f);
    m_title.setTruncates(true);
    m_title.layout().setFlexShrink(1.f);

    m_audio.setPassive();
    m_audio.setVisible(false);
    m_audio.setColor(AKTheme::SecondaryLabel);
    m_audio.layout().setPositionType(YGPositionTypeAbsolute);
    m_audio.layout().setPosition(YGEdgeRight, 8.f);
    m_audio.layout().setPosition(YGEdgeTop, 7.f);

    for (const CZAdaptiveColor &shade : TopShadow)
    {
        auto &line { *m_shadows.emplace_back(std::make_unique<AKSolidColor>(shade, this)) };
        line.setPassive();
        line.layout().setPositionType(YGPositionTypeAbsolute);
        line.layout().setPosition(YGEdgeHorizontal, 0.f);
        line.layout().setPosition(YGEdgeTop, float(m_shadows.size() - 1));
        line.layout().setHeight(1.f);
    }

    m_markBox.setPassive();
    m_markBox.setVisible(false);
    m_markBox.layout().setPositionType(YGPositionTypeAbsolute);
    m_markBox.layout().setPosition(YGEdgeAll, 0.f);
    m_markBox.layout().setAlignItems(YGAlignCenter);
    m_markBox.layout().setJustifyContent(YGJustifyCenter);

    updateState();
}

void TabButton::setSelected(bool selected) noexcept
{
    m_selected = selected;
    updateState();
}

void TabButton::setPage(const std::string &uri, const std::string &title) noexcept
{
    m_icon.setURI(uri);
    m_icon.setVisible(!uri.empty());
    m_title.setText(title);
    m_mark.setURI(uri);
    MHelpTag::Set(this, m_pinned ? title : std::string());
}

void TabButton::setSpan(float left, float width, float offset, float whole) noexcept
{
    m_hidden = offset + whole - width;
    close.layout().setPosition(YGEdgeLeft, offset);

    for (AKContainer *box : { &m_box, &m_markBox })
    {
        box->layout().setPosition(YGEdgeLeft, offset);
        box->layout().setPosition(YGEdgeRight, -m_hidden);
    }

    placeSign();
    layout().setPosition(YGEdgeLeft, left);
    layout().setWidth(width);
    setVisible(width >= 1.f);
}

void TabButton::setPinned(bool pinned) noexcept
{
    if (m_pinned == pinned)
        return;

    m_pinned = pinned;
    m_box.setVisible(!pinned);
    m_markBox.setVisible(pinned);
    close.setVisible(!pinned);

    placeSign();
    updateState();
}

void TabButton::placeSign() noexcept
{
    // In the bottom right corner of the pinned ones, out of the mark's way as far as it can
    static constexpr float SignSize { 10.f }, SignMargin { 3.f };
    m_audio.setSize(m_pinned ? SignSize : 14);
    m_audio.layout().setPosition(YGEdgeRight, (m_pinned ? SignMargin : 8.f) - m_hidden);
    m_audio.layout().setPosition(YGEdgeTop, m_pinned ? Height - SignSize - SignMargin : 7.f);
}

void TabButton::setAudible(bool playing, bool muted) noexcept
{
    m_playing = playing;
    m_muted = muted;
    updateSign();
}

void TabButton::setCapture(const Capture &capture) noexcept
{
    m_capture = capture;
    updateSign();
}

void TabButton::updateSign() noexcept
{
    const bool capturing { m_capture.any() };
    m_audio.setVisible(capturing || m_playing || m_muted);
    m_audio.setIconFromName(capturing ? m_capture.icon() : m_muted ? "volume_off" : "volume_up");
    m_audio.setColor(capturing && m_capture.active() ? AKTheme::SystemRed : AKTheme::SecondaryLabel);
    updateState();
}

void TabButton::updateState() noexcept
{
    const bool over { hovered() || close.hovered() };
    setBackgroundColor(m_selected ? CZAdaptiveColor(0) : over ? CZAdaptiveColor(0x1F000000, 0x40000000) : Background);
    m_title.setTextColor(m_selected ? AKTheme::Label : CZAdaptiveColor(0x99000000, 0x99FFFFFF));
    m_icon.setOpacity(m_selected ? 1.f : 0.75f);
    m_mark.setSelected(m_selected);

    for (const auto &line : m_shadows)
        line->setVisible(!m_selected);

    close.setTreeOpacity(over ? 1.f : 0.f);
}

void TabButton::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKPressable::pointerButtonEvent(e);

    if (e.button == BTN_RIGHT && e.pressed)
        return onContextMenu.notify(e);

    if (e.button == BTN_MIDDLE && !e.pressed)
        return onMiddleClick.notify();

    if (e.button != BTN_LEFT)
        return;

    if (e.pressed && (m_pinned || !close.isPointerOver()))
    {
        m_pressed = true;
        m_pressX = AKApp::Get()->pointer().pos().x();
        m_grab = std::clamp((m_pressX - float(worldRect().x())) / float(std::max(worldRect().width(), 1)), 0.f, 1.f);
        onPress.notify();
    }
    else if (!e.pressed)
    {
        m_pressed = false;

        if (std::exchange(m_dragging, false))
        {
            grabPointer(false);
            onDragEnd.notify();
        }
    }
}

void TabButton::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKPressable::pointerMoveEvent(e);

    if (!m_pressed)
        return;

    const float moved { AKApp::Get()->pointer().pos().x() - m_pressX };

    if (!m_dragging && std::abs(moved) >= DragThreshold)
    {
        m_dragging = true;
        grabPointer(true);
    }

    if (m_dragging)
        onDrag.notify(m_grab);
}
