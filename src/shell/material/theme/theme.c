// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/theme/theme.h"

#include <string.h>

#include <gio/gio.h>
#include <kywc/log.h>

#include "config.h"
#include "server.h"
#include <theme.h>
#include "util/dbus.h"
#include "util/time.h"

#define THEME_SERVICE "cc.charofstring.FlakeWM.MaterialTheme"
#define THEME_PATH "/cc/charofstring/FlakeWM/MaterialTheme"
#define DEFAULT_PRIMARY 0x6750a4u
#define DEFAULT_VARIANT "tonal-spot"
#define PORTAL_SERVICE "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define PORTAL_SETTINGS "org.freedesktop.portal.Settings"
#define PORTAL_APPEARANCE "org.freedesktop.appearance"
#define PALETTE_DURATION_MS 240
#define PALETTE_FRAME_MS 16

enum color_mode { MODE_AUTO, MODE_LIGHT, MODE_DARK };
static const char *const modes[] = { "auto", "light", "dark" };

static struct {
    uint32_t primary;
    char variant[24];
    enum color_mode mode;
    bool dark;
    bool running;
    uint32_t portal_scheme;
    struct material_palette palette;
    struct material_palette transition_from;
    struct material_palette transition_to;
    uint32_t transition_start;
    struct wl_event_source *transition_timer;
    struct config *config;
    struct dbus_object *object;
    GSettings *gnome;
    GSettings *deepin;
    struct wl_listener theme_update;
    struct wl_listener terminate;
    struct wl_listener destroy;
    struct wl_signal changed;
    void (*redraw)(void);
} material;

static GSettings *settings_with_key(const char *name, const char *key)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    if (!source) {
        return NULL;
    }
    g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, name, TRUE);
    if (!schema || !g_settings_schema_has_key(schema, key)) {
        return NULL;
    }
    return g_settings_new_full(schema, NULL, NULL);
}

static bool preferred_dark(enum color_mode mode)
{
    if (mode != MODE_AUTO) {
        return mode == MODE_DARK;
    }
    if (material.portal_scheme == 1 || material.portal_scheme == 2) {
        return material.portal_scheme == 1;
    }
    if (material.gnome) {
        g_autofree char *scheme = g_settings_get_string(material.gnome, "color-scheme");
        if (g_strcmp0(scheme, "prefer-dark") == 0) {
            return true;
        }
        if (g_strcmp0(scheme, "prefer-light") == 0) {
            return false;
        }
    }
    if (material.deepin) {
        g_autofree char *theme = g_settings_get_string(material.deepin, "gtk-theme");
        if (theme && *theme) {
            g_autofree char *lower = g_ascii_strdown(theme, -1);
            if (strstr(lower, "dark")) {
                return true;
            }
            if (!strstr(lower, "auto")) {
                return false;
            }
        }
    }
    return theme_manager_get_theme()->type == THEME_TYPE_DARK;
}

static bool parse_mode(const char *name, enum color_mode *mode)
{
    for (unsigned i = 0; i < G_N_ELEMENTS(modes); i++) {
        if (g_strcmp0(name, modes[i]) == 0) {
            *mode = i;
            return true;
        }
    }
    return false;
}

/** Applies one visual frame without broadcasting a preferences change. */
static void redraw_palette(void)
{
    if (material.redraw) {
        material.redraw();
    }
    wl_signal_emit_mutable(&material.changed, NULL);
}

static int handle_palette_frame(void *data)
{
    uint32_t elapsed = current_time_msec() - material.transition_start;
    if (elapsed >= PALETTE_DURATION_MS ||
        wl_event_source_timer_update(material.transition_timer, PALETTE_FRAME_MS) < 0) {
        material.palette = material.transition_to;
    } else {
        double progress = elapsed / (double)PALETTE_DURATION_MS;
        progress = progress * progress * (3.0 - 2.0 * progress);
        material_palette_interpolate(&material.transition_from, &material.transition_to,
                                     progress, &material.palette);
    }
    redraw_palette();
    return 0;
}

