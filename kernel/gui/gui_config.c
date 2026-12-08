/* ZurichOS GUI - persistent desktop configuration
 *
 * A deliberately tiny key=value store so the desktop can remember icon
 * positions and user preferences across reboots.  It lives on the FAT32
 * /etc mount when one is available; otherwise it stays in RAM for the
 * current boot.
 */

#include <gui/gui_config.h>
#include <fs/vfs.h>
#include <drivers/serial.h>
#include <string.h>

#define GUI_CONFIG_MAX 4096
#define GUI_CONFIG_PATH "/etc/zurich.cfg"

static char config_data[GUI_CONFIG_MAX];
static int  config_len = 0;
static int  config_loaded = 0;

static int cfg_find(const char *key, const char **val, int *len)
{
    int klen = (int)strlen(key);
    int pos = 0;

    while (pos < config_len) {
        int line_end = pos;
        while (line_end < config_len && config_data[line_end] != '\n')
            line_end++;

        if (line_end - pos > klen &&
            config_data[pos + klen] == '=' &&
            strncmp(config_data + pos, key, (uint32_t)klen) == 0) {
            *val = config_data + pos + klen + 1;
            *len = line_end - (pos + klen + 1);
            return 1;
        }
        pos = line_end + 1;
    }
    return 0;
}

static void cfg_append(char *dst, int *at, const char *src)
{
    while (*src && *at < GUI_CONFIG_MAX - 1)
        dst[(*at)++] = *src++;
}

static void cfg_append_int(char *dst, int *at, int value)
{
    char tmp[12];
    int n = 0;
    unsigned int v;

    if (value < 0) {
        if (*at < GUI_CONFIG_MAX - 1) dst[(*at)++] = '-';
        v = (unsigned int)(-value);
    } else {
        v = (unsigned int)value;
    }

    if (v == 0) {
        tmp[n++] = '0';
    } else {
        while (v > 0 && n < (int)sizeof(tmp)) {
            tmp[n++] = (char)('0' + (v % 10));
            v /= 10;
        }
    }
    while (n > 0 && *at < GUI_CONFIG_MAX - 1)
        dst[(*at)++] = tmp[--n];
}

void gui_config_init(void)
{
    if (config_loaded) return;
    config_loaded = 1;
    config_len = 0;
    config_data[0] = '\0';

    vfs_node_t *node = vfs_lookup(GUI_CONFIG_PATH);
    if (!node) {
        node = vfs_lookup("/etc/ZURICH.CFG");
    }
    if (!node || !node->read) return;

    uint32_t size = node->length;
    if (size >= GUI_CONFIG_MAX) size = GUI_CONFIG_MAX - 1;
    if (size == 0) return;

    int rd = vfs_read(node, 0, size, (uint8_t *)config_data);
    if (rd <= 0) return;
    config_len = rd;
    config_data[config_len] = '\0';

    for (int i = 0; i + 4 <= config_len; i++) {
        if (config_data[i] == '#' && config_data[i + 1] == 'E' &&
            config_data[i + 2] == 'N' && config_data[i + 3] == 'D') {
            config_len = i;
            config_data[config_len] = '\0';
            break;
        }
    }

    serial_printf("[GUI-CFG] Loaded %d bytes from %s\n", config_len, GUI_CONFIG_PATH);
}

int gui_config_get_int(const char *key, int def)
{
    const char *v;
    int len;
    if (!key || !cfg_find(key, &v, &len) || len <= 0) return def;

    int i = 0, neg = 0, out = 0;
    if (v[i] == '-') { neg = 1; i++; }
    for (; i < len; i++) {
        if (v[i] < '0' || v[i] > '9') break;
        out = out * 10 + (v[i] - '0');
    }
    return neg ? -out : out;
}

int gui_config_get_str(const char *key, char *out, int max)
{
    const char *v;
    int len;
    if (!key || !out || max <= 1) return 0;
    if (!cfg_find(key, &v, &len) || len <= 0) {
        out[0] = '\0';
        return 0;
    }
    if (len > max - 1) len = max - 1;
    memcpy(out, v, (uint32_t)len);
    out[len] = '\0';
    return len;
}

static void cfg_store(const char *key, const char *value)
{
    if (!key || !value) return;

    char tmp[GUI_CONFIG_MAX];
    int at = 0;
    int klen = (int)strlen(key);
    int pos = 0;

    while (pos < config_len) {
        int line_end = pos;
        while (line_end < config_len && config_data[line_end] != '\n')
            line_end++;
        int match = (line_end - pos > klen &&
                     config_data[pos + klen] == '=' &&
                     strncmp(config_data + pos, key, (uint32_t)klen) == 0);
        int sentinel = (line_end - pos >= 4 &&
                        config_data[pos] == '#' &&
                        config_data[pos + 1] == 'E' &&
                        config_data[pos + 2] == 'N' &&
                        config_data[pos + 3] == 'D');
        if (!match && !sentinel) {
            int n = line_end - pos;
            if (n > 0 && at + n < GUI_CONFIG_MAX - 1) {
                memcpy(tmp + at, config_data + pos, (uint32_t)n);
                at += n;
                if (at < GUI_CONFIG_MAX - 1) tmp[at++] = '\n';
            }
        }
        pos = line_end + 1;
    }

    cfg_append(tmp, &at, key);
    if (at < GUI_CONFIG_MAX - 1) tmp[at++] = '=';
    cfg_append(tmp, &at, value);
    if (at < GUI_CONFIG_MAX - 1) tmp[at++] = '\n';
    cfg_append(tmp, &at, "#END\n");
    tmp[at] = '\0';

    memcpy(config_data, tmp, (uint32_t)at + 1);
    config_len = at;
}

void gui_config_set_int(const char *key, int value)
{
    char tmp[16];
    int at = 0;
    cfg_append_int(tmp, &at, value);
    tmp[at] = '\0';
    cfg_store(key, tmp);
}

void gui_config_set_str(const char *key, const char *value)
{
    cfg_store(key, value ? value : "");
}

void gui_config_flush(void)
{
    if (!config_loaded) return;

    vfs_node_t *etc = vfs_lookup("/etc");
    if (!etc) {
        vfs_mkdir("/etc");
        etc = vfs_lookup("/etc");
    }
    if (!etc) return;

    vfs_node_t *node = vfs_lookup(GUI_CONFIG_PATH);
    if (!node) node = vfs_lookup("/etc/ZURICH.CFG");
    if (!node) {
        vfs_create(etc, "zurich.cfg", VFS_FILE);
        node = vfs_finddir(etc, "zurich.cfg");
        if (!node) node = vfs_lookup("/etc/ZURICH.CFG");
    }
    if (!node || !node->write) return;

    vfs_truncate(node);
    int wr = vfs_write(node, 0, (uint32_t)config_len, (uint8_t *)config_data);
    serial_printf("[GUI-CFG] Saved %d/%d bytes\n", wr, config_len);
}
