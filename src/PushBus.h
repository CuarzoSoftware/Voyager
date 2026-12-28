#ifndef VY_PUSHBUS_H
#define VY_PUSHBUS_H

/// The D-Bus service of Voyager's task, used by the app (see Task/PushTask.cpp).
namespace VY::PushBus
{
    static constexpr const char *Name { "org.cuarzo.Voyager.Push" }; ///< And its interface
    static constexpr const char *Path { "/org/cuarzo/Voyager/Push" };
    static constexpr const char *App { "org.cuarzo.Voyager" }; ///< The browser's own name, while it runs
}

#endif // VY_PUSHBUS_H
