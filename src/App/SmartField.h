#ifndef VY_SMARTFIELD_H
#define VY_SMARTFIELD_H

#include <App/Capture.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/AK/Nodes/AKTextInput.h>
#include <string>

namespace VY
{
    /// The address and search field, like Safari's: it only shows the site, centered, and its whole address while it's edited.
    class SmartField final : public CZ::AKRoundSolidColor
    {
    public:
        SmartField(CZ::AKNode *parent) noexcept;

        /// The page shown, empty: none.
        /// @param failed It couldn't be loaded: nothing is said about how safe it is.
        void setPage(const std::string &uri, bool failed = false) noexcept;

        /// From 0 to 1, negative: it isn't loading.
        void setProgress(double progress) noexcept;

        void edit() noexcept;          ///< With all its address selected
        void finishEditing() noexcept; ///< Shows the site again, without losing the keyboard focus by itself
        bool editing() const noexcept { return m_editing; }

        CZ::CZSignal<bool> onEditingChanged;
        CZ::CZSignal<> onReload; ///< Or stop, if it's loading

        /// Shown while the page records the camera, the microphone or the screen. See Capture.
        void setCapture(const Capture &capture) noexcept;
        CZ::CZSignal<const CZ::CZPointerButtonEvent&> onCapture;

        CZ::AKTextInput input { "Search or enter website name", this }; ///< Only visible while it's edited

    protected:
        void pointerButtonEvent(const CZ::CZPointerButtonEvent &e) override;

    private:
        CZ::AKContainer m_site { YGFlexDirectionRow, false, this };
        CZ::AKFontIcon m_icon { "lock", 13, &m_site };
        CZ::AKText m_text { "", &m_site };
        CZ::AKIconButton m_reload { "refresh", 20, this };
        CZ::AKIconButton m_captureButton { "videocam", 20, this };
        CZ::AKSolidColor m_progress { CZ::CZAdaptiveColor(0), this };
        std::string m_uri;
        bool m_failed { false };
        bool m_editing { false }, m_loading { false }, m_capturing { false };
    };
}

#endif // VY_SMARTFIELD_H
