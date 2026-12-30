#ifndef VY_DOWNLOADSBUTTON_H
#define VY_DOWNLOADSBUTTON_H

#include <CZ/AK/Nodes/AKCanvas.h>
#include <CZ/AK/Nodes/AKToolbarButton.h>
#include <CZ/Core/CZTimer.h>
#include <optional>

namespace VY
{
    /// Shows the downloads. While there's one running, the circle of its icon fills as it advances.
    class DownloadsButton final : public CZ::AKToolbarButton
    {
    public:
        DownloadsButton(CZ::AKNode *parent) noexcept;

        /// @param progress From 0 to 1, unset if how much is left isn't known: then a piece of the circle goes around.
        void setRunning(bool running, std::optional<double> progress = {}) noexcept;

    private:
        /// The same drawing as the icon, with the circle in two colors.
        class Ring final : public CZ::AKCanvas
        {
        public:
            using AKCanvas::AKCanvas;
            float start { 0.f }, sweep { 0.f }; // Degrees, from the top

        protected:
            void draw(SkCanvas &c, const SkSize &size) override;
        };

        void set(float start, float sweep) noexcept;
        void step() noexcept;

        Ring m_ring { this };
        CZ::CZTimer m_timer;
        bool m_spinning { false };
    };
}

#endif // VY_DOWNLOADSBUTTON_H
