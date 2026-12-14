#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <dlfcn.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/types.h>
#include <unistd.h>
#include <glib/gstdio.h>

typedef int32_t (*sdk_init_fn)(const char *);
typedef int32_t (*sdk_start_fn)(int32_t *);
typedef int32_t (*sdk_stop_fn)(void);
typedef int32_t (*sdk_quit_fn)(void);
typedef int32_t (*sdk_opt_in_fn)(void);
typedef int32_t (*sdk_opt_out_fn)(void);
typedef int32_t (*sdk_is_opted_in_fn)(int32_t *);
typedef int32_t (*sdk_is_running_fn)(int32_t *);

static GtkWidget *cpu_value, *memory_value, *disk_value, *uptime_value;
static GtkWidget *network_value, *sdk_value, *enable_button, *disable_button;
static GtkWidget *history_value, *history_button;
static gboolean sdk_initialized = FALSE;
static gboolean api_key_available = FALSE;
static gboolean sdk_library_loaded = FALSE;
static gboolean prior_consent = FALSE;
static int sdk_init_error = 0;
static char *api_key = NULL;
static void *sdk_library = NULL;
static sdk_init_fn sdk_init;
static sdk_start_fn sdk_start;
static sdk_stop_fn sdk_stop;
static sdk_quit_fn sdk_quit;
static sdk_opt_in_fn sdk_opt_in;
static sdk_opt_out_fn sdk_opt_out;
static sdk_is_opted_in_fn sdk_is_opted_in;
static sdk_is_running_fn sdk_is_running;
static unsigned long long previous_total = 0, previous_idle = 0;
static double current_cpu = 0.0, current_memory_percent = 0.0, current_disk_percent = 0.0;
static unsigned long long current_uptime = 0;
static unsigned int current_interfaces = 0;
static gint64 last_history_sample = 0;

static void set_text(GtkWidget *label, const char *text)
{
    gtk_label_set_text(GTK_LABEL(label), text);
}

static char *load_api_key(void)
{
    const char *env = g_getenv("HGSDK_API_KEY");
    if (env && *env)
        return g_strdup(env);

    const char *home = g_get_home_dir();
    char *path = g_build_filename(home, ".config", "ubuntu-system-health", "hgsdk.key", NULL);
    struct stat st;
    char *result = NULL;
    if (lstat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
        (st.st_mode & (S_IRWXG | S_IRWXO)) == 0 && st.st_size > 0 && st.st_size <= 4096) {
        gchar *contents = NULL;
        gsize length = 0;
        if (g_file_get_contents(path, &contents, &length, NULL)) {
            g_strstrip(contents);
            if (*contents)
                result = contents;
            else
                g_free(contents);
        }
    }
    g_free(path);
    return result;
}

static gboolean load_sdk_library(void)
{
    if (sdk_library_loaded)
        return TRUE;
    const char *paths[] = {
        "/opt/hgsdk/x64-glibc-2.23/lib/libhgsdk.so.1",
        "/usr/local/lib/libhgsdk.so.1",
        "libhgsdk.so.1",
        NULL
    };
    for (size_t i = 0; paths[i]; i++) {
        sdk_library = dlopen(paths[i], RTLD_NOW | RTLD_LOCAL);
        if (sdk_library)
            break;
    }
    if (!sdk_library)
        return FALSE;

#define LOAD_SDK_FN(field, name) do { \
    void *symbol = dlsym(sdk_library, name); \
    if (!symbol || sizeof(field) != sizeof(symbol)) { dlclose(sdk_library); sdk_library = NULL; return FALSE; } \
    memcpy(&(field), &symbol, sizeof(field)); \
} while (0)
    LOAD_SDK_FN(sdk_init, "hgsdk_init");
    LOAD_SDK_FN(sdk_start, "hgsdk_start");
    LOAD_SDK_FN(sdk_stop, "hgsdk_stop");
    LOAD_SDK_FN(sdk_quit, "hgsdk_quit");
    LOAD_SDK_FN(sdk_opt_in, "hgsdk_opt_in");
    LOAD_SDK_FN(sdk_opt_out, "hgsdk_opt_out");
    LOAD_SDK_FN(sdk_is_opted_in, "hgsdk_is_opted_in");
    LOAD_SDK_FN(sdk_is_running, "hgsdk_is_running");
