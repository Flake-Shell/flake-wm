// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/gxde/appearance/appearance.h"

#include <string.h>

#include <glib.h>

#include "src/theme/theme_p.h"
#include "util/dbus.h"

#define DBUS_PROPERTIES "org.freedesktop.DBus.Properties"
#define PORTAL_SERVICE "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define PORTAL_SETTINGS "org.freedesktop.portal.Settings"
#define PORTAL_APPEARANCE "org.freedesktop.appearance"

static struct appearance_source {
    const char *service;
    const char *path;
    enum theme_type type;
} sources[] = {
    { "com.deepin.daemon.Appearance", "/com/deepin/daemon/Appearance", THEME_TYPE_UNDEFINED },
    { "org.deepin.dde.Appearance1", "/org/deepin/dde/Appearance1", THEME_TYPE_UNDEFINED },
};

static enum theme_type portal_type = THEME_TYPE_UNDEFINED;

/** Prefers the GXDE appearance service when it specifies a concrete theme. */
static void apply_appearance(void)
{
    for (size_t i = 0; i < G_N_ELEMENTS(sources); i++) {
        if (sources[i].type != THEME_TYPE_UNDEFINED) {
            theme_manager_apply_desktop_type(sources[i].type);
            return;
        }
    }
    if (portal_type != THEME_TYPE_UNDEFINED) {
        theme_manager_apply_desktop_type(portal_type);
    }
}

static void set_gtk_theme(struct appearance_source *source, const char *name)
{
    g_autofree char *lower = g_ascii_strdown(name, -1);
    if (!*lower || strstr(lower, "auto")) {
        source->type = THEME_TYPE_UNDEFINED;
    } else {
        source->type = strstr(lower, "dark") ? THEME_TYPE_DARK : THEME_TYPE_LIGHT;
    }
    apply_appearance();
}

static int handle_gtk_theme_reply(sd_bus_message *message, void *data, sd_bus_error *error)
{
    const char *name;
    if (sd_bus_message_read(message, "v", "s", &name) > 0) {
        set_gtk_theme(data, name);
    }
    return 0;
}

static void read_gtk_theme(struct appearance_source *source)
{
    dbus_call_method_str2(source->service, source->path, DBUS_PROPERTIES, "Get",
                          source->service, "GtkTheme", false, handle_gtk_theme_reply, source);
}

static int handle_properties_changed(sd_bus_message *message, void *data, sd_bus_error *error)
{
    struct appearance_source *source = data;
    const char *interface;
    if (sd_bus_message_read(message, "s", &interface) <= 0 ||
        strcmp(interface, source->service) != 0 ||
        sd_bus_message_enter_container(message, 'a', "{sv}") <= 0) {
        return 0;
    }
    while (sd_bus_message_enter_container(message, 'e', "sv") > 0) {
        const char *key;
        if (sd_bus_message_read(message, "s", &key) <= 0) {
            return 0;
        }
        if (strcmp(key, "GtkTheme") == 0) {
            return handle_gtk_theme_reply(message, source, error);
        }
        if (sd_bus_message_skip(message, "v") < 0 || sd_bus_message_exit_container(message) < 0) {
            return 0;
        }
    }
    if (sd_bus_message_exit_container(message) < 0 ||
        sd_bus_message_enter_container(message, 'a', "s") <= 0) {
        return 0;
    }
    const char *key;
    while (sd_bus_message_read(message, "s", &key) > 0) {
        if (strcmp(key, "GtkTheme") == 0) {
            read_gtk_theme(source);
            break;
        }
    }
    return 0;
}

static int handle_appearance_changed(sd_bus_message *message, void *data, sd_bus_error *error)
{
    const char *key, *value;
    if (sd_bus_message_read(message, "ss", &key, &value) > 0 && strcmp(key, "gtk") == 0) {
        set_gtk_theme(data, value);
    }
    return 0;
}

static int apply_portal_reply(sd_bus_message *message)
{
    uint32_t scheme;
    if (sd_bus_message_read(message, "v", "u", &scheme) > 0) {
        portal_type = scheme == 1 ? THEME_TYPE_DARK :
                      scheme == 2 ? THEME_TYPE_LIGHT : THEME_TYPE_UNDEFINED;
        apply_appearance();
    }
    return 0;
}

static int handle_portal_read(sd_bus_message *message, void *data, sd_bus_error *error)
{
    if (!sd_bus_message_is_method_error(message, NULL)) {
        sd_bus_message_enter_container(message, 'v', "v");
        return apply_portal_reply(message);
    }
    return 0;
}

static int handle_portal_changed(sd_bus_message *message, void *data, sd_bus_error *error)
{
    const char *group, *key;
    if (sd_bus_message_read(message, "ss", &group, &key) > 0 &&
        strcmp(group, PORTAL_APPEARANCE) == 0 && strcmp(key, "color-scheme") == 0) {
        return apply_portal_reply(message);
    }
    return 0;
}

static void read_portal_scheme(void)
{
    dbus_call_method_str2(PORTAL_SERVICE, PORTAL_PATH, PORTAL_SETTINGS, "Read",
                          PORTAL_APPEARANCE, "color-scheme", false, handle_portal_read, NULL);
}

static int handle_name_owner_changed(sd_bus_message *message, void *data, sd_bus_error *error)
{
    const char *name, *old_owner, *new_owner;
    if (sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner) <= 0) {
        return 0;
    }
    for (size_t i = 0; i < G_N_ELEMENTS(sources); i++) {
        if (strcmp(name, sources[i].service) == 0) {
            if (*new_owner) {
                read_gtk_theme(&sources[i]);
            } else {
                sources[i].type = THEME_TYPE_UNDEFINED;
                apply_appearance();
            }
            return 0;
        }
    }
    if (strcmp(name, PORTAL_SERVICE) == 0) {
        if (*new_owner) {
            read_portal_scheme();
        } else {
            portal_type = THEME_TYPE_UNDEFINED;
        }
    }
    return 0;
}

void gxde_appearance_init(void)
{
    dbus_match_signal("org.freedesktop.DBus", "/org/freedesktop/DBus",
                      "org.freedesktop.DBus", "NameOwnerChanged", handle_name_owner_changed, NULL);
    for (size_t i = 0; i < G_N_ELEMENTS(sources); i++) {
        struct appearance_source *source = &sources[i];
        dbus_match_signal(source->service, source->path, DBUS_PROPERTIES, "PropertiesChanged",
                          handle_properties_changed, source);
        dbus_match_signal(source->service, source->path, source->service, "Changed",
                          handle_appearance_changed, source);
        read_gtk_theme(source);
    }
    dbus_match_signal(PORTAL_SERVICE, PORTAL_PATH, PORTAL_SETTINGS, "SettingChanged",
                      handle_portal_changed, NULL);
    read_portal_scheme();
}
