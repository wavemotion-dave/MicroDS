// =====================================================================================
// Copyright (c) 2025-2026 Dave Bernazzani (wavemotion-dave)
//
// Copying and distribution of this emulator, its source code and associated
// readme files, with or without modification, are permitted in any medium without
// royalty provided this copyright notice is used and wavemotion-dave and eyalabraham
// (Dragon 32 emu core) are thanked profusely.
//
// The Micro-DS emulator is offered as-is, without any warranty. Please see readme.md
//
//
// This entire file was produced with Copilot (free Github edition).
// =====================================================================================


/*
 * MCX32-SD mailbox and SD-card file service.
 *
 * The mailbox protocol and BASIC file formats are adapted from the
 * public-domain VMC10 for Linux implementation in Extras/vmc10-linux-main.
 * 
 * This file also contains the C implementation of  the MCX32-SD 3.1 Installer Unpack
 * which was gleaned from the Python Script in the aforementioned VMC10 emulator.
 * 
 * Those two things were graciously placed into the Public Domain by the author
 * of vmc10-linux: Mark Abene (phiber1).
 */
 
 
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mem.h"
#include "MicroUtils.h"

#define SD_MAX_OPEN_FILES  5
#define SD_HANDLE_COUNT    16
#define SD_MAX_FILE_SIZE   (48*1024)
#define SD_OUTPUT_SIZE     (SD_MAX_FILE_SIZE + 2)
#define SD_PATH_SIZE       256
#define SD_NAME_SIZE       256
#define BASIC_START        0x4346

#define MCX32_SD_BANK_SIZE      0x2000
#define MCX32_SD_INSTALLER_SIZE (7 * MCX32_SD_BANK_SIZE)
#define MCX32_SD_FLASH_BANKS    16

u8 sd_write = 0;

bool mcx32_sd_unpack_installer(const char *filename)
{
    FILE *installer_file = NULL;
    FILE *flash_file = NULL;
    uint8_t *installer = NULL;
    bool ok = false;
    long installer_size;

    if (!filename || !filename[0]) return false;

    installer_file = fopen(filename, "rb");
    if (!installer_file) goto done;
    if (fseek(installer_file, 0, SEEK_END) != 0) goto done;
    installer_size = ftell(installer_file);
    if (installer_size != MCX32_SD_INSTALLER_SIZE ||
        fseek(installer_file, 0, SEEK_SET) != 0)
        goto done;

    installer = malloc(MCX32_SD_INSTALLER_SIZE);
    if (!installer) goto done;
    if (fread(installer, 1, MCX32_SD_INSTALLER_SIZE, installer_file) !=
        MCX32_SD_INSTALLER_SIZE)
        goto done;
    if (fclose(installer_file) != 0) {
        installer_file = NULL;
        goto done;
    }
    installer_file = NULL;

    if (installer[6 * MCX32_SD_BANK_SIZE] != 0x7e ||
        installer[6 * MCX32_SD_BANK_SIZE + 1] != 0x27 ||
        installer[6 * MCX32_SD_BANK_SIZE + 2] != 0xed ||
        installer[MCX32_SD_INSTALLER_SIZE - 2] != 0x2b ||
        installer[MCX32_SD_INSTALLER_SIZE - 1] != 0x00 ||
        memcmp(installer + MCX32_SD_BANK_SIZE, "MX4K", 4) != 0 ||
        memcmp(installer + 2 * MCX32_SD_BANK_SIZE + 0x45, "MX10", 4) != 0)
        goto done;

    flash_file = fopen("/roms/bios/mcx32-sd.bin", "wb");
    if (!flash_file) goto done;

    if (fwrite(installer + 6 * MCX32_SD_BANK_SIZE, 1,
               MCX32_SD_BANK_SIZE, flash_file) != MCX32_SD_BANK_SIZE)
        goto done;
    for (int bank = 1; bank <= 5; bank++) {
        if (fwrite(installer + bank * MCX32_SD_BANK_SIZE, 1,
                   MCX32_SD_BANK_SIZE, flash_file) != MCX32_SD_BANK_SIZE)
            goto done;
    }

    memset(installer, 0xff, MCX32_SD_BANK_SIZE);
    for (int bank = 6; bank < MCX32_SD_FLASH_BANKS; bank++) {
        if (fwrite(installer, 1, MCX32_SD_BANK_SIZE, flash_file) !=
            MCX32_SD_BANK_SIZE)
            goto done;
    }
    ok = true;

done:
    if (flash_file && fclose(flash_file) != 0) ok = false;
    if (installer_file && fclose(installer_file) != 0) ok = false;
    free(installer);
    return ok;
}

enum {
    SD_E_FC = 8, SD_E_IO = 34, SD_E_FD = 50, SD_E_AO = 52,
    SD_E_NO = 54, SD_E_NE = 40, SD_E_WP = 42, SD_E_FN = 44,
    SD_E_FS = 46, SD_E_IE = 48, SD_E_AE = 58, SD_E_DF = 60
};

enum {
    SD_IDLE, SD_PATH_LETTER, SD_PATH_NAME, SD_PATH_NAME2, SD_SAVE_HEADER,
    SD_INPUT_DATA, SD_HANDLE_LETTER, SD_HANDLE_FILE, SD_HANDLE_ARG
};

typedef struct {
    FILE *stream;
    char path[SD_PATH_SIZE * 2];
    bool truncate_pending;
    bool open;
    bool writable;
    long position;
    bool write_pending;
    int write_buffer_slot;
    size_t write_buffer_len;
    long write_buffer_offset;
} sd_handle;

static uint8_t sd_output[SD_OUTPUT_SIZE];
static uint8_t sd_input[SD_MAX_FILE_SIZE];
static uint8_t sd_file_data[SD_MAX_FILE_SIZE];
static uint8_t sd_work[SD_MAX_FILE_SIZE];
static uint8_t sd_write_buffers[SD_MAX_OPEN_FILES][SD_MAX_FILE_SIZE];
static bool sd_write_buffer_used[SD_MAX_OPEN_FILES];
static size_t sd_output_len, sd_output_pos, sd_input_len, sd_input_need;
static int sd_open_file_count;
static int sd_state, sd_error, sd_name_len, sd_name2_len, sd_header_len, sd_arg_len;
static uint8_t sd_prefix, sd_letter, sd_trailer, sd_file;
static uint8_t sd_header[6];
static uint32_t sd_arg;
static char sd_name[SD_NAME_SIZE], sd_name2[SD_NAME_SIZE];
static char sd_root[SD_PATH_SIZE], sd_cwd[SD_PATH_SIZE], sd_progdir[SD_PATH_SIZE];
static sd_handle sd_handles[SD_HANDLE_COUNT];

