#ifndef VY_TABBUTTON_H
#define VY_TABBUTTON_H

#include <App/Capture.h>
#include <App/SiteIcon.h>
#include <App/SiteMark.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZSignal.h>
#include <memory>
#include <vector>

namespace VY
{
    /// A tab in the tab bar, like Safari's: from edge to edge, with its page's icon and title in the center. The one shown
    /// looks like a part of the toolbar, the others are sunken. Pinned ones only have a mark.
    class TabButton final : public CZ::AKPressable
    {
    public:
        static constexpr float Height { 28.f }, PinnedWidth { 40.f };
        static constexpr CZ::CZAdaptiveColor Background { 0x0F000000, 0x59000000 }; ///< If it isn't selected
        static constexpr CZ::CZAdaptiveColor TopShadow[] { { 0x1F000000, 0x59000000 }, { 0x0B000000, 0x26000000 }, { 0x04000000, 0x0F000000 } }; ///< Of each pixel

        TabButton(CZ::AKNode *parent) noexcept;

        void setSelected(bool selected) noexcept;
        void setPage(const std::string &uri, const std::string &title) noexcept;
        void setPinned(bool pinned) noexcept;

        /// Where it is in the bar, see TabBar.
        /// @param left, width   The part that's seen
        /// @param offset, whole Where the whole tab starts from there, and its width: what it has stays in its place when it's covered
        void setSpan(float left, float width, float offset, float whole) noexcept;
        bool selected() const noexcept { return m_selected; }
        bool pinned() const noexcept { return m_pinned; }
        void setAudible(bool playing, bool muted) noexcept;
        void setCapture(const Capture &capture) noexcept; ///< Shown instead of the speaker

        CZ::AKIconButton close { "close", 18, this };
        CZ::CZSignal<> onPress;                                    ///< Shown with the press, as it may be dragged then
        CZ::CZSignal<const CZ::CZPointerButtonEvent&> onContextMenu;
        CZ::CZSignal<> onMiddleClick;
        CZ::CZSignal<float> onDrag;                                ///< Where it was pressed, from 0 (its left) to 1
        CZ::CZSignal<> onDragEnd;

    protected:
        void updateState() noexcept override;
        void pointerButtonEvent(const CZ::CZPointerButtonEvent &e) override;
        void pointerMoveEvent(const CZ::CZPointerMoveEvent &e) override;

    private:
        CZ::AKContainer m_box { YGFlexDirectionRow, false, this };
        SiteIcon m_icon { 16, &m_box };
        CZ::AKText m_title { "", &m_box };
        CZ::AKFontIcon m_audio { "volume_up", 14, this };
        CZ::AKContainer m_markBox { YGFlexDirectionRow, false, this };
        SiteMark m_mark { &m_markBox };
        std::vector<std::unique_ptr<CZ::AKSolidColor>> m_shadows; // The toolbar's, at its top
        float m_pressX { 0.f }, m_grab { 0.f }, m_hidden { 0.f }; // m_hidden: what's covered at its right
        Capture m_capture;
        bool m_playing { false }, m_muted { false };
        void updateSign() noexcept;
        void placeSign() noexcept;
        bool m_selected { false }, m_pinned { false }, m_pressed { false }, m_dragging { false };
    };
}

#endif // VY_TABBUTTON_H
