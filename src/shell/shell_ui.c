// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/shell_ui.h"

#include "src/view/view_p.h"

static const struct server_decoration_impl *server_decoration = &gxde_server_decoration;

bool server_decoration_manager_create(struct view_manager *view_manager)
{
    bool material = view_manager->server->options.use_material_shell;
    server_decoration = material ? &material_server_decoration : &gxde_server_decoration;
    return server_decoration->create(view_manager);
}

void ssd_set_shadow_override(struct kywc_view *view, bool enabled, int radius, int offset_x,
                             int offset_y, const float color[static 4])
{
    server_decoration->set_shadow_override(view, enabled, radius, offset_x, offset_y, color);
}

void ssd_set_border_override(struct kywc_view *view, bool enabled, int width,
                             const float color[static 4])
{
    server_decoration->set_border_override(view, enabled, width, color);
}

static const struct multitask_view_impl *multitask_view = &gxde_multitask_view;

bool multitask_view_create(struct view_manager *view_manager)
{
    bool material = view_manager->server->options.use_material_shell;
    multitask_view = material ? &material_multitask_view : &gxde_multitask_view;
    return multitask_view->create(view_manager);
}

bool multitask_view_toggle(void)
{
    return multitask_view->toggle();
}

static const struct present_windows_impl *present_windows = &gxde_present_windows;

bool present_windows_create(struct view_manager *view_manager)
{
    bool material = view_manager->server->options.use_material_shell;
    present_windows = material ? &material_present_windows : &gxde_present_windows;
    return present_windows->create(view_manager);
}

bool present_windows_toggle(void)
{
    return present_windows->toggle();
}

bool present_windows_show_uuids(const char *const *uuids, size_t count)
{
    return present_windows->show_uuids(uuids, count);
}

bool present_windows_portal_begin(void)
{
    return present_windows->portal_begin();
}

void present_windows_portal_end(void)
{
    present_windows->portal_end();
}

bool present_windows_portal_active(void)
{
    return present_windows->portal_active();
}

bool present_windows_portal_in_area(int x, int y)
{
    return present_windows->portal_in_area(x, y);
}

void present_windows_portal_set_reserved(int x, int y, int w, int h)
{
    present_windows->portal_set_reserved(x, y, w, h);
}

struct view *present_windows_portal_view_at(double lx, double ly, double *sx, double *sy)
{
    return present_windows->portal_view_at(lx, ly, sx, sy);
}

size_t present_windows_portal_item_count(void)
{
    return present_windows->portal_item_count();
}

struct view *present_windows_portal_item(size_t index, struct kywc_box *box)
{
    return present_windows->portal_item(index, box);
}