static char sd_token_storage[1024];
static const char *sd_tokens[128];

static bool sd_flush_write_buffer(sd_handle *handle);
static bool sd_flush_write_buffers(void);

static int sd_allocate_write_buffer(void)
{
    for (int i = 0; i < SD_MAX_OPEN_FILES; i++) {
        if (!sd_write_buffer_used[i]) {
            sd_write_buffer_used[i] = true;
            return i;
        }
    }
    return -1;
}

static void sd_fail(int code)
{
    sd_error = code;
}

static bool sd_open_handle_stream(sd_handle *handle)
{
    if (!handle->open) return false;
    if (handle->stream) return true;

    FILE *file = fopen(handle->path, handle->writable ? "r+b" : "rb");
    if (!file) { sd_fail(SD_E_WP); return false; }
    if (fseek(file, handle->position, SEEK_SET) != 0) {
        fclose(file);
        sd_fail(SD_E_IE);
        return false;
    }
    handle->stream = file;
    return true;
}

static bool sd_queue_write(int index, const uint8_t *data, size_t length)
{
    sd_handle *handle = &sd_handles[index];
    if (!handle->open) { sd_fail(SD_E_NO); return false; }
    if (!handle->writable) { sd_fail(SD_E_DF); return false; }

    for (int i = 0; i < SD_HANDLE_COUNT; i++) {
        sd_handle *other = &sd_handles[i];
        if (i != index && other->write_pending &&
            !strcasecmp(other->path, handle->path) &&
            !sd_flush_write_buffer(other)) return false;
    }

    if (handle->write_pending &&
        length > SD_MAX_FILE_SIZE - handle->write_buffer_len &&
        !sd_flush_write_buffer(handle)) return false;

    if (!handle->write_pending) {
        if (!sd_open_handle_stream(handle)) return false;
        long offset = handle->truncate_pending ? 0 : ftell(handle->stream);
        if (offset < 0) { sd_fail(SD_E_IE); return false; }
        int buffer_slot = sd_allocate_write_buffer();
        if (buffer_slot < 0) { sd_fail(SD_E_FC); return false; }
        if (fclose(handle->stream) != 0) {
            handle->stream = NULL;
            sd_write_buffer_used[buffer_slot] = false;
            sd_fail(SD_E_WP);
            return false;
        }
        handle->stream = NULL;
        handle->write_pending = true;
        handle->write_buffer_slot = buffer_slot;
        handle->write_buffer_offset = offset;
        handle->write_buffer_len = 0;
        handle->position = offset;
    }

    if (length > SD_MAX_FILE_SIZE - handle->write_buffer_len ||
        handle->write_buffer_offset > LONG_MAX - (long)handle->write_buffer_len ||
        length > (size_t)(LONG_MAX - handle->write_buffer_offset -
                          (long)handle->write_buffer_len)) {
        sd_fail(SD_E_FS);
        return false;
    }
    if (length)
        memcpy(sd_write_buffers[handle->write_buffer_slot] + handle->write_buffer_len,
               data, length);
    handle->write_buffer_len += length;
    handle->position = handle->write_buffer_offset + (long)handle->write_buffer_len;
    sd_write = 40;
    return true;
}

static bool sd_flush_write_buffer(sd_handle *handle)
{
    if (!handle->write_pending) return true;
    if (!handle->open || !handle->writable) { sd_fail(SD_E_DF); return false; }

    for (int i = 0; i < SD_HANDLE_COUNT; i++) {
        sd_handle *other = &sd_handles[i];
        if (other != handle && other->open && other->stream &&
            !strcasecmp(other->path, handle->path)) {
            long position = ftell(other->stream);
            if (position < 0) { sd_fail(SD_E_IE); return false; }
            if (fclose(other->stream) != 0) {
                other->stream = NULL;
                sd_fail(SD_E_WP);
                return false;
            }
            other->stream = NULL;
            other->position = position;
        }
    }

    FILE *file = fopen(handle->path, handle->truncate_pending ? "wb+" : "r+b");
    if (!file) { sd_fail(SD_E_WP); return false; }
    handle->truncate_pending = false;

    bool ok = fseek(file, handle->write_buffer_offset, SEEK_SET) == 0;
    if (ok && handle->write_buffer_len &&
        fwrite(sd_write_buffers[handle->write_buffer_slot], 1, handle->write_buffer_len, file) !=
            handle->write_buffer_len)
        ok = false;
    if (fclose(file) != 0) ok = false;
    if (!ok) { sd_fail(SD_E_DF); return false; }

    handle->write_pending = false;
    sd_write_buffer_used[handle->write_buffer_slot] = false;
    handle->write_buffer_slot = -1;
    handle->write_buffer_len = 0;
    handle->write_buffer_offset = 0;
    return true;
}

static bool sd_flush_write_buffers(void)
{
    bool ok = true;
    for (int i = 0; i < SD_HANDLE_COUNT; i++) {
        if (!sd_flush_write_buffer(&sd_handles[i])) ok = false;
    }
    return ok;
}

static bool sd_flush_handle_writes(sd_handle *handle)
{
    if (!handle->open) return true;
    for (int i = 0; i < SD_HANDLE_COUNT; i++) {
        sd_handle *other = &sd_handles[i];
        if (other->write_pending &&
            (other == handle || !strcasecmp(other->path, handle->path)) &&
            !sd_flush_write_buffer(other)) return false;
    }
    return true;
}

static void sd_out_clear(void)
{
    sd_output_len = 0;
    sd_output_pos = 0;
}

static bool sd_out_bytes(const void *data, size_t size)
{
    if (size > sizeof(sd_output) - sd_output_len) {
        sd_fail(SD_E_FS);
        return false;
    }
    memcpy(sd_output + sd_output_len, data, size);
    sd_output_len += size;
    return true;
}

static bool sd_out_word(uint16_t data)
{
    uint8_t bytes[2] = {(uint8_t)(data >> 8), (uint8_t)data};
    return sd_out_bytes(bytes, sizeof(bytes));
}

