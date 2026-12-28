#ifndef VY_SIDEBARBUTTON_H
#define VY_SIDEBARBUTTON_H

#include <CZ/AK/AKTheme.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/Nodes/AKToolbarButton.h>

namespace VY
{
    /// Shows or hides the sidebar. Its icon is a window with one at its left: the icon font has none like it.
    class SidebarButton final : public CZ::AKToolbarButton
    {
    public:
        SidebarButton(CZ::AKNode *parent) noexcept : AKToolbarButton("", parent)
        {
            icon.setVisible(false);
            m_window.setPassive();
            m_window.setStrokeWidth(1);
            m_window.setStrokeColor(Color);
            m_window.layout().setPositionType(YGPositionTypeAbsolute);
            m_window.layout().setPosition(YGEdgeLeft, (Width - 18.f) / 2.f);
            m_window.layout().setPosition(YGEdgeTop, (Height - 14.f) / 2.f);
            m_window.layout().setWidth(18.f);
            m_window.layout().setHeight(14.f);

            place(m_divider, 6.f, 1.f, 1.f, 12.f);

            for (int i = 0; i < 3; i++)
                place(m_rows[i], 2.f, 3.f + 2.f * float(i), 3.f, 1.f);
        }

    private:
        static constexpr CZ::CZAdaptiveColor Color { 0xFF6E6E70, 0xFFB4B4B6 };

        void place(CZ::AKSolidColor &part, float x, float y, float width, float height) noexcept
        {
            part.setPassive();
            part.setColor(Color);
            part.layout().setPositionType(YGPositionTypeAbsolute);
            part.layout().setPosition(YGEdgeLeft, x);
            part.layout().setPosition(YGEdgeTop, y);
            part.layout().setWidth(width);
            part.layout().setHeight(height);
        }

        CZ::AKRoundSolidColor m_window { CZ::CZAdaptiveColor(0), CZ::CZBorderRadius::Make(3), this };
        CZ::AKSolidColor m_divider { CZ::CZAdaptiveColor(0), &m_window };
        CZ::AKSolidColor m_rows[3] { { CZ::CZAdaptiveColor(0), &m_window }, { CZ::CZAdaptiveColor(0), &m_window }, { CZ::CZAdaptiveColor(0), &m_window } };
    };
}

#endif // VY_SIDEBARBUTTON_H
