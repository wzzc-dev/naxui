#include "clipboard.h"

#include "clipboard_backend.h"
#include "clipboard_codec.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
typedef SRWLOCK nu_clipboard_lock_t;
#define NU_CLIPBOARD_LOCK_INIT SRWLOCK_INIT
static void clipboard_lock(nu_clipboard_lock_t *lock) {
    AcquireSRWLockExclusive(lock);
}
static void clipboard_unlock(nu_clipboard_lock_t *lock) {
    ReleaseSRWLockExclusive(lock);
}
#else
#include <pthread.h>
typedef pthread_mutex_t nu_clipboard_lock_t;
#define NU_CLIPBOARD_LOCK_INIT PTHREAD_MUTEX_INITIALIZER
static void clipboard_lock(nu_clipboard_lock_t *lock) {
    pthread_mutex_lock(lock);
}
static void clipboard_unlock(nu_clipboard_lock_t *lock) {
    pthread_mutex_unlock(lock);
}
#endif

typedef struct {
    int open;
    char *text;
    int text_len;
    char *html;
    int html_len;
} clipboard_write_t;

typedef struct {
    int open;
    int formats;
    char *text;
    int text_len;
    char *html;
    int html_len;
} clipboard_read_t;

static nu_clipboard_lock_t g_lock = NU_CLIPBOARD_LOCK_INIT;
static clipboard_write_t g_write;
static clipboard_read_t g_read;

static void write_clear_locked(void) {
    free(g_write.text);
    free(g_write.html);
    g_write.text = NULL;
    g_write.html = NULL;
    g_write.text_len = 0;
    g_write.html_len = 0;
    g_write.open = 0;
}

static void read_clear_locked(void) {
    free(g_read.text);
    free(g_read.html);
    g_read.text = NULL;
    g_read.html = NULL;
    g_read.text_len = 0;
    g_read.html_len = 0;
    g_read.formats = 0;
    g_read.open = 0;
}

static int valid_value(const char *value, int max, int *len, int allow_empty) {
    int status;
    if (!value || !len) return NU_CLIPBOARD_ERR_INVALID;
    status = nu_clipboard_codec_bounded_len(value, max, len);
    if (status != NU_CLIPBOARD_OK) {
        return status == NU_CLIPBOARD_ERR_TOO_LARGE
                   ? NU_CLIPBOARD_ERR_TOO_LARGE
                   : NU_CLIPBOARD_ERR_INVALID;
    }
    if (*len == 0 && !allow_empty) return NU_CLIPBOARD_ERR_INVALID;
    if (!nu_clipboard_codec_utf8_valid(value, *len)) {
        return NU_CLIPBOARD_ERR_INVALID;
    }
    return NU_CLIPBOARD_OK;
}

static int copy_value(const char *value, int len, char **out) {
    char *copy;
    if (!out) return NU_CLIPBOARD_ERR_INVALID;
    copy = (char *) malloc((size_t) len + 1U);
    if (!copy) return NU_CLIPBOARD_ERR_NOMEM;
    memcpy(copy, value, (size_t) len);
    copy[len] = 0;
    *out = copy;
    return NU_CLIPBOARD_OK;
}

int nu_clipboard_version(void) {
    return NU_CLIPBOARD_ABI_VERSION;
}

int nu_clipboard_begin(void) {
    int status = NU_CLIPBOARD_OK;
    clipboard_lock(&g_lock);
    if (g_write.open) {
        status = NU_CLIPBOARD_ERR_STATE;
    } else {
        write_clear_locked();
        g_write.open = 1;
    }
    clipboard_unlock(&g_lock);
    return status;
}