static bool sd_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool sd_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static bool sd_has_extension(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(path, '.');
    return dot && (!slash || dot > slash);
}

static const char *sd_extension(const char *path)
{
    return sd_has_extension(path) ? strrchr(path, '.') : "";
}

static void sd_virtual_path(const char *name, char *out, size_t out_size)
{
    static char raw[SD_PATH_SIZE * 2];
    static char *parts[64];
    size_t count = 0;
    const char *base;

    if (name[0] == '/') {
        base = "";
    } else if (name[0] == '$' && (name[1] == '/' || name[1] == '\0')) {
        base = sd_progdir;
        name += name[1] ? 2 : 1;
    } else {
        base = sd_cwd;
    }
    snprintf(raw, sizeof(raw), "%s/%s", base, name);

    for (char *part = strtok(raw, "/"); part; part = strtok(NULL, "/")) {
        if (!strcmp(part, ".") || !*part) continue;
        if (!strcmp(part, "..")) {
            if (count) count--;
        } else if (count < sizeof(parts) / sizeof(parts[0])) {
            parts[count++] = part;
        } else {
            out[0] = '\0';
            return;
        }
    }

    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < count; i++) {
        int n = snprintf(out + used, out_size - used, "/%s", parts[i]);
        if (n < 0 || (size_t)n >= out_size - used) {
            out[0] = '\0';
            return;
        }
        used += (size_t)n;
    }
    if (!count) snprintf(out, out_size, "/");
}

static void sd_host_path(const char *virtual_path, char *out, size_t out_size)
{
    if (!virtual_path[0]) {
        out[0] = '\0';
        return;
    }
    static char path[SD_PATH_SIZE];
    snprintf(path, sizeof(path), "%s", virtual_path);
    snprintf(out, out_size, "%s", sd_root);

    for (char *part = strtok(path, "/"); part; part = strtok(NULL, "/")) {
        static char actual[SD_NAME_SIZE];
        actual[0] = '\0';
        DIR *dir = opendir(out);
        if (dir) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                if (!strcasecmp(entry->d_name, part)) {
                    snprintf(actual, sizeof(actual), "%s", entry->d_name);
                    break;
                }
            }
            closedir(dir);
        }
        size_t used = strlen(out);
        int n = snprintf(out + used, out_size - used, "%s%s",
                         used && out[used - 1] == '/' ? "" : "/",
                         actual[0] ? actual : part);
        if (n < 0 || (size_t)n >= out_size - used) {
            out[0] = '\0';
            return;
        }
    }
}

static void sd_resolve(const char *name, char *virtual_path, size_t virtual_size,
                       char *host_path, size_t host_size)
{
    sd_virtual_path(name, virtual_path, virtual_size);
    sd_host_path(virtual_path, host_path, host_size);
}

static bool sd_find_file(const char *name, const char *const *extensions,
                         char *path, size_t path_size)
{
    static char virtual_path[SD_PATH_SIZE], host_path[SD_PATH_SIZE * 2];
    sd_virtual_path(name, virtual_path, sizeof(virtual_path));

    if (!sd_has_extension(virtual_path) && extensions) {
        for (size_t i = 0; extensions[i]; i++) {
            static char candidate[SD_PATH_SIZE];
            snprintf(candidate, sizeof(candidate), "%s%s", virtual_path, extensions[i]);
            sd_host_path(candidate, host_path, sizeof(host_path));
            if (sd_exists(host_path) && !sd_is_dir(host_path)) {
                snprintf(path, path_size, "%s", host_path);
                return true;
            }
        }
    }
    sd_host_path(virtual_path, host_path, sizeof(host_path));
    snprintf(path, path_size, "%s", host_path);
    return sd_exists(path) && !sd_is_dir(path);
}

static bool sd_create_path(const char *name, const char *extension,
                           char *path, size_t path_size)
{
    static char virtual_path[SD_PATH_SIZE], candidate[SD_PATH_SIZE];
    sd_virtual_path(name, virtual_path, sizeof(virtual_path));
    if (!strcmp(virtual_path, "/")) return false;
    snprintf(candidate, sizeof(candidate), "%s%s", virtual_path,
             (!sd_has_extension(virtual_path) && extension) ? extension : "");
    sd_host_path(candidate, path, path_size);

    static char parent[SD_PATH_SIZE * 2];
    snprintf(parent, sizeof(parent), "%s", path);
    char *slash = strrchr(parent, '/');
    if (slash) {
        if (slash == parent) slash[1] = '\0';
        else *slash = '\0';
    }
    return sd_is_dir(parent);
}

static int sd_load_tokens(void)
{
    const uint8_t *table = MCX32SD + 0x0E00;
    size_t used = 0;
    int count = 0;
    for (size_t i = 0; i < 0x300 && count < 0x78 && used < sizeof(sd_token_storage) - 1; i++) {
        if ((table[i] & 0x7F) < 0x20) break;
        if (!i || (table[i - 1] & 0x80)) sd_tokens[count] = sd_token_storage + used;
        sd_token_storage[used++] = (char)(table[i] & 0x7F);
        if (table[i] & 0x80) {
            sd_token_storage[used++] = '\0';
            count++;
        }
    }
    return count;
}

