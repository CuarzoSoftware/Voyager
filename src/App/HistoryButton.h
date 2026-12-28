#ifndef VY_HISTORYBUTTON_H
#define VY_HISTORYBUTTON_H

#include <CZ/AK/Nodes/AKToolbarButton.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <linux/input-event-codes.h>
#include <memory>

namespace VY
{
    /// Back or forward: held, or pressed with the right button, it shows the pages it can go to.
    class HistoryButton final : public CZ::AKToolbarButton
    {
    public:
        HistoryButton(const std::string &icon, CZ::AKNode *parent) noexcept : AKToolbarButton(icon, parent)
        {
            m_hold.setCallback([this](CZ::CZTimer*){
                m_held = true;

                if (m_press)
                    onHistory.notify(*m_press);
            });
        }

        CZ::CZSignal<const CZ::CZPointerButtonEvent&> onHistory;

    protected:
        void clicked(const CZ::CZPointerButtonEvent &e) noexcept override
        {
            if (!m_held)
                AKToolbarButton::clicked(e);
        }

        void pointerButtonEvent(const CZ::CZPointerButtonEvent &e) override
        {
            m_hold.stop();

            if (e.pressed && (e.button == BTN_LEFT || e.button == BTN_RIGHT))
            {
                m_held = false;
                m_press = std::static_pointer_cast<CZ::CZPointerButtonEvent>(e.copy());

                if (e.button == BTN_LEFT)
                    m_hold.start(HoldMs);
                else
                    onHistory.notify(e);
            }

            AKToolbarButton::pointerButtonEvent(e);
        }

    private:
        static constexpr CZ::UInt32 HoldMs { 450 };
        CZ::CZTimer m_hold;
        std::shared_ptr<CZ::CZPointerButtonEvent> m_press;
        bool m_held { false };
    };
}

#endif // VY_HISTORYBUTTON_H