#undef LOAD_SDK_FN
    sdk_library_loaded = TRUE;
    return TRUE;
}

static char *consent_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "ubuntu-system-health",
                            "honeygain-consent", NULL);
}

static gboolean has_app_consent(void)
{
    char *path = consent_path();
    struct stat st;
    gchar *content = NULL;
    gsize length = 0;
    gboolean accepted = lstat(path, &st) == 0 && S_ISREG(st.st_mode) &&
        st.st_uid == getuid() && (st.st_mode & (S_IRWXG | S_IRWXO)) == 0 &&
        g_file_get_contents(path, &content, &length, NULL) &&
        g_strcmp0(g_strstrip(content), "accepted") == 0;
    g_free(content);
    g_free(path);
    return accepted;
}

static gboolean save_app_consent(gboolean accepted)
{
    char *path = consent_path();
    char *directory = g_path_get_dirname(path);
    if (g_mkdir_with_parents(directory, 0700) != 0) {
        g_free(directory);
        g_free(path);
        return FALSE;
    }
    chmod(directory, 0700);
    gboolean ok;
    if (accepted) {
        ok = g_file_set_contents(path, "accepted\n", -1, NULL);
        if (ok)
            chmod(path, 0600);
    } else {
        ok = (g_unlink(path) == 0 || errno == ENOENT);
    }
    g_free(directory);
    g_free(path);
    return ok;
}

static int initialize_sdk(void)
{
    if (sdk_initialized)
        return 0;
    if (!load_sdk_library())
        return -1000;
    int rc = sdk_init(api_key);
    if (rc < 0)
        return rc;
    sdk_initialized = TRUE;
    return 0;
}

static gboolean read_cpu_usage(double *usage)
{
    FILE *file = fopen("/proc/stat", "r");
    if (!file)
        return FALSE;
    char line[256];
    unsigned long long user, nice, system, idle, iowait, irq, softirq, steal;
    if (!fgets(line, sizeof(line), file)) {
        fclose(file);
        return FALSE;
    }
    fclose(file);
    int count = sscanf(line, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                       &user, &nice, &system, &idle, &iowait, &irq, &softirq, &steal);
    if (count < 4)
        return FALSE;
    unsigned long long total = user + nice + system + idle + iowait + irq + softirq + steal;
    unsigned long long idle_all = idle + iowait;
    if (previous_total && total > previous_total) {
        unsigned long long total_delta = total - previous_total;
        unsigned long long idle_delta = idle_all - previous_idle;
        *usage = 100.0 * (double)(total_delta - idle_delta) / (double)total_delta;
    } else {
        *usage = 0.0;
    }
    previous_total = total;
    previous_idle = idle_all;
    return TRUE;
}

static void refresh_system_info(void)
{
    char text[256];
    double cpu = 0.0;
    if (read_cpu_usage(&cpu)) {
        g_snprintf(text, sizeof(text), "%.1f%%", cpu);
        current_cpu = cpu;
    } else {
        g_strlcpy(text, "無法讀取", sizeof(text));
    }
    set_text(cpu_value, text);

    struct sysinfo info;
    if (sysinfo(&info) == 0) {
        unsigned long long total = (unsigned long long)info.totalram * info.mem_unit;
        unsigned long long free_mem = (unsigned long long)info.freeram * info.mem_unit;
        unsigned long long used = total > free_mem ? total - free_mem : 0;
        current_memory_percent = total ? 100.0 * (double)used / (double)total : 0.0;
        g_snprintf(text, sizeof(text), "%.2f / %.2f GiB",
                   (double)used / 1073741824.0, (double)total / 1073741824.0);
        set_text(memory_value, text);
        unsigned long long seconds = (unsigned long long)info.uptime;
        current_uptime = seconds;
        g_snprintf(text, sizeof(text), "%llu 天 %02llu:%02llu",
                   seconds / 86400, (seconds / 3600) % 24, (seconds / 60) % 60);
        set_text(uptime_value, text);
    } else {
        set_text(memory_value, "無法讀取");
        set_text(uptime_value, "無法讀取");
    }

    struct statvfs fs;
    if (statvfs("/", &fs) == 0) {
        unsigned long long total = (unsigned long long)fs.f_blocks * fs.f_frsize;
        unsigned long long available = (unsigned long long)fs.f_bavail * fs.f_frsize;
        unsigned long long used = total > available ? total - available : 0;
        current_disk_percent = total ? 100.0 * (double)used / (double)total : 0.0;
        g_snprintf(text, sizeof(text), "%.2f / %.2f GiB",
                   (double)used / 1073741824.0, (double)total / 1073741824.0);
        set_text(disk_value, text);
    } else {
        set_text(disk_value, "無法讀取");
    }

    struct ifaddrs *ifaddr = NULL;
    unsigned int active = 0;
    if (getifaddrs(&ifaddr) == 0) {
        for (struct ifaddrs *it = ifaddr; it; it = it->ifa_next) {
            if (it->ifa_name && it->ifa_addr && it->ifa_addr->sa_family == AF_INET &&
                (it->ifa_flags & IFF_UP) && !(it->ifa_flags & IFF_LOOPBACK))
                active++;
        }
        freeifaddrs(ifaddr);
    }
    g_snprintf(text, sizeof(text), "%u 個啟用中的網路介面", active);
    current_interfaces = active;
    set_text(network_value, text);
}