int nu_clipboard_add_text(const char *utf8) {
    int len = 0;
    int status;
    char *copy = NULL;
    if (!utf8) return NU_CLIPBOARD_ERR_INVALID;
    status = valid_value(utf8, NU_CLIPBOARD_TEXT_MAX, &len, 0);
    if (status != NU_CLIPBOARD_OK) return status;
    clipboard_lock(&g_lock);
    if (!g_write.open) {
        status = NU_CLIPBOARD_ERR_STATE;
    } else if (g_write.text) {
        status = NU_CLIPBOARD_ERR_STATE;
    } else {
        status = copy_value(utf8, len, &copy);
        if (status == NU_CLIPBOARD_OK) {
            g_write.text = copy;
            g_write.text_len = len;
        }
    }
    clipboard_unlock(&g_lock);
    return status;
}

int nu_clipboard_add_html(const char *html) {
    int len = 0;
    int status;
    char *copy = NULL;
    if (!html) return NU_CLIPBOARD_ERR_INVALID;
    status = valid_value(html, NU_CLIPBOARD_HTML_MAX, &len, 0);
    if (status != NU_CLIPBOARD_OK) return status;
    clipboard_lock(&g_lock);
    if (!g_write.open) {
        status = NU_CLIPBOARD_ERR_STATE;
    } else if (g_write.html) {
        status = NU_CLIPBOARD_ERR_STATE;
    } else {
        status = copy_value(html, len, &copy);
        if (status == NU_CLIPBOARD_OK) {
            g_write.html = copy;
            g_write.html_len = len;
        }
    }
    clipboard_unlock(&g_lock);
    return status;
}

static int derived_text(const char *html, int html_len, char **out, int *out_len) {
    int required = 0;
    int status;
    char *text;
    status = nu_clipboard_codec_html_to_text(html, html_len, NULL, 0, &required);
    if (status != NU_CLIPBOARD_OK) return status;
    text = (char *) malloc((size_t) required + 1U);
    if (!text) return NU_CLIPBOARD_ERR_NOMEM;
    status = nu_clipboard_codec_html_to_text(html, html_len, text,
                                             required + 1, out_len);
    if (status != NU_CLIPBOARD_OK) {
        free(text);
        return status;
    }
    *out = text;
    return NU_CLIPBOARD_OK;
}

int nu_clipboard_commit(void) {
    int status = NU_CLIPBOARD_OK;
    char *fallback = NULL;
    int fallback_len = 0;
    clipboard_lock(&g_lock);
    if (!g_write.open) {
        status = NU_CLIPBOARD_ERR_STATE;
    } else if (!g_write.text && !g_write.html) {
        status = NU_CLIPBOARD_ERR_EMPTY;
    } else {
        if (!g_write.text && g_write.html) {
            status = derived_text(g_write.html, g_write.html_len,
                                  &fallback, &fallback_len);
        } else if (g_write.text && g_write.html &&
                   !nu_clipboard_codec_text_equivalent(g_write.html,
                                                       g_write.html_len,
                                                       g_write.text,
                                                       g_write.text_len)) {
            status = NU_CLIPBOARD_ERR_INVALID;
        }
        if (status == NU_CLIPBOARD_OK) {
            const char *text = g_write.text ? g_write.text : fallback;
            int text_len = g_write.text ? g_write.text_len : fallback_len;
            const char *html = g_write.html;
            int html_len = g_write.html ? g_write.html_len : 0;
            if (text_len == 0) text = NULL;
            status = nu_clipboard_backend_publish(text, text ? text_len : 0,
                                                  html, html ? html_len : 0);
            if (status > 0) status = NU_CLIPBOARD_ERR_OS;
            if (status == NU_CLIPBOARD_OK) write_clear_locked();
        }
    }
    free(fallback);
    clipboard_unlock(&g_lock);
    return status;
}

void nu_clipboard_abort(void) {
    clipboard_lock(&g_lock);
    write_clear_locked();
    clipboard_unlock(&g_lock);
}