static size_t sd_tokenize(const char *text, size_t length, uint8_t *out, size_t capacity)
{
    int token_count = sd_load_tokens();
    size_t input_pos = 0, output_pos = 0;
    while (input_pos < length) {
        size_t end = input_pos;
        while (end < length && text[end] != '\n' && text[end] != '\r') end++;
        size_t pos = input_pos;
        while (pos < end && (text[pos] == ' ' || text[pos] == '\t')) pos++;
        if (pos < end && isdigit((unsigned char)text[pos])) {
            unsigned line = 0;
            while (pos < end && isdigit((unsigned char)text[pos]))
                line = line * 10 + (unsigned)(text[pos++] - '0');
            if (pos < end && text[pos] == ' ') pos++;
            size_t start = output_pos;
            if (output_pos + 4 >= capacity) return 0;
            output_pos += 2;
            out[output_pos++] = (uint8_t)(line >> 8);
            out[output_pos++] = (uint8_t)line;
            bool quote = false, rem = false, data = false;
            while (pos < end && output_pos + 3 < capacity) {
                char ch = text[pos];
                if (rem) { out[output_pos++] = (uint8_t)ch; pos++; continue; }
                if (ch == '"') { quote = !quote; out[output_pos++] = '"'; pos++; continue; }
                if (quote || (data && ch != ':')) { out[output_pos++] = (uint8_t)ch; pos++; continue; }
                if (ch == '?') { out[output_pos++] = 0x86; pos++; continue; }
                if (ch == '\'') { out[output_pos++] = ':'; out[output_pos++] = 0xDD; rem = true; pos++; continue; }
                int hit = -1;
                size_t hit_length = 0;
                if (ch != ' ') {
                    for (int i = 0; i < token_count; i++) {
                        size_t n = strlen(sd_tokens[i]);
                        if (n && pos + n <= end && !strncasecmp(text + pos, sd_tokens[i], n)) {
                            hit = i;
                            hit_length = n;
                            break;
                        }
                    }
                }
                if (hit >= 0) {
                    uint8_t code = (uint8_t)(0x80 + hit);
                    if (code == 0xC9) out[output_pos++] = ':';
                    out[output_pos++] = code;
                    pos += hit_length;
                    if (code == 0x83) rem = true;
                    if (code == 0x85) data = true;
                } else {
                    out[output_pos++] = (uint8_t)toupper((unsigned char)ch);
                    pos++;
                }
            }
            out[output_pos++] = 0;
            uint16_t next = (uint16_t)(BASIC_START + output_pos);
            out[start] = (uint8_t)(next >> 8);
            out[start + 1] = (uint8_t)next;
        }
        input_pos = end;
        while (input_pos < length && (text[input_pos] == '\n' || text[input_pos] == '\r')) input_pos++;
    }
    if (output_pos + 2 > capacity) return 0;
    out[output_pos++] = 0;
    out[output_pos++] = 0;
    return output_pos;
}

static size_t sd_detokenize(const uint8_t *image, size_t length, char *out, size_t capacity)
{
    int token_count = sd_load_tokens();
    size_t input_pos = 0, output_pos = 0;
    while (input_pos + 4 <= length && (image[input_pos] | image[input_pos + 1]) &&
           output_pos + 300 < capacity) {
        unsigned line = (unsigned)(image[input_pos + 2] << 8 | image[input_pos + 3]);
        input_pos += 4;
        output_pos += (size_t)snprintf(out + output_pos, capacity - output_pos, "%u ", line);
        bool quote = false, rem = false, data = false;
        while (input_pos < length && image[input_pos] && output_pos + 16 < capacity) {
            uint8_t byte = image[input_pos++];
            if (rem || quote || (data && byte != ':')) {
                if (byte == '"' && !rem) quote = !quote;
                out[output_pos++] = (char)byte;
                continue;
            }
            if (data) data = false;
            if (byte == '"') { quote = true; out[output_pos++] = '"'; continue; }
            if (byte == ':' && input_pos < length && (image[input_pos] == 0xC9 || image[input_pos] == 0xDD)) continue;
            if (byte >= 0x80 && byte - 0x80 < token_count) {
                const char *token = sd_tokens[byte - 0x80];
                size_t token_length = strlen(token);
                if (output_pos + token_length + 2 >= capacity) return 0;
                memcpy(out + output_pos, token, token_length);
                output_pos += token_length;
                if (byte == 0x83 || byte == 0xDD) rem = true;
                if (byte == 0x85) data = true;
            } else {
                out[output_pos++] = (char)byte;
            }
        }
        input_pos++;
        out[output_pos++] = '\n';
    }
    return output_pos;
}

static bool sd_read_file(const char *path, uint8_t *data, size_t capacity, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fseek(file, 0, SEEK_END) == 0;
    long file_size = ok ? ftell(file) : -1;
    if (file_size < 0 || (size_t)file_size > capacity || fseek(file, 0, SEEK_SET) != 0) ok = false;
    size_t count = ok ? fread(data, 1, (size_t)file_size, file) : 0;
    ok = ok && !ferror(file) && count == (size_t)file_size;
    if (fclose(file) != 0) ok = false;
    if (!ok) return false;
    *length = count;
    return true;
}

static bool sd_c10_extract(const uint8_t *source, size_t source_len, uint8_t wanted_type,
                           uint8_t *payload, size_t payload_cap, size_t *payload_len,
                           uint8_t *ascii, uint16_t *load, uint16_t *exec)
{
    bool header = false;
    *payload_len = 0;
    *ascii = 0;
    *load = *exec = 0;
    for (size_t i = 0; i + 4 <= source_len;) {
        if (source[i] != 0x55 || source[i + 1] != 0x3C) { i++; continue; }
        uint8_t type = source[i + 2], count = source[i + 3];
        if (i + 5 + count > source_len) break;
        const uint8_t *data = source + i + 4;
        if (type == 0 && count >= 15 && !header) {
            header = true;
            *ascii = data[9];
            *exec = (uint16_t)(data[11] << 8 | data[12]);
            *load = (uint16_t)(data[13] << 8 | data[14]);
            if (data[8] != wanted_type) return false;
        } else if (type == 1 && header) {
            if ((size_t)count > payload_cap - *payload_len) return false;
            memcpy(payload + *payload_len, data, count);
            *payload_len += count;
        } else if (type == 0xFF && header) {
            return true;
        }
        i += 5u + count;
    }
    return header && *payload_len > 0;
}

static bool sd_write_c10_block(FILE *file, uint8_t type, const uint8_t *data, size_t length)
{
    uint8_t header[4] = {0x55, 0x3C, type, (uint8_t)length};
    uint8_t sum = (uint8_t)(type + length);
    if (fwrite(header, 1, sizeof(header), file) != sizeof(header)) return false;
    if (length && fwrite(data, 1, length, file) != length) return false;
    for (size_t i = 0; i < length; i++) sum = (uint8_t)(sum + data[i]);
    return fputc(sum, file) != EOF && fputc(0x55, file) != EOF;
}

