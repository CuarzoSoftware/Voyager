#include <PasswordMessages.h>
#include <cstring>
#include <initializer_list>
#include <wpe/webkit-web-process-extension.h>

using namespace VY::PasswordMessages;

/// Runs in a world of its own: it sees the page's elements, but the page can't see nor change it.
/// @param clicked (x, y, width, height, whether there's a password, function to fill it)
/// @param left ()
/// @param sent (origin, user name, password, name of the password's field)
/// @param result (whether the login sent worked)
/// @return Whether this document still asks for the password (origin, name of its field) of another one
static constexpr const char *Script { R"JS((function(clicked, left, sent, result) {
'use strict';
let last = null;

// The page's elements hide the properties of its forms and document named like them (<input name="action">)
const getter = name => { const get = Object.getOwnPropertyDescriptor(HTMLFormElement.prototype, name).get; return form => get.call(form); };
const elementsOf = getter('elements'), actionOf = getter('action');
const inputsOf = root => (root instanceof Document ? Document : root instanceof DocumentFragment ? DocumentFragment : Element).prototype.querySelectorAll.call(root, 'input');

const usable = e => e && e.isConnected && !e.disabled && !e.readOnly && e.getClientRects().length > 0 &&
    e.offsetWidth >= 10 && e.offsetHeight >= 8 && e.checkVisibility({ opacityProperty: true, visibilityProperty: true });
const hints = e => (e.getAttribute('autocomplete') || '').toLowerCase().split(/\s+/);
const typed = new WeakSet(); // By the user, in passwords: they still are if the page shows them as text
const isPassword = e => (e.type === 'password' || typed.has(e)) && !hints(e).includes('one-time-code');
const isName = e => ['text', 'email', 'tel'].includes(e.type) && !typed.has(e);
const saysName = e => isName(e) && hints(e).includes('username');

// The ones sent together with an input
const groupOf = input => [...(input.form ? elementsOf(input.form) : inputsOf(input.getRootNode()))]
    .filter(e => e instanceof HTMLInputElement && (input.form || !e.form));

// The fields of the login an input is in: { name, password }, or null if it isn't of one
function login(input) {
    if (!(input instanceof HTMLInputElement) || !usable(input) || !(isPassword(input) || isName(input)))
        return null;

    const inputs = groupOf(input).filter(usable);
    const passwords = inputs.filter(isPassword);
    let password = passwords.find(e => hints(e).includes('current-password'));

    // Two are to choose a new one
    if (!password && passwords.length === 1 && !hints(passwords[0]).includes('new-password'))
        password = passwords[0];

    if (!password) // The ones that ask for the name first
        return !passwords.length && saysName(input) ? { name: input, password: null } : null;

    const before = inputs.slice(0, inputs.indexOf(password)).filter(isName);
    const name = inputs.find(saysName) || before[before.length - 1] || null;
    return input === password || input === name ? { name, password } : null;
}

// The password would be sent somewhere else
function leaves(input) {
    const form = input.form;

    if (!form)
        return false;

    const to = [actionOf(form)];

    for (const e of elementsOf(form))
        if ((e instanceof HTMLButtonElement || e instanceof HTMLInputElement) && e.hasAttribute('formaction'))
            to.push(e.formAction);

    return to.some(uri => { try { return new URL(uri).origin !== self.origin; } catch { return true; } });
}

function ask(input) {
    const fields = login(input);

    if (!fields || leaves(input))
        return false;

    const view = visualViewport, rect = input.getBoundingClientRect();
    last = input;
    clicked((rect.x - view.offsetLeft) * view.scale, (rect.y - view.offsetTop) * view.scale, rect.width * view.scale, rect.height * view.scale, !!fields.password,
        // Everything is checked again, as the page may have changed since
        origin => {
            const now = self.origin === origin && location.origin === origin && last === input && !leaves(input) ? login(input) : null;
            return now ? [now.name, now.password] : null;
        });
    return true;
}

function leave() {
    if (last)
        left();
}

// Only what the user does (isTrusted), not what the page's scripts do
const target = e => e.composedPath()[0];
addEventListener('click', e => { if (e.isTrusted && !ask(target(e))) leave(); }, true);
addEventListener('keydown', e => {
    if (e.isTrusted && e.key === 'ArrowDown' && !e.ctrlKey && !e.altKey && !e.metaKey && !e.shiftKey)
        ask(target(e));
}, true);

/* Saving */

let lastTyped = null, watch = 0;
const MaxLength = 1024;
const nameOf = e => e.name || e.id || '';
const shown = e => e.isConnected && e.getClientRects().length > 0 && e.checkVisibility({ opacityProperty: true, visibilityProperty: true });

// What the user typed, in a login or to choose a new password: { name, password, field }
function written(input) {
    const all = groupOf(input), inputs = all.filter(usable);
    const passwords = inputs.filter(e => isPassword(e) && e.value);

    if (!passwords.length)
        return saysName(input) && input.value && !inputs.some(isPassword) ? { name: input.value, password: '', field: null } : null;

    const n = passwords.length;
    let field = passwords.find(e => hints(e).includes('new-password'));

    if (!field && n === 1)
        field = passwords[0];
    else if (!field && passwords[n - 1].value === passwords[n - 2].value) // Repeated
        field = passwords[n - 1];

    if (!field || !passwords.some(e => typed.has(e)))
        return null;

    // It may be hidden, if the site asked for it before
    const before = inputs.slice(0, inputs.indexOf(passwords[0])).filter(e => isName(e) && e.value);
    const name = inputs.find(e => saysName(e) && e.value) || before[before.length - 1] || all.find(e => hints(e).includes('username') && e.value);
    return { name: name ? name.value : '', password: field.value, field };
}

function stopWatching() {
    clearInterval(watch);
    watch = 0;
}

function send(input) {
    // Not if the browser doesn't let the form be sent as it is (e.g. an address without @)
    const form = input && input.form;
    const valid = !form || Element.prototype.hasAttribute.call(form, 'novalidate') || Element.prototype.matches.call(form, ':valid');
    const login = valid && input && input.isConnected && !leaves(input) ? written(input) : null;

    if (!login || login.name.length > MaxLength || login.password.length > MaxLength)
        return;

    stopWatching();
    sent(self.origin, login.name, login.password, login.field ? nameOf(login.field) : '');

    if (!login.field)
        return;

    // The ones that don't load another page: until it hides the field for a while
    const root = login.field.getRootNode();
    let times = 0, hidden = 0;
    watch = setInterval(() => {
        const asks = [...inputsOf(document), ...(root === document || !login.field.isConnected ? [] : inputsOf(root))].some(e => isPassword(e) && shown(e));
        hidden = asks ? 0 : hidden + 1;

        if (hidden === 5 || ++times === 100) {
            stopWatching();
            result(hidden === 5);
        }
    }, 300);
}

addEventListener('input', e => {
    const input = target(e);

    if (!e.isTrusted || !(input instanceof HTMLInputElement))
        return;

    if (input.type === 'password')
        typed.add(input);

    if (isPassword(input) || isName(input))
        lastTyped = input;

    // It was wrong
    if (watch && isPassword(input)) {
        stopWatching();
        result(false);
    }
}, true);

addEventListener('submit', e => {
    const form = target(e);

    if (e.isTrusted && form instanceof HTMLFormElement)
        send(lastTyped && lastTyped.form === form ? lastTyped : [...elementsOf(form)].find(i => i instanceof HTMLInputElement && typed.has(i)));
}, true);

// The ones that send it with a script, without submitting a form
addEventListener('keydown', e => {
    if (e.isTrusted && e.key === 'Enter' && !e.isComposing && target(e) === lastTyped)
        send(lastTyped);
}, true);

addEventListener('click', e => {
    const button = e.isTrusted && lastTyped && target(e) instanceof Element ? target(e).closest('button, input, [role=button]') : null;

    if (!button || (button instanceof HTMLInputElement && !['button', 'submit', 'image'].includes(button.type)))
        return;

    const submits = b => (b instanceof HTMLButtonElement || b instanceof HTMLInputElement) && ['submit', 'image'].includes(b.type);

    // Otherwise it's submitted, or the button is for something else
    if (!lastTyped.form ? !button.form : button.form === lastTyped.form && ![...elementsOf(lastTyped.form)].some(submits))
        send(lastTyped);
}, true);

for (const event of ['input', 'scroll', 'blur', 'resize', 'pagehide'])
    addEventListener(event, e => { if (e.isTrusted) leave(); }, true);

return (origin, field) => [...inputsOf(document)].some(e => isPassword(e) && (shown(e) || (origin === self.origin && field && nameOf(e) === field)));
}))JS" };