/** Redirects the transition from the last palette visible to the user. */
static void set_target_palette(const struct material_palette *palette)
{
    if (memcmp(palette, &material.transition_to, sizeof(*palette)) != 0) {
        material.transition_to = *palette;
        material.transition_from = material.palette;
        material.transition_start = current_time_msec();
        if (!material.transition_timer ||
            wl_event_source_timer_update(material.transition_timer, PALETTE_FRAME_MS) < 0) {
            material.palette = *palette;
            redraw_palette();
        }
    }

    if (material.object) {
        dbus_emit_signal(THEME_PATH, THEME_SERVICE, "ThemeChanged", "ussb",
                         material.primary, material.variant, modes[material.mode], material.dark);
    }
}

static void refresh_auto(void)
{
    if (!material.running || material.mode != MODE_AUTO) {
        return;
    }
    bool dark = preferred_dark(MODE_AUTO);
    struct material_palette palette;
    if (dark != material.dark &&
        material_palette_generate(material.primary, material.variant, dark, &palette)) {
        material.dark = dark;
        set_target_palette(&palette);
    }
}

static void handle_theme_update(struct wl_listener *listener, void *data)
{
    refresh_auto();
}

static int handle_desktop_settings(sd_bus_message *message, void *data, sd_bus_error *error)
{
    refresh_auto();
    return 0;
}

static int apply_portal_scheme(sd_bus_message *message)
{
    uint32_t scheme;
    int ret = sd_bus_message_read(message, "v", "u", &scheme);
    if (ret > 0 && material.running) {
        material.portal_scheme = scheme;
        refresh_auto();
    }
    return 0;
}

static int handle_portal_setting(sd_bus_message *message, void *data, sd_bus_error *error)
{
    const char *group, *key;
    int ret = sd_bus_message_read(message, "ss", &group, &key);
    if (ret <= 0 || strcmp(group, PORTAL_APPEARANCE) || strcmp(key, "color-scheme")) {
        return 0;
    }
    return apply_portal_scheme(message);
}

static int handle_portal_read(sd_bus_message *message, void *data, sd_bus_error *error)
{
    if (sd_bus_message_is_method_error(message, NULL)) {
        return 0;
    }
    /* Read wraps the setting in a second variant. */
    if (sd_bus_message_enter_container(message, 'v', "v") > 0) {
        return apply_portal_scheme(message);
    }
    return apply_portal_scheme(message);
}

static int get_theme(sd_bus_message *message, void *data, sd_bus_error *error)
{
    return sd_bus_reply_method_return(message, "ussb", material.primary, material.variant,
                                      modes[material.mode], material.dark);
}

static int set_theme(sd_bus_message *message, void *data, sd_bus_error *error)
{
    uint32_t primary;
    const char *variant, *mode_name;
    CK(sd_bus_message_read(message, "uss", &primary, &variant, &mode_name));

    enum color_mode mode;
    struct material_palette palette;
    if (!parse_mode(mode_name, &mode)) {
        return sd_bus_error_set_const(error, SD_BUS_ERROR_INVALID_ARGS,
                                      "Mode must be auto, light, or dark");
    }
    bool dark = preferred_dark(mode);
    if (!material_palette_generate(primary, variant, dark, &palette)) {
        return sd_bus_error_set_const(error, SD_BUS_ERROR_INVALID_ARGS,
                                      "Expected a 24-bit RGB seed and a supported Material variant");
    }
    if (material.running && (material.primary != primary || strcmp(material.variant, variant) ||
        material.mode != mode || material.dark != dark)) {
        material.primary = primary;
        g_strlcpy(material.variant, variant, sizeof(material.variant));
        material.mode = mode;
        material.dark = dark;
        if (material.config && json_object_is_type(material.config->json, json_type_object)) {
            json_object_object_add(material.config->json, "primary", json_object_new_int64(primary));
            json_object_object_add(material.config->json, "variant", json_object_new_string(variant));
            json_object_object_add(material.config->json, "mode", json_object_new_string(mode_name));
            config_manager_sync();
        }
        set_target_palette(&palette);
    }
    return sd_bus_reply_method_return(message, "");
}

static const sd_bus_vtable vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("GetTheme", "", "ussb", get_theme, 0),
    SD_BUS_METHOD("SetTheme", "uss", "", set_theme, 0),
    SD_BUS_SIGNAL("ThemeChanged", "ussb", 0),
    SD_BUS_VTABLE_END,
};