static int sd_load_payload(const char *name, uint8_t mode, size_t *length)
{
    static const char *const basic_ext[] = {".BAS", ".C10", NULL};
    static const char *const binary_ext[] = {".BIN", ".C10", NULL};
    static const char *const array_ext[] = {".ARY", ".C10", NULL};
    static const char *const screen_ext[] = {".SCR", NULL};
    const char *const *extensions = mode == 0 ? basic_ext : mode == 2 ? binary_ext :
                                   mode == 4 ? array_ext : screen_ext;
    static char path[SD_PATH_SIZE * 2];
    if (!sd_find_file(name, extensions, path, sizeof(path))) return SD_E_NE;
    if (!sd_read_file(path, sd_file_data, sizeof(sd_file_data), length)) return SD_E_FD;

    const char *extension = sd_extension(path);
    if (!strcasecmp(extension, ".WAV")) return SD_E_FD;
    if (!strcasecmp(extension, ".C10") || !strcasecmp(extension, ".CAS") ||
        !strcasecmp(extension, ".K7")) {
        uint8_t ascii;
        uint16_t load, exec;
        size_t payload_len;
        uint8_t type = mode == 0 ? 0 : mode == 2 ? 2 : 4;
        if (!sd_c10_extract(sd_file_data, *length, type, sd_work, sizeof(sd_work),
                            &payload_len, &ascii, &load, &exec)) return SD_E_FD;
        if (mode == 0 && ascii) {
            payload_len = sd_tokenize((const char *)sd_work, payload_len, sd_file_data, sizeof(sd_file_data));
            if (payload_len < 2) return SD_E_FD;
        } else if (mode == 2) {
            if (payload_len + 10 > sizeof(sd_file_data)) return SD_E_FD;
            sd_file_data[0] = 0;
            sd_file_data[1] = (uint8_t)(payload_len >> 8);
            sd_file_data[2] = (uint8_t)payload_len;
            sd_file_data[3] = (uint8_t)(load >> 8);
            sd_file_data[4] = (uint8_t)load;
            memmove(sd_file_data + 5, sd_work, payload_len);
            sd_file_data[5 + payload_len] = 0xFF;
            sd_file_data[6 + payload_len] = 0;
            sd_file_data[7 + payload_len] = 0;
            sd_file_data[8 + payload_len] = (uint8_t)(exec >> 8);
            sd_file_data[9 + payload_len] = (uint8_t)exec;
            payload_len += 10;
        } else {
            memcpy(sd_file_data, sd_work, payload_len);
        }
        *length = payload_len;
    } else if (mode == 0 && !strcasecmp(extension, ".BAS")) {
        size_t tokenized = sd_tokenize((const char *)sd_file_data, *length,
                                       sd_work, sizeof(sd_work));
        if (tokenized < 2) return SD_E_FD;
        memcpy(sd_file_data, sd_work, tokenized);
        *length = tokenized;
    }
    return 0;
}

static int sd_save_payload(const char *name, uint8_t mode, uint16_t load, uint16_t exec,
                           const uint8_t *data, size_t length)
{
    const char *default_extension = mode == 0 ? ".BAS" : mode == 2 ? ".BIN" :
                                   mode == 4 ? ".ARY" : ".SCR";
    static char path[SD_PATH_SIZE * 2];
    if (!sd_create_path(name, default_extension, path, sizeof(path))) return SD_E_NE;
    const char *extension = sd_extension(path);
    if (!strcasecmp(extension, ".WAV")) return SD_E_WP;

    FILE *file = fopen(path, "wb");
    if (!file) return SD_E_WP;
    bool ok = true;
    if (!strcasecmp(extension, ".C10") || !strcasecmp(extension, ".CAS") ||
        !strcasecmp(extension, ".K7")) {
        uint8_t header[15];
        uint8_t type = mode == 0 ? 0 : mode == 2 ? 2 : 4;
        memset(header, ' ', 8);
        const char *base = strrchr(name, '/');
        base = base ? base + 1 : name;
        for (size_t i = 0; i < 8 && base[i] && base[i] != '.'; i++)
            header[i] = (uint8_t)toupper((unsigned char)base[i]);
        header[8] = type;
        header[9] = 0;
        header[10] = 0;
        header[11] = (uint8_t)(exec >> 8);
        header[12] = (uint8_t)exec;
        header[13] = (uint8_t)(load >> 8);
        header[14] = (uint8_t)load;
        for (int i = 0; i < 128 && ok; i++) ok = fputc(0x55, file) != EOF;
        if (ok) ok = sd_write_c10_block(file, 0, header, sizeof(header));
        for (int i = 0; i < 128 && ok; i++) ok = fputc(0x55, file) != EOF;
        for (size_t offset = 0; offset < length && ok; offset += 255) {
            size_t block_len = length - offset > 255 ? 255 : length - offset;
            ok = sd_write_c10_block(file, 1, data + offset, block_len);
        }
        if (ok) ok = sd_write_c10_block(file, 0xFF, NULL, 0);
    } else if (mode == 0 && !strcasecmp(extension, ".BAS")) {
        size_t text_len = sd_detokenize(data, length, (char *)sd_work, sizeof(sd_work));
        ok = text_len && fwrite(sd_work, 1, text_len, file) == text_len;
    } else if (mode == 2) {
        uint8_t header[5] = {0, (uint8_t)(length >> 8), (uint8_t)length,
                             (uint8_t)(load >> 8), (uint8_t)load};
        uint8_t end[5] = {0xFF, 0, 0, (uint8_t)(exec >> 8), (uint8_t)exec};
        ok = length <= 0xFFFF && fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
             fwrite(data, 1, length, file) == length && fwrite(end, 1, sizeof(end), file) == sizeof(end);
    } else {
        ok = fwrite(data, 1, length, file) == length;
    }
    if (fclose(file) != 0) ok = false;
    return ok ? 0 : SD_E_WP;
}

static bool sd_wild_match(const char *pattern, const char *name)
{
    const char *star = NULL;
    const char *retry = NULL;
    while (*name) {
        if (*pattern == '?' ||
            toupper((unsigned char)*pattern) == toupper((unsigned char)*name)) {
            pattern++;
            name++;
        } else if (*pattern == '*') {
            star = pattern++;
            retry = name;
        } else if (star) {
            pattern = star + 1;
            name = ++retry;
        } else {
            return false;
        }
    }
    while (*pattern == '*') pattern++;
    return !*pattern;
}