struct Page
{
    guint64 field { 0 };
    JSCValue *fill { nullptr }; // Of the last field clicked
    JSCValue *asks { nullptr }; // What the script returns

    void clear()
    {
        g_clear_object(&fill);
        g_clear_object(&asks);
    }

    ~Page() { clear(); }
};

static WebKitScriptWorld *s_world { nullptr };
static WebKitWebProcessExtension *s_extension { nullptr };

static Page &PageOf(WebKitWebPage *page) { return *static_cast<Page*>(g_object_get_data(G_OBJECT(page), "voyager")); }

static void Send(WebKitWebPage *page, const char *name, GVariant *parameters)
{
    webkit_web_page_send_message_to_view(page, webkit_user_message_new(name, parameters), nullptr, nullptr, nullptr);
}

static void Clicked(double x, double y, double width, double height, gboolean password, JSCValue *fill, gpointer id)
{
    WebKitWebPage *web { webkit_web_process_extension_get_page(s_extension, GPOINTER_TO_SIZE(id)) };

    if (!web)
        return;

    Page &page { PageOf(web) };
    page.field++;
    g_set_object(&page.fill, fill);
    Send(web, Field, g_variant_new(FieldType, page.field, x, y, width, height, password));
}

static void LeftField(gpointer id)
{
    if (WebKitWebPage *web { webkit_web_process_extension_get_page(s_extension, GPOINTER_TO_SIZE(id)) })
        Send(web, Left, nullptr);
}

