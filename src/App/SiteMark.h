#ifndef VY_SITEMARK_H
#define VY_SITEMARK_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKImage.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <string>

namespace VY
{
    /// What a pinned tab shows, like Safari's: the shape the site made for it (its "mask-icon"), of one color, or else
    /// its icon, or else the first letter of its name on a rounded square. What's of one color is gray, unless it's
    /// selected: then it's the site's.
    class SiteMark final : public CZ::AKContainer
    {
    public:
        static constexpr CZ::Int32 Size { 16 };

        SiteMark(CZ::AKNode *parent) noexcept;
        void setURI(const std::string &uri) noexcept;
        void setSelected(bool selected) noexcept;

    private:
        void update() noexcept;

        std::string m_uri;
        bool m_selected { false };
        CZ::AKRoundSolidColor m_tile { CZ::CZAdaptiveColor(0), CZ::CZBorderRadius::Make(4), this };
        CZ::AKImage m_image { this }; // The shape, the icon or the letter
    };
}

#endif // VY_SITEMARK_H