static void sd_cmd_dir(void)
{
    static char dir_name[SD_NAME_SIZE], filter[SD_NAME_SIZE];
    const char *slash = strrchr(sd_name, '/');
    if (slash) {
        size_t n = (size_t)(slash - sd_name);
        if (n >= sizeof(dir_name)) n = sizeof(dir_name) - 1;
        memcpy(dir_name, sd_name, n);
        dir_name[n] = '\0';
        snprintf(filter, sizeof(filter), "%s", slash[1] ? slash + 1 : "*");
        if (!dir_name[0]) snprintf(dir_name, sizeof(dir_name), "/");
    } else {
        snprintf(dir_name, sizeof(dir_name), ".");
        snprintf(filter, sizeof(filter), "%s", sd_name[0] ? sd_name : "*");
    }

    static char virtual_dir[SD_PATH_SIZE], host_dir[SD_PATH_SIZE * 2];
    sd_resolve(dir_name, virtual_dir, sizeof(virtual_dir), host_dir, sizeof(host_dir));
    if (!strchr(filter, '*') && !strchr(filter, '?')) {
        static char candidate[SD_PATH_SIZE * 2], virtual_candidate[SD_PATH_SIZE], host_candidate[SD_PATH_SIZE * 2];
        snprintf(candidate, sizeof(candidate), "%s/%s", strcmp(virtual_dir, "/") ? virtual_dir : "", filter);
        sd_resolve(candidate, virtual_candidate, sizeof(virtual_candidate),
                   host_candidate, sizeof(host_candidate));
        if (sd_is_dir(host_candidate)) {
            snprintf(host_dir, sizeof(host_dir), "%s", host_candidate);
            snprintf(filter, sizeof(filter), "*");
        }
    }

    DIR *dir = opendir(host_dir);
    if (!dir) { sd_fail(SD_E_NE); return; }
    static char last[SD_NAME_SIZE];
    last[0] = '\0';
    for (;;) {
        struct dirent *entry;
        static char next_name[SD_NAME_SIZE];
        next_name[0] = '\0';
        bool next_is_dir = false;
        uint32_t next_size = 0;
        rewinddir(dir);
        while ((entry = readdir(dir)) != NULL) {
            if (entry->d_name[0] == '.' || strlen(entry->d_name) > 38 ||
                !sd_wild_match(filter, entry->d_name) ||
                (last[0] && strcasecmp(entry->d_name, last) <= 0)) continue;
            static char full[SD_PATH_SIZE * 4];
            snprintf(full, sizeof(full), "%s/%s", host_dir, entry->d_name);
            struct stat st;
            if (stat(full, &st) != 0) continue;
            if (!next_name[0] || strcasecmp(entry->d_name, next_name) < 0) {
                snprintf(next_name, sizeof(next_name), "%s", entry->d_name);
                next_is_dir = S_ISDIR(st.st_mode);
                next_size = next_is_dir ? 0 : (uint32_t)st.st_size;
            }
        }
        if (!next_name[0]) break;
        uint8_t record[5] = {
            next_is_dir ? 0x10 : 0x20,
            (uint8_t)(next_size >> 24), (uint8_t)(next_size >> 16),
            (uint8_t)(next_size >> 8), (uint8_t)next_size
        };
        if (!sd_out_bytes(record, sizeof(record))) break;
        for (size_t i = 0; next_name[i]; i++)
            next_name[i] = (char)toupper((unsigned char)next_name[i]);
        if (!sd_out_bytes(next_name, strlen(next_name) + 1)) break;
        snprintf(last, sizeof(last), "%s", next_name);
    }
    closedir(dir);
}

static void sd_cmd_create(void)
{
    static char path[SD_PATH_SIZE * 2];
    if (!sd_create_path(sd_name, ".DAT", path, sizeof(path))) { sd_fail(SD_E_NE); return; }
    if (sd_exists(path)) { sd_fail(SD_E_AE); return; }
    FILE *file = fopen(path, "wb");
    if (!file) { sd_fail(SD_E_WP); return; }
    if (fclose(file) != 0) sd_fail(SD_E_WP);
}

static void sd_cmd_open(void)
{
    int index = sd_trailer & 0x0F;
    if (index >= SD_HANDLE_COUNT) { sd_fail(SD_E_FC); return; }
    if (sd_handles[index].open) { sd_fail(SD_E_AO); return; }
    if (sd_open_file_count >= SD_MAX_OPEN_FILES) { sd_fail(SD_E_FC); return; }
    static const char *const extensions[] = {".DAT", NULL};
    static char path[SD_PATH_SIZE * 2];
    if (!sd_find_file(sd_name, extensions, path, sizeof(path))) { sd_fail(SD_E_NE); return; }
    FILE *file = fopen(path, "r+b");
    bool writable = file != NULL;
    if (!file) file = fopen(path, "rb");
    if (!file) { sd_fail(SD_E_WP); return; }
    memset(&sd_handles[index], 0, sizeof(sd_handles[index]));
    sd_handles[index].stream = file;
    sd_handles[index].truncate_pending = true;
    sd_handles[index].open = true;
    sd_handles[index].writable = writable;
    sd_handles[index].write_buffer_slot = -1;
    snprintf(sd_handles[index].path, sizeof(sd_handles[index].path), "%s", path);
    sd_open_file_count++;
}

static void sd_close_file(int index, bool truncate)
{
    sd_handle *handle = &sd_handles[index];
    if (!handle->open) return;
    if (handle->write_pending && !sd_flush_write_buffer(handle)) return;
    if (truncate) {
        if (!sd_open_handle_stream(handle)) return;
        if (handle->truncate_pending) {
            fclose(handle->stream);
            handle->stream = fopen(handle->path, "wb+");
            handle->truncate_pending = false;
            if (!handle->stream) { sd_fail(SD_E_WP); handle->path[0] = '\0'; return; }
        }
        fflush(handle->stream);
        long position = ftell(handle->stream);
        if (position >= 0 && ftruncate(fileno(handle->stream), position) != 0) sd_fail(SD_E_WP);
    }
    if (handle->stream && fclose(handle->stream) != 0) sd_fail(SD_E_WP);
    memset(handle, 0, sizeof(*handle));
    handle->write_buffer_slot = -1;
    sd_open_file_count--;
}