static void SentLogin(const char *origin, const char *name, const char *password, const char *field, gpointer id)
{
    if (WebKitWebPage *web { webkit_web_process_extension_get_page(s_extension, GPOINTER_TO_SIZE(id)) })
        Send(web, Sent, g_variant_new(SentType, origin, name, password, field));
}

static void LoginResult(gboolean worked, gpointer id)
{
    if (WebKitWebPage *web { webkit_web_process_extension_get_page(s_extension, GPOINTER_TO_SIZE(id)) })
        Send(web, Result, g_variant_new(ResultType, worked));
}

static gboolean MessageReceived(WebKitWebPage *web, WebKitUserMessage *message, gpointer)
{
    GVariant *parameters { webkit_user_message_get_parameters(message) };

    if (std::strcmp(webkit_user_message_get_name(message), Check) == 0 && parameters && g_variant_is_of_type(parameters, G_VARIANT_TYPE(CheckType)))
    {
        if (JSCValue *asks { PageOf(web).asks })
        {
            const char *origin, *field;
            g_variant_get(parameters, "(&s&s)", &origin, &field);
            JSCValue *answer { jsc_value_function_call(asks, G_TYPE_STRING, origin, G_TYPE_STRING, field, G_TYPE_NONE) };
            Send(web, Result, g_variant_new(ResultType, jsc_value_is_boolean(answer) && !jsc_value_to_boolean(answer)));
            g_object_unref(answer);
        }

        return TRUE;
    }

    if (std::strcmp(webkit_user_message_get_name(message), Fill) != 0 || !parameters || !g_variant_is_of_type(parameters, G_VARIANT_TYPE(FillType)))
        return FALSE;

    guint64 field;
    const char *origin, *name, *password;
    g_variant_get(parameters, "(t&s&s&s)", &field, &origin, &name, &password);
    Page &page { PageOf(web) };

    // Another one was clicked since, maybe in another document
    if (field != page.field || !page.fill)
        return TRUE;

    JSCValue *fields { jsc_value_function_call(page.fill, G_TYPE_STRING, origin, G_TYPE_NONE) };

    if (jsc_value_is_array(fields))
    {
        // The password never is a value of the script
        const auto fill { [fields](guint index, const char *text){
            JSCValue *element { jsc_value_object_get_property_at_index(fields, index) };

            if (*text && jsc_value_is_object(element))
                webkit_web_form_manager_input_element_auto_fill(element, text);

            g_object_unref(element);
        } };

        fill(0, name);
        fill(1, password);
    }

    g_object_unref(fields);
    return TRUE;
}