static char *history_path(void)
{
    return g_build_filename(g_get_user_data_dir(), "ubuntu-system-health",
                            "health-history.csv", NULL);
}

static void update_history_summary(void)
{
    if (!prior_consent) {
        set_text(history_value, "同意並啟用 SDK 後，開始記錄本機指標（每分鐘一次）。");
        gtk_widget_set_sensitive(history_button, FALSE);
        return;
    }
    gtk_widget_set_sensitive(history_button, TRUE);
    char *path = history_path();
    gchar *contents = NULL;
    gsize length = 0;
    if (!g_file_get_contents(path, &contents, &length, NULL)) {
        set_text(history_value, "已解鎖；收集第一筆資料中，趨勢每分鐘更新。");
        g_free(path);
        return;
    }
    gint64 cutoff = g_get_real_time() / G_USEC_PER_SEC - 86400;
    unsigned int count = 0;
    double cpu_sum = 0.0, cpu_min = 101.0, cpu_max = -1.0;
    double mem_sum = 0.0, mem_min = 101.0, mem_max = -1.0;
    char **lines = g_strsplit(contents, "\n", -1);
    for (size_t i = 1; lines[i]; i++) {
        long long ts = 0, uptime = 0;
        double cpu = 0.0, mem = 0.0, disk = 0.0;
        unsigned int interfaces = 0;
        if (sscanf(lines[i], "%lld,%lf,%lf,%lf,%lld,%u", &ts, &cpu, &mem,
                   &disk, &uptime, &interfaces) != 6 || ts < cutoff)
            continue;
        (void)disk; (void)uptime; (void)interfaces;
        count++;
        cpu_sum += cpu; mem_sum += mem;
        if (cpu < cpu_min) cpu_min = cpu;
        if (cpu > cpu_max) cpu_max = cpu;
        if (mem < mem_min) mem_min = mem;
        if (mem > mem_max) mem_max = mem;
    }
    char summary[256];
    if (count) {
        g_snprintf(summary, sizeof(summary),
            "最近 24 小時：%u 筆；CPU 平均 %.1f%%（%.1f–%.1f%%），記憶體平均 %.1f%%（%.1f–%.1f%%）。",
            count, cpu_sum / count, cpu_min, cpu_max, mem_sum / count, mem_min, mem_max);
    } else {
        g_strlcpy(summary, "已解鎖；尚無最近 24 小時資料，趨勢每分鐘更新。", sizeof(summary));
    }
    set_text(history_value, summary);
    g_strfreev(lines); g_free(contents); g_free(path);
}

static void record_history_sample(void)
{
    if (!prior_consent)
        return;
    gint64 now = g_get_real_time() / G_USEC_PER_SEC;
    if (last_history_sample && now - last_history_sample < 60)
        return;
    char *path = history_path();
    char *directory = g_path_get_dirname(path);
    if (g_mkdir_with_parents(directory, 0700) != 0) {
        g_free(directory); g_free(path); return;
    }
    chmod(directory, 0700);
    gboolean new_file = !g_file_test(path, G_FILE_TEST_EXISTS);
    FILE *file = g_fopen(path, "a");
    if (file) {
        if (new_file)
            fputs("unix_time_utc,cpu_percent,memory_percent,disk_percent,uptime_seconds,active_interfaces\n", file);
        fprintf(file, "%lld,%.2f,%.2f,%.2f,%llu,%u\n", (long long)now,
                current_cpu, current_memory_percent, current_disk_percent,
                current_uptime, current_interfaces);
        if (fclose(file) == 0) {
            chmod(path, 0600);
            last_history_sample = now;
        }
    }
    g_free(directory); g_free(path);
}

