/* fake-appd.c: the part of appd that Ocean needs to show a window. It reads the applications from /test/apps, one "ID PROCESS" in
   every line, and announces new ones like appd does after starting them. It prints the calls that it gets. */
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

#define PATH "/org/openwave/Applications"
#define INTERFACE "org.openwave.Applications1"

static const char xml[] =
    "<node><interface name='" INTERFACE "'>"
    "<method name='RegisterShell'/>"
    "<method name='SetSessionReady'><arg type='b' direction='in'/><arg type='b' direction='out'/></method>"
    "<method name='ListApplications'><arg type='aa{sv}' direction='out'/></method>"
    "<method name='GetRunningApplications'><arg type='aa{sv}' direction='out'/></method>"
    "<signal name='ApplicationStarted'><arg type='s'/><arg type='u'/></signal>"
    "</interface></node>";
static GHashTable *announced;

static GHashTable *applications(void)
{
    GHashTable *all = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char name[256];
    guint process;
    FILE *file = fopen("/test/apps", "r");
    while (file && fscanf(file, "%255s %u", name, &process) == 2) g_hash_table_insert(all, g_strdup(name), GUINT_TO_POINTER(process));
    if (file) fclose(file);
    return all;
}

static void call(GDBusConnection *bus, const char *sender, const char *path, const char *interface, const char *method,
                 GVariant *values, GDBusMethodInvocation *invocation, gpointer data)
{
    (void)bus; (void)sender; (void)path; (void)interface; (void)data;
    g_print("call %s\n", method);
    if (!strcmp(method, "RegisterShell")) {
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (!strcmp(method, "SetSessionReady")) {
        g_dbus_method_invocation_return_value(invocation, values);
        return;
    }
    gboolean running = !strcmp(method, "GetRunningApplications");
    GHashTable *all = applications();
    GHashTableIter entries;
    gpointer name, process;
    GVariantBuilder list;
    g_variant_builder_init(&list, G_VARIANT_TYPE("aa{sv}"));
    g_hash_table_iter_init(&entries, all);
    while (g_hash_table_iter_next(&entries, &name, &process)) {
        g_variant_builder_open(&list, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&list, "{sv}", "appId", g_variant_new_string(name));
        g_variant_builder_add(&list, "{sv}", "name", g_variant_new_string(name));
        g_variant_builder_add(&list, "{sv}", "launchable", g_variant_new_boolean(TRUE));
        g_variant_builder_add(&list, "{sv}", "pid", g_variant_new_uint32(running ? GPOINTER_TO_UINT(process) : 0));
        g_variant_builder_close(&list);
    }
    g_hash_table_unref(all);
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(aa{sv})", &list));
}

static gboolean announce(gpointer bus)
{
    GHashTable *all = applications();
    GHashTableIter entries;
    gpointer name, process;
    g_hash_table_iter_init(&entries, all);
    while (g_hash_table_iter_next(&entries, &name, &process)) {
        if (g_hash_table_lookup(announced, name) == process) continue;
        g_hash_table_insert(announced, g_strdup(name), process);
        g_dbus_connection_emit_signal(bus, NULL, PATH, INTERFACE, "ApplicationStarted",
                                      g_variant_new("(su)", (char *)name, GPOINTER_TO_UINT(process)), NULL);
    }
    g_hash_table_unref(all);
    return G_SOURCE_CONTINUE;
}

static void ready(GDBusConnection *bus, const char *name, gpointer data)
{
    (void)bus; (void)name; (void)data;
    g_print("ready\n");
}

static void lost(GDBusConnection *bus, const char *name, gpointer loop)
{
    (void)bus; (void)name;
    g_main_loop_quit(loop);
}

int main(void)
{
    static const GDBusInterfaceVTable table = {.method_call = call};
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    GError *error = NULL;
    setvbuf(stdout, NULL, _IOLBF, 0);
    announced = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GDBusNodeInfo *node = g_dbus_node_info_new_for_xml(xml, &error);
    GDBusConnection *bus = node ? g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error) : NULL;
    if (!bus || !g_dbus_connection_register_object(bus, PATH, node->interfaces[0], &table, NULL, NULL, &error)) {
        g_printerr("fake-appd: %s\n", error->message);
        return 1;
    }
    g_bus_own_name_on_connection(bus, "org.openwave.Applications", G_BUS_NAME_OWNER_FLAGS_NONE, ready, lost, loop, NULL);
    g_timeout_add(300, announce, bus);
    g_main_loop_run(loop);
    return 1;
}