static void DocumentCreated(WebKitScriptWorld*, WebKitWebPage *web, WebKitFrame *frame, gpointer)
{
    // Never in frames: the user can't know which site they're of
    if (!webkit_frame_is_main_frame(frame))
        return;

    PageOf(web).clear(); // They'd keep the last document
    const gpointer id { GSIZE_TO_POINTER(webkit_web_page_get_id(web)) };
    JSCContext *context { webkit_frame_get_js_context_for_script_world(frame, s_world) };
    JSCValue *script { jsc_context_evaluate(context, Script, -1) };
    JSCValue *clicked { jsc_value_new_function(context, nullptr, G_CALLBACK(Clicked), id, nullptr, G_TYPE_NONE, 6,
        G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_BOOLEAN, JSC_TYPE_VALUE) };
    JSCValue *left { jsc_value_new_function(context, nullptr, G_CALLBACK(LeftField), id, nullptr, G_TYPE_NONE, 0) };
    JSCValue *sent { jsc_value_new_function(context, nullptr, G_CALLBACK(SentLogin), id, nullptr, G_TYPE_NONE, 4, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING) };
    JSCValue *result { jsc_value_new_function(context, nullptr, G_CALLBACK(LoginResult), id, nullptr, G_TYPE_NONE, 1, G_TYPE_BOOLEAN) };
    JSCValue *asks { jsc_value_function_call(script, JSC_TYPE_VALUE, clicked, JSC_TYPE_VALUE, left, JSC_TYPE_VALUE, sent, JSC_TYPE_VALUE, result, G_TYPE_NONE) };

    if (JSCException *exception { jsc_context_get_exception(context) })
        g_warning("Voyager's extension: %s", jsc_exception_get_message(exception));

    if (jsc_value_is_function(asks))
        g_set_object(&PageOf(web).asks, asks);

    for (gpointer object : { gpointer(asks), gpointer(result), gpointer(sent), gpointer(left), gpointer(clicked), gpointer(script), gpointer(context) })
        g_object_unref(object);
}

static void PageCreated(WebKitWebProcessExtension*, WebKitWebPage *web, gpointer)
{
    g_object_set_data_full(G_OBJECT(web), "voyager", new Page(), [](gpointer page){ delete static_cast<Page*>(page); });
    g_signal_connect(web, "user-message-received", G_CALLBACK(MessageReceived), nullptr);
}

extern "C" G_MODULE_EXPORT void webkit_web_process_extension_initialize(WebKitWebProcessExtension *extension)
{
    s_extension = extension;
    s_world = webkit_script_world_new_with_name("voyager-passwords");
    g_signal_connect(s_world, "window-object-cleared", G_CALLBACK(DocumentCreated), nullptr);
    g_signal_connect(extension, "page-created", G_CALLBACK(PageCreated), nullptr);
}