static void export_history(GtkButton *button, gpointer unused)
{
    (void)button; (void)unused;
    char *path = history_path();
    GtkWidget *dialog = gtk_file_chooser_dialog_new("匯出系統健康報告", NULL,
        GTK_FILE_CHOOSER_ACTION_SAVE, "取消", GTK_RESPONSE_CANCEL,
        "匯出 CSV", GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
    GDateTime *now = g_date_time_new_now_local();
    char *stamp = g_date_time_format(now, "%Y%m%d-%H%M%S");
    char *filename = g_strdup_printf("ubuntu-system-health-report-%s.csv", stamp);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), filename);
    g_free(filename); g_free(stamp); g_date_time_unref(now);
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char *destination = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        gchar *contents = NULL; gsize length = 0;
        if (g_file_get_contents(path, &contents, &length, NULL)) {
            GError *error = NULL;
            if (!g_file_set_contents(destination, contents, length, &error)) {
                GtkWidget *message = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL,
                    GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "無法匯出報告：%s", error->message);
                gtk_dialog_run(GTK_DIALOG(message)); gtk_widget_destroy(message); g_error_free(error);
            }
            g_free(contents);
        }
        g_free(destination);
    }
    gtk_widget_destroy(dialog); g_free(path);
}

static void clear_history(void)
{
    char *path = history_path();
    g_unlink(path);
    g_free(path);
    last_history_sample = 0;
}

static void refresh_sdk_status(void)
{
    if (!api_key_available) {
        set_text(sdk_value, "尚未設定 SDK API key；頻寬分享保持關閉");
        gtk_widget_set_sensitive(enable_button, FALSE);
        gtk_widget_set_sensitive(disable_button, prior_consent);
        return;
    }
    if (!sdk_initialized) {
        if (sdk_init_error) {
            char error_text[128];
            g_snprintf(error_text, sizeof(error_text), "SDK 初始化失敗（錯誤碼：%d）", sdk_init_error);
            set_text(sdk_value, error_text);
        } else {
            set_text(sdk_value, prior_consent ? "先前已同意；SDK 尚未連線" : "未同意；SDK 尚未載入");
        }
        gtk_widget_set_sensitive(enable_button, !prior_consent);
        gtk_widget_set_sensitive(disable_button, prior_consent);
        return;
    }

    int32_t opted_in = 0, running = 0;
    if (!sdk_is_opted_in || sdk_is_opted_in(&opted_in) < 0) {
        set_text(sdk_value, "無法讀取同意狀態");
        gtk_widget_set_sensitive(enable_button, FALSE);
        gtk_widget_set_sensitive(disable_button, FALSE);
        return;
    }
    gtk_widget_set_sensitive(enable_button, !opted_in);
    gtk_widget_set_sensitive(disable_button, opted_in);
    if (opted_in && sdk_is_running(&running) == 0 && running)
        set_text(sdk_value, "已同意，服務運作中");
    else if (opted_in)
        set_text(sdk_value, "已同意，服務正在啟動或已停止");
    else
        set_text(sdk_value, "未同意；服務未啟動");
}

static gboolean refresh_all(gpointer unused)
{
    (void)unused;
    refresh_system_info();
    refresh_sdk_status();
    record_history_sample();
    update_history_summary();
    return G_SOURCE_CONTINUE;
}

static void consent_check_toggled(GtkToggleButton *check, gpointer accept_button)
{
    gtk_widget_set_sensitive(GTK_WIDGET(accept_button), gtk_toggle_button_get_active(check));
}