static void sd_cmd_handle(void)
{
    int index = sd_file & 0x0F;
    if (index >= SD_HANDLE_COUNT) { sd_fail(SD_E_FC); return; }
    sd_handle *handle = &sd_handles[index];
    if (sd_letter != 'W' && !sd_flush_handle_writes(handle)) return;
    switch (sd_letter) {
        case 'D': sd_close_file(index, false); return;
        case 'E': sd_close_file(index, true); return;
        case 'F':
            if (handle->open && sd_open_handle_stream(handle) &&
                fflush(handle->stream) != 0) sd_fail(SD_E_WP);
            return;
        default: break;
    }
    if (!handle->open) { sd_fail(SD_E_NO); return; }

    switch (sd_letter) {
        case 'R':
        case 'T': {
            if (!sd_open_handle_stream(handle)) return;
            size_t wanted = sd_arg & 0xFFFF;
            if (wanted > sizeof(sd_output) - sd_output_len) { sd_fail(SD_E_FC); return; }
            size_t read_count = fread(sd_output + sd_output_len, 1, wanted, handle->stream);
            sd_output_len += read_count;
            long position = ftell(handle->stream);
            if (position >= 0) handle->position = position;
            if (ferror(handle->stream)) sd_fail(SD_E_IO);
            else if (read_count < wanted) sd_fail(SD_E_IE);
            return;
        }
        case 'W':
            sd_queue_write(index, sd_input, sd_input_len);
            return;
        case 'P': {
            if (!sd_open_handle_stream(handle)) return;
            handle->truncate_pending = false;
            if (fseek(handle->stream, 0, SEEK_END) != 0) { sd_fail(SD_E_IE); return; }
            long end = ftell(handle->stream);
            if (end < 0) { sd_fail(SD_E_IE); return; }
            if (sd_arg == 0xFFFFFFFFu || sd_arg > (uint32_t)end) {
                if (fseek(handle->stream, end, SEEK_SET) != 0) sd_fail(SD_E_IE);
                else sd_fail(SD_E_IE);
            } else if (fseek(handle->stream, (long)sd_arg, SEEK_SET) != 0) {
                sd_fail(SD_E_IE);
            }
            long position = ftell(handle->stream);
            if (position >= 0) handle->position = position;
            return;
        }
        case 'Z':
            if (!sd_open_handle_stream(handle)) return;
            if (fflush(handle->stream) != 0 ||
                ftruncate(fileno(handle->stream), (off_t)sd_arg) != 0)
                sd_fail(SD_E_WP);
            return;
        default:
            sd_fail(SD_E_FC);
    }
}

static void sd_cmd_path(void)
{
    if (!sd_flush_write_buffers()) return;
    sd_name[sd_name_len] = '\0';
    sd_name2[sd_name2_len] = '\0';
    switch (sd_letter) {
        case 'L': {
            size_t length = 0;
            int error = sd_load_payload(sd_name, sd_trailer, &length);
            if (error) { sd_fail(error); return; }
            if (sd_trailer != 2 && !sd_out_word((uint16_t)length)) return;
            sd_out_bytes(sd_file_data, length);
            if (sd_trailer == 0) {
                static char virtual_path[SD_PATH_SIZE];
                sd_virtual_path(sd_name, virtual_path, sizeof(virtual_path));
                char *slash = strrchr(virtual_path, '/');
                if (slash) {
                    if (slash == virtual_path) slash[1] = '\0';
                    else *slash = '\0';
                    snprintf(sd_progdir, sizeof(sd_progdir), "%s", virtual_path);
                }
            }
            return;
        }
        case 'S': {
            uint16_t load = (uint16_t)(sd_header[0] << 8 | sd_header[1]);
            uint16_t exec = (uint16_t)(sd_header[4] << 8 | sd_header[5]);
            int error = sd_save_payload(sd_name, sd_trailer, load, exec, sd_input, sd_input_len);
            if (error) sd_fail(error);
            sd_write = 40;
            return;
        }
        case 'D':
            sd_cmd_dir();
            return;
        case 'C': {
            static char virtual_path[SD_PATH_SIZE], host_path[SD_PATH_SIZE * 2];
            sd_resolve(sd_name, virtual_path, sizeof(virtual_path), host_path, sizeof(host_path));
            if (!sd_is_dir(host_path)) { sd_fail(SD_E_NE); return; }
            snprintf(sd_cwd, sizeof(sd_cwd), "%s", strcmp(virtual_path, "/") ? virtual_path : "");
            snprintf(sd_progdir, sizeof(sd_progdir), "%s", sd_cwd);
            return;
        }
        case 'X': {
            static char virtual_path[SD_PATH_SIZE], host_path[SD_PATH_SIZE * 2];
            sd_resolve(sd_name, virtual_path, sizeof(virtual_path), host_path, sizeof(host_path));
            if (!sd_exists(host_path)) sd_fail(SD_E_NE);
            else if (sd_is_dir(host_path)) {
                if (rmdir(host_path) != 0) sd_fail(errno == ENOTEMPTY || errno == EEXIST ? SD_E_AO : SD_E_WP);
            } else if (unlink(host_path) != 0) sd_fail(SD_E_WP);
            return;
        }
        case 'R': {
            static char old_virtual[SD_PATH_SIZE], old_path[SD_PATH_SIZE * 2];
            sd_resolve(sd_name, old_virtual, sizeof(old_virtual), old_path, sizeof(old_path));
            if (!sd_exists(old_path)) { sd_fail(SD_E_NE); return; }
            static char target[SD_PATH_SIZE];
            if (sd_name2[0] == '/' || sd_name2[0] == '$') {
                snprintf(target, sizeof(target), "%s", sd_name2);
            } else {
                char *slash = strrchr(old_virtual, '/');
                size_t dir_len = slash ? (size_t)(slash - old_virtual) : 0;
                if (dir_len >= sizeof(target)) { sd_fail(SD_E_FN); return; }
                memcpy(target, old_virtual, dir_len);
                target[dir_len] = '\0';
                size_t used = dir_len;
                if (sd_name2[0] == '/' || used == 0) target[used++] = '/';
                int n = snprintf(target + used, sizeof(target) - used, "%s", sd_name2);
                if (n < 0 || (size_t)n >= sizeof(target) - used) { sd_fail(SD_E_FN); return; }
            }
            size_t target_len = strlen(target);
            if (target_len && target[target_len - 1] == '/') {
                const char *base = strrchr(old_virtual, '/');
                int n = snprintf(target + target_len, sizeof(target) - target_len, "%s",
                                 base ? base + 1 : old_virtual);
                if (n < 0 || (size_t)n >= sizeof(target) - target_len) { sd_fail(SD_E_FN); return; }
            }
            static char new_virtual[SD_PATH_SIZE], new_path[SD_PATH_SIZE * 2];
            sd_resolve(target, new_virtual, sizeof(new_virtual), new_path, sizeof(new_path));
            if (sd_exists(new_path) && strcasecmp(new_path, old_path)) sd_fail(SD_E_AE);
            else if (rename(old_path, new_path) != 0) sd_fail(SD_E_NE);
            return;
        }
        case 'K': {
            static char path[SD_PATH_SIZE * 2];
            if (!sd_create_path(sd_name, NULL, path, sizeof(path))) { sd_fail(SD_E_NE); return; }
            if (sd_exists(path)) sd_fail(SD_E_AE);
            else if (mkdir(path, 0777) != 0) sd_fail(SD_E_WP);
            return;
        }
        case 'N':
        case 'n':
            sd_cmd_create();
            return;
        case 'O':
        case 'o':
            sd_cmd_open();
            return;
        default:
            sd_fail(SD_E_FC);
    }
}