int nu_clipboard_formats(void) {
    char *text = NULL;
    char *html = NULL;
    int text_len = 0;
    int html_len = 0;
    int formats = 0;
    int status;
    clipboard_lock(&g_lock);
    read_clear_locked();
    text = (char *) malloc((size_t) NU_CLIPBOARD_TEXT_MAX + 1U);
    html = (char *) malloc((size_t) NU_CLIPBOARD_HTML_MAX + 1U);
    if (!text || !html) {
        free(text);
        free(html);
        clipboard_unlock(&g_lock);
        return NU_CLIPBOARD_ERR_NOMEM;
    }
    text[0] = 0;
    html[0] = 0;
    status = nu_clipboard_backend_read(text, NU_CLIPBOARD_TEXT_MAX + 1,
                                       &text_len, html,
                                       NU_CLIPBOARD_HTML_MAX + 1, &html_len);
    if (status > 0) status = NU_CLIPBOARD_ERR_OS;
    if (status != NU_CLIPBOARD_OK) {
        free(text);
        free(html);
        clipboard_unlock(&g_lock);
        return status;
    }
    if (text_len < 0 || text_len > NU_CLIPBOARD_TEXT_MAX ||
        html_len < 0 || html_len > NU_CLIPBOARD_HTML_MAX) {
        free(text);
        free(html);
        clipboard_unlock(&g_lock);
        return NU_CLIPBOARD_ERR_BUFFER;
    }
    text[text_len] = 0;
    html[html_len] = 0;
    if (text_len > 0 && !nu_clipboard_codec_utf8_valid(text, text_len)) {
        text_len = 0;
        text[0] = 0;
    }
    if (html_len > 0 && !nu_clipboard_codec_utf8_valid(html, html_len)) {
        html_len = 0;
        html[0] = 0;
    }
    if (text_len == 0 && html_len == 0) {
        free(text);
        free(html);
        g_read.open = 1;
        clipboard_unlock(&g_lock);
        return 0;
    }
    if (text_len == 0 && html_len > 0) {
        int derived_len = 0;
        status = nu_clipboard_codec_html_to_text(
            html, html_len, text, NU_CLIPBOARD_TEXT_MAX + 1, &derived_len);
        if (status == NU_CLIPBOARD_OK && derived_len > 0 &&
            nu_clipboard_codec_utf8_valid(text, derived_len)) {
            text_len = derived_len;
        } else {
            text_len = 0;
            text[0] = 0;
        }
    }
    if (text_len == 0) {
        free(text);
        text = NULL;
    }
    if (html_len == 0) {
        free(html);
        html = NULL;
    }
    g_read.text = text;
    g_read.text_len = text_len;
    g_read.html = html;
    g_read.html_len = html_len;
    g_read.formats = (text_len > 0 ? NU_CLIPBOARD_FORMAT_TEXT : 0) |
                     (html_len > 0 ? NU_CLIPBOARD_FORMAT_HTML : 0);
    g_read.open = 1;
    formats = g_read.formats;
    clipboard_unlock(&g_lock);
    return formats;
}

int nu_clipboard_text_size(void) {
    int size;
    clipboard_lock(&g_lock);
    if (!g_read.open) {
        size = NU_CLIPBOARD_ERR_STATE;
    } else {
        size = g_read.text ? g_read.text_len : 0;
    }
    clipboard_unlock(&g_lock);
    return size;
}

int nu_clipboard_html_size(void) {
    int size;
    clipboard_lock(&g_lock);
    if (!g_read.open) {
        size = NU_CLIPBOARD_ERR_STATE;
    } else {
        size = g_read.html ? g_read.html_len : 0;
    }
    clipboard_unlock(&g_lock);
    return size;
}

const char *nu_clipboard_read_text(void) {
    const char *text;
    clipboard_lock(&g_lock);
    text = g_read.open && g_read.text ? g_read.text : NULL;
    clipboard_unlock(&g_lock);
    return text;
}

const char *nu_clipboard_read_html(void) {
    const char *html;
    clipboard_lock(&g_lock);
    html = g_read.open && g_read.html ? g_read.html : NULL;
    clipboard_unlock(&g_lock);
    return html;
}

int nu_clipboard_release(void) {
    clipboard_lock(&g_lock);
    read_clear_locked();
    write_clear_locked();
    clipboard_unlock(&g_lock);
    return NU_CLIPBOARD_OK;
}
