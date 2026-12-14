// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdio.h>
#include <string.h>

#include "src/shell/gxde/appearance/appearance.h"
#include "src/theme/theme_p.h"
#include "util/dbus.h"

#define APPEARANCE "com.deepin.daemon.Appearance"
#define APPEARANCE_PATH "/com/deepin/daemon/Appearance"
#define PORTAL "org.freedesktop.portal.Settings"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"

static sd_bus *bus;
static enum theme_type applied = THEME_TYPE_UNDEFINED;

struct subscription {
    sd_bus_message_handler_t handler;
    void *data;
};

static struct subscription gtk_read, gtk_changed, properties, portal_changed;

void theme_manager_apply_desktop_type(enum theme_type type)
{
    applied = type;
}

bool dbus_match_signal(const char *sender, const char *path, const char *interface,
                       const char *member, sd_bus_message_handler_t handler, void *data)
{
    struct subscription match = { handler, data };
    if (strcmp(interface, PORTAL) == 0 && strcmp(member, "SettingChanged") == 0) {
        portal_changed = match;
    } else if (strcmp(sender, APPEARANCE) == 0) {
        if (strcmp(member, "PropertiesChanged") == 0) {
            properties = match;
        } else if (strcmp(member, "Changed") == 0) {
            gtk_changed = match;
        }
    }
    return true;
}

bool dbus_call_method_str2(const char *service, const char *path, const char *interface,
                           const char *method, const char *first, const char *second, bool autostart,
                           sd_bus_message_handler_t handler, void *data)
{
    if (!autostart && strcmp(service, APPEARANCE) == 0 && strcmp(second, "GtkTheme") == 0) {
        gtk_read = (struct subscription){ handler, data };
    }
    return true;
}

static bool deliver(struct subscription subscription, sd_bus_message *message,
                    enum theme_type expected)
{
    bool ok = message && subscription.handler &&
              sd_bus_message_seal(message, 1, 0) >= 0 &&
              sd_bus_message_rewind(message, true) >= 0 &&
              subscription.handler(message, subscription.data, NULL) >= 0 && applied == expected;
    sd_bus_message_unref(message);
    return ok;
}

static bool send_portal(uint32_t scheme, enum theme_type expected)
{
    sd_bus_message *message = NULL;
    if (sd_bus_message_new_signal(bus, &message, PORTAL_PATH, PORTAL, "SettingChanged") < 0 ||
        sd_bus_message_append(message, "ssv", "org.freedesktop.appearance",
                              "color-scheme", "u", scheme) < 0) {
        sd_bus_message_unref(message);
        return false;
    }
    return deliver(portal_changed, message, expected);
}

static bool send_gtk(const char *name, bool initial, enum theme_type expected)
{
    sd_bus_message *message = NULL;
    if (sd_bus_message_new_signal(bus, &message, APPEARANCE_PATH, APPEARANCE, "Changed") < 0 ||
        (initial ? sd_bus_message_append(message, "v", "s", name)
                 : sd_bus_message_append(message, "ss", "gtk", name)) < 0) {
        sd_bus_message_unref(message);
        return false;
    }
    return deliver(initial ? gtk_read : gtk_changed, message, expected);
}

static bool send_property(const char *name, const char *value, enum theme_type expected)
{
    sd_bus_message *message = NULL;
    if (sd_bus_message_new_signal(bus, &message, APPEARANCE_PATH,
                                  "org.freedesktop.DBus.Properties", "PropertiesChanged") < 0 ||
        sd_bus_message_append(message, "sa{sv}as", APPEARANCE, 1, name, "s", value, 0) < 0) {
        sd_bus_message_unref(message);
        return false;
    }
    return deliver(properties, message, expected);
}

int main(void)
{
    if (sd_bus_open_user(&bus) < 0) {
        return 1;
    }
    gxde_appearance_init();
    bool ok = send_portal(1, THEME_TYPE_DARK) &&
              send_gtk("deepin-light", true, THEME_TYPE_LIGHT) &&
              send_portal(1, THEME_TYPE_LIGHT) &&
              send_property("GtkTheme", "deepin-dark", THEME_TYPE_DARK) &&
              send_property("IconTheme", "deepin-light", THEME_TYPE_DARK) &&
              send_gtk("deepin-light", false, THEME_TYPE_LIGHT) &&
              send_gtk("deepin-auto", false, THEME_TYPE_DARK) &&
              send_portal(2, THEME_TYPE_LIGHT);
    sd_bus_unref(bus);
    if (!ok) {
        fputs("GXDE appearance did not follow the theme source\n", stderr);
        return 1;
    }
    return 0;
}