static void show_error(const char *title, int code)
{
    char message[256];
    g_snprintf(message, sizeof(message), "%s（SDK 錯誤碼：%d）", title, code);
    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL,
        GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", message);
    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

static void enable_sharing(GtkButton *button, gpointer unused)
{
    (void)button;
    (void)unused;
    if (!sdk_initialized)
        return;

    GtkWidget *dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL,
        GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "選擇是否啟用 Honeygain 頻寬分享");
    gtk_message_dialog_format_secondary_markup(GTK_MESSAGE_DIALOG(dialog),
        "若同意，Honeygain SDK 會使用這台裝置的網際網路連線作為出口節點，並可將此裝置的 IP 位址用於商業用途。Honeygain 的合作夥伴會透過服務存取公開來源的網頁資料。此功能會在背景運作。啟用後可解鎖本機歷史趨勢與 CSV 報告匯出；健康指標只儲存在本機，不會由本程式上傳。拒絕不影響即時系統檢查；啟用後可隨時在本程式停用。撤回同意會清除歷史記錄。\n\n請先閱讀 <a href=\"https://sdk.honeygain.com/tos/\">Honeygain 使用條款</a> 與 <a href=\"https://sdk.honeygain.com/privacy-policy/\">隱私權政策</a>，再決定是否繼續。");
    gtk_dialog_add_button(GTK_DIALOG(dialog), "取消", GTK_RESPONSE_CANCEL);
    GtkWidget *accept = gtk_dialog_add_button(GTK_DIALOG(dialog), "同意並啟用", GTK_RESPONSE_ACCEPT);
    gtk_widget_set_sensitive(accept, FALSE);
    GtkWidget *check = gtk_check_button_new_with_label("我已閱讀並了解上述頻寬分享及 IP 位址用途，並同意啟用。");
    GtkWidget *area = gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(dialog));
    gtk_box_pack_start(GTK_BOX(area), check, FALSE, FALSE, 8);
    g_signal_connect(check, "toggled", G_CALLBACK(consent_check_toggled), accept);
    gtk_widget_show(check);
    int response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    if (response == GTK_RESPONSE_ACCEPT) {
        if (!save_app_consent(TRUE)) {
            show_error("無法安全儲存同意狀態", -1001);
            return;
        }
        prior_consent = TRUE;
        int rc = initialize_sdk();
        if (rc < 0) {
            sdk_init_error = rc;
            show_error(rc == -1000 ? "同意已儲存。找不到 Honeygain SDK；請依官方指南安裝 SDK，然後重新開啟本程式。" : "初始化 Honeygain SDK 失敗", rc);
            refresh_sdk_status();
            return;
        }
        rc = sdk_opt_in();
        if (rc < 0) {
            show_error("儲存使用者同意失敗", rc);
            return;
        }
        int32_t started = 0;
        rc = sdk_start(&started);
        if (rc < 0) {
            sdk_opt_out();
            save_app_consent(FALSE);
            prior_consent = FALSE;
            clear_history();
            show_error("啟動 Honeygain SDK 失敗", rc);
            update_history_summary();
            return;
        }
        prior_consent = TRUE;
        refresh_sdk_status();
    }
}

static void disable_sharing(GtkButton *button, gpointer unused)
{
    (void)button;
    (void)unused;
    int stop_rc = sdk_initialized ? sdk_stop() : 0;
    int optout_rc = sdk_initialized ? sdk_opt_out() : 0;
    if (stop_rc < 0 || optout_rc < 0) {
        show_error("停止或撤回同意時發生錯誤", stop_rc < 0 ? stop_rc : optout_rc);
        return;
    }
    save_app_consent(FALSE);
    prior_consent = FALSE;
    clear_history();
    update_history_summary();
    refresh_sdk_status();
}

static GtkWidget *make_value_label(const char *initial)
{
    GtkWidget *label = gtk_label_new(initial);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    return label;
}

static void add_row(GtkWidget *grid, int row, const char *name, GtkWidget **value)
{
    GtkWidget *title = gtk_label_new(name);
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_grid_attach(GTK_GRID(grid), title, 0, row, 1, 1);
    *value = make_value_label("讀取中…");
    gtk_grid_attach(GTK_GRID(grid), *value, 1, row, 1, 1);
}