static json_object *setting(const char *name)
{
    if (!material.config) {
        return NULL;
    }
    json_object *value = json_object_object_get(material.config->json, name);
    return value ? value : json_object_object_get(material.config->sys_json, name);
}

/** Stops visual updates before the Wayland event loop is destroyed. */
static void handle_terminate(struct wl_listener *listener, void *data)
{
    material.running = false;
    wl_list_remove(&material.terminate.link);
    if (material.transition_timer) {
        wl_event_source_remove(material.transition_timer);
        material.transition_timer = NULL;
    }
    wl_list_remove(&material.theme_update.link);
}

static void handle_destroy(struct wl_listener *listener, void *data)
{
    wl_list_remove(&material.destroy.link);
    if (material.object) {
        dbus_unregister_object(material.object);
        material.object = NULL;
    }
    g_clear_object(&material.gnome);
    g_clear_object(&material.deepin);
}

void material_theme_init(struct server *server, void (*redraw)(void))
{
    material.config = config_manager_add_config("material_shell");
    material.gnome = settings_with_key("org.gnome.desktop.interface", "color-scheme");
    material.deepin = settings_with_key("com.deepin.dde.appearance", "gtk-theme");
    material.redraw = redraw;
    material.mode = MODE_AUTO;
    parse_mode(json_object_get_string(setting("mode")), &material.mode);
    material.dark = preferred_dark(material.mode);

    json_object *primary_setting = setting("primary");
    int64_t primary = json_object_is_type(primary_setting, json_type_int)
                          ? json_object_get_int64(primary_setting) : DEFAULT_PRIMARY;
    const char *variant = json_object_get_string(setting("variant"));
    if (!variant) {
        variant = DEFAULT_VARIANT;
    }
    if (primary < 0 || primary > 0xffffff ||
        !material_palette_generate(primary, variant, material.dark, &material.palette)) {
        primary = DEFAULT_PRIMARY;
        variant = DEFAULT_VARIANT;
        material_palette_generate(primary, variant, material.dark, &material.palette);
    }
    material.primary = primary;
    g_strlcpy(material.variant, variant, sizeof(material.variant));

    material.transition_to = material.palette;
    material.transition_timer =
        wl_event_loop_add_timer(server->event_loop, handle_palette_frame, NULL);
    material.running = true;
    wl_signal_init(&material.changed);
    material.theme_update.notify = handle_theme_update;
    theme_manager_add_update_listener(&material.theme_update);
    material.terminate.notify = handle_terminate;
    wl_signal_add(&server->events.terminate, &material.terminate);
    material.destroy.notify = handle_destroy;
    server_add_destroy_listener(server, &material.destroy);
    dbus_match_signal(NULL, "/ca/desrt/dconf/Writer/user", "ca.desrt.dconf.Writer", "Notify",
                      handle_desktop_settings, NULL);
    material.object = dbus_register_object(THEME_SERVICE, THEME_PATH, THEME_SERVICE, vtable, NULL);
    if (!material.object) {
        kywc_log(KYWC_WARN, "Could not register the Material Shell theme interface");
    }
    dbus_match_signal(PORTAL_SERVICE, PORTAL_PATH, PORTAL_SETTINGS, "SettingChanged",
                      handle_portal_setting, NULL);
    dbus_call_method_str2(PORTAL_SERVICE, PORTAL_PATH, PORTAL_SETTINGS, "Read",
                          PORTAL_APPEARANCE, "color-scheme", true, handle_portal_read, NULL);
}

const struct material_palette *material_theme_palette(void)
{
    return &material.palette;
}

bool material_theme_add_update_listener(struct wl_listener *listener)
{
    if (!material.running) {
        return false;
    }
    wl_signal_add(&material.changed, listener);
    return true;
}

void material_color_rgba(uint32_t argb, float rgba[4])
{
    rgba[0] = ((argb >> 16) & 0xff) / 255.0f;
    rgba[1] = ((argb >> 8) & 0xff) / 255.0f;
    rgba[2] = (argb & 0xff) / 255.0f;
    rgba[3] = (argb >> 24) / 255.0f;
}