static void sd_data_ready(void)
{
    sd_state = SD_IDLE;
    if (sd_prefix == 0x24) sd_cmd_path();
    else sd_cmd_handle();
}

uint8_t mcx32_sd_status(void)
{
    if (sd_output_pos < sd_output_len) return 0x01;
    if (sd_error) return 0x84;
    if (sd_state != SD_IDLE) return 0x02;
    return 0x04;
}

uint8_t mcx32_sd_data_read(void)
{
    if (sd_output_pos < sd_output_len) {
        uint8_t value = sd_output[sd_output_pos++];
        if (sd_output_pos == sd_output_len) sd_out_clear();
        return value;
    }
    return (uint8_t)sd_error;
}

uint8_t mcx32_sd_process(void)
{
    if (!sd_write || --sd_write) return 0;
    if (!sd_flush_write_buffers()) sd_write = 40;
    return 1;
}

void mcx32_sd_control_write(uint8_t data)
{
    if (data & 0x80) {
        sd_out_clear();
        sd_error = 0;
        sd_state = SD_IDLE;
        sd_input_len = sd_input_need = 0;
    }
}

void mcx32_sd_data_write(uint8_t data)
{
    switch (sd_state) {
        case SD_IDLE:
            sd_out_clear();
            sd_error = 0;
            sd_name_len = sd_name2_len = sd_input_len = sd_input_need = 0;
            if (data == 0x24) { sd_prefix = data; sd_state = SD_PATH_LETTER; }
            else if (data == 0x25) { sd_prefix = data; sd_state = SD_HANDLE_LETTER; }
            break;
        case SD_PATH_LETTER:
            sd_letter = data;
            sd_state = SD_PATH_NAME;
            break;
        case SD_PATH_NAME:
            if (data >= 0x20) {
                if (sd_name_len < SD_NAME_SIZE - 1) sd_name[sd_name_len++] = (char)data;
                else { sd_state = SD_IDLE; sd_fail(SD_E_FN); }
                break;
            }
            sd_trailer = data;
            if (sd_letter == 'R') { sd_state = SD_PATH_NAME2; break; }
            if (sd_letter == 'S') { sd_header_len = 0; sd_state = SD_SAVE_HEADER; break; }
            sd_state = SD_IDLE;
            sd_cmd_path();
            break;
        case SD_PATH_NAME2:
            if (data >= 0x20) {
                if (sd_name2_len < SD_NAME_SIZE - 1) sd_name2[sd_name2_len++] = (char)data;
                else { sd_state = SD_IDLE; sd_fail(SD_E_FN); }
                break;
            }
            sd_state = SD_IDLE;
            sd_cmd_path();
            break;
        case SD_SAVE_HEADER:
            sd_header[sd_header_len++] = data;
            if (sd_header_len == sizeof(sd_header)) {
                sd_input_need = (size_t)(sd_header[2] << 8 | sd_header[3]);
                if (sd_input_need > sizeof(sd_input)) { sd_state = SD_IDLE; sd_fail(SD_E_FS); break; }
                if (!sd_input_need) sd_data_ready();
                else sd_state = SD_INPUT_DATA;
            }
            break;
        case SD_INPUT_DATA:
            sd_input[sd_input_len++] = data;
            if (sd_input_len == sd_input_need) sd_data_ready();
            break;
        case SD_HANDLE_LETTER:
            sd_letter = data;
            sd_state = SD_HANDLE_FILE;
            break;
        case SD_HANDLE_FILE:
            sd_file = data;
            if (strchr("RWTPZ", sd_letter)) {
                sd_arg = 0;
                sd_arg_len = 0;
                sd_state = SD_HANDLE_ARG;
            } else {
                sd_state = SD_IDLE;
                sd_cmd_handle();
            }
            break;
        case SD_HANDLE_ARG:
            sd_arg = (sd_arg << 8) | data;
            if (++sd_arg_len == 4) {
                if (sd_letter == 'W') {
                    sd_input_need = sd_arg & 0xFFFF;
                    if (sd_input_need > sizeof(sd_input)) {
                        sd_state = SD_IDLE;
                        sd_fail(SD_E_FS);
                        break;
                    }
                    sd_input_len = 0;
                    if (sd_input_need) { sd_state = SD_INPUT_DATA; break; }
                }
                sd_state = SD_IDLE;
                sd_cmd_handle();
            }
            break;
    }
}

void mcx32_sd_reset(void)
{
    bool flushed = sd_flush_write_buffers();
    for (int i = 0; i < SD_HANDLE_COUNT; i++) {
        if (sd_handles[i].write_pending) continue;
        if (sd_handles[i].stream) fclose(sd_handles[i].stream);
        memset(&sd_handles[i], 0, sizeof(sd_handles[i]));
        sd_handles[i].write_buffer_slot = -1;
    }
    sd_open_file_count = 0;
    for (int i = 0; i < SD_HANDLE_COUNT; i++)
        if (sd_handles[i].open) sd_open_file_count++;
    sd_out_clear();
    sd_state = SD_IDLE;
    if (flushed) sd_error = 0;
    sd_write = flushed ? 0 : 40;
    sd_input_len = sd_input_need = 0;
    sd_cwd[0] = '\0';
    sd_progdir[0] = '\0';
    if (myConfig.machine != MACHINE_MCX32SD) {
        sd_root[0] = '\0';
        return;
    }
    if (initial_path[0]) snprintf(sd_root, sizeof(sd_root), "%s", initial_path);
    else if (!getcwd(sd_root, sizeof(sd_root))) snprintf(sd_root, sizeof(sd_root), ".");
}