static void on_destroy(GtkWidget *widget, gpointer unused)
{
    (void)widget;
    (void)unused;
    if (sdk_initialized) {
        sdk_stop();
        sdk_quit();
        sdk_initialized = FALSE;
    }
    if (sdk_library_loaded) {
        dlclose(sdk_library);
        sdk_library_loaded = FALSE;
    }
    if (api_key) {
        memset(api_key, 0, strlen(api_key));
        g_free(api_key);
        api_key = NULL;
    }
    gtk_main_quit();
}

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);
    api_key = load_api_key();
    api_key_available = api_key != NULL;
    prior_consent = has_app_consent();
    if (prior_consent && api_key_available) {
        int rc = initialize_sdk();
        if (rc == 0) {
            int32_t opted_in = 0;
            if (sdk_is_opted_in(&opted_in) == 0 && !opted_in)
                sdk_opt_in();
            int32_t state = 0;
            if (sdk_start(&state) < 0) {
                save_app_consent(FALSE);
                prior_consent = FALSE;
                clear_history();
            }
        } else {
            sdk_init_error = rc;
        }
    }

    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "Ubuntu 系統健康檢查");
    gtk_window_set_default_size(GTK_WINDOW(window), 620, 560);
    gtk_container_set_border_width(GTK_CONTAINER(window), 18);
    g_signal_connect(window, "destroy", G_CALLBACK(on_destroy), NULL);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_container_add(GTK_CONTAINER(window), outer);
    GtkWidget *heading = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(heading), "<span size='xx-large' weight='bold'>系統健康檢查</span>");
    gtk_widget_set_halign(heading, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(outer), heading, FALSE, FALSE, 0);

    GtkWidget *frame = gtk_frame_new("本機狀態（只在本機顯示）");
    gtk_box_pack_start(GTK_BOX(outer), frame, FALSE, FALSE, 0);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 9);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
    gtk_container_set_border_width(GTK_CONTAINER(grid), 12);
    gtk_container_add(GTK_CONTAINER(frame), grid);
    add_row(grid, 0, "CPU 使用率", &cpu_value);
    add_row(grid, 1, "記憶體使用量", &memory_value);
    add_row(grid, 2, "根目錄磁碟", &disk_value);
    add_row(grid, 3, "系統運行時間", &uptime_value);
    add_row(grid, 4, "網路介面", &network_value);

    GtkWidget *sdk_frame = gtk_frame_new("選用功能：Honeygain 頻寬分享");
    gtk_box_pack_start(GTK_BOX(outer), sdk_frame, FALSE, FALSE, 0);
    GtkWidget *sdk_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(sdk_box), 12);
    gtk_container_add(GTK_CONTAINER(sdk_frame), sdk_box);
    sdk_value = make_value_label("檢查中…");
    gtk_box_pack_start(GTK_BOX(sdk_box), sdk_value, FALSE, FALSE, 0);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    enable_button = gtk_button_new_with_label("閱讀說明並選擇啟用");
    disable_button = gtk_button_new_with_label("停止並撤回同意");
    gtk_box_pack_start(GTK_BOX(buttons), enable_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(buttons), disable_button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(sdk_box), buttons, FALSE, FALSE, 0);
    g_signal_connect(enable_button, "clicked", G_CALLBACK(enable_sharing), NULL);
    g_signal_connect(disable_button, "clicked", G_CALLBACK(disable_sharing), NULL);

    GtkWidget *history_frame = gtk_frame_new("獎勵功能：歷史趨勢與報告匯出");
    gtk_box_pack_start(GTK_BOX(outer), history_frame, FALSE, FALSE, 0);
    GtkWidget *history_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(history_box), 12);
    gtk_container_add(GTK_CONTAINER(history_frame), history_box);
    history_value = make_value_label("檢查同意狀態…");
    gtk_label_set_line_wrap(GTK_LABEL(history_value), TRUE);
    gtk_box_pack_start(GTK_BOX(history_box), history_value, FALSE, FALSE, 0);
    history_button = gtk_button_new_with_label("匯出歷史報告（CSV）");
    gtk_widget_set_halign(history_button, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(history_box), history_button, FALSE, FALSE, 0);
    g_signal_connect(history_button, "clicked", G_CALLBACK(export_history), NULL);

    GtkWidget *note = gtk_label_new("系統檢查不需啟用頻寬分享；此功能預設關閉，並可隨時退出。");
    gtk_label_set_xalign(GTK_LABEL(note), 0.0f);
    gtk_box_pack_start(GTK_BOX(outer), note, FALSE, FALSE, 0);

    refresh_all(NULL);
    g_timeout_add_seconds(2, refresh_all, NULL);
    gtk_widget_show_all(window);
    gtk_main();
    return EXIT_SUCCESS;
}
