#define _POSIX_C_SOURCE 200809L
#include "json.h"
#include "db.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* Escape JSON string */
static char* escape_json_string(const char *str) {
    if (!str) return strdup("null");

    size_t len = strlen(str);
    char *escaped = malloc(len * 2 + 3); /* Worst case: all chars need escaping + quotes */
    char *p = escaped;

    *p++ = '"';
    for (size_t i = 0; i < len; i++) {
        switch (str[i]) {
            case '"': *p++ = '\\'; *p++ = '"'; break;
            case '\\': *p++ = '\\'; *p++ = '\\'; break;
            case '\n': *p++ = '\\'; *p++ = 'n'; break;
            case '\r': *p++ = '\\'; *p++ = 'r'; break;
            case '\t': *p++ = '\\'; *p++ = 't'; break;
            default: *p++ = str[i]; break;
        }
    }
    *p++ = '"';
    *p = '\0';

    return escaped;
}

char* book_to_json(const Book *book) {
    char *json = malloc(4096);
    char *title = escape_json_string(book->title);
    char *author = escape_json_string(book->author);
    char *open_library_id = escape_json_string(book->open_library_id);
    char *isbn = book->isbn ? escape_json_string(book->isbn) : strdup("null");
    char *comments = book->comments ? escape_json_string(book->comments) : strdup("null");
    char *cover_url = book->cover_url ? escape_json_string(book->cover_url) : strdup("null");
    char *series = book->series ? escape_json_string(book->series) : strdup("null");

    snprintf(json, 4096,
        "{"
        "\"id\":%ld,"
        "\"title\":%s,"
        "\"author\":%s,"
        "\"openLibraryId\":%s,"
        "\"isbn\":%s,"
        "\"status\":\"%s\","
        "\"type\":\"%s\","
        "\"rating\":%s,"
        "\"comments\":%s,"
        "\"coverUrl\":%s,"
        "\"series\":%s,"
        "\"seriesIndex\":%s"
        "}",
        book->id,
        title,
        author,
        open_library_id,
        isbn,
        book_status_to_string(book->status),
        book_type_to_string(book->type),
        book->rating ? (sprintf((char[32]){0}, "%d", *book->rating), (char[32]){0}) : "null",
        comments,
        cover_url,
        series,
        book->series_index ? (sprintf((char[32]){0}, "%d", *book->series_index), (char[32]){0}) : "null"
    );

    /* Better rating/seriesIndex handling */
    char rating_str[32] = "null";
    char series_idx_str[32] = "null";
    if (book->rating) snprintf(rating_str, 32, "%d", *book->rating);
    if (book->series_index) snprintf(series_idx_str, 32, "%d", *book->series_index);

    snprintf(json, 4096,
        "{"
        "\"id\":%ld,"
        "\"title\":%s,"
        "\"author\":%s,"
        "\"openLibraryId\":%s,"
        "\"isbn\":%s,"
        "\"status\":\"%s\","
        "\"type\":\"%s\","
        "\"rating\":%s,"
        "\"comments\":%s,"
        "\"coverUrl\":%s,"
        "\"series\":%s,"
        "\"seriesIndex\":%s"
        "}",
        book->id, title, author, open_library_id, isbn,
        book_status_to_string(book->status),
        book_type_to_string(book->type),
        rating_str, comments, cover_url, series, series_idx_str
    );

    free(title);
    free(author);
    free(open_library_id);
    free(isbn);
    free(comments);
    free(cover_url);
    free(series);

    return json;
}

char* book_list_to_json(const BookList *list) {
    size_t capacity = 8192;
    char *json = malloc(capacity);
    strcpy(json, "[");

    for (int i = 0; i < list->count; i++) {
        char *book_json = book_to_json(list->books[i]);
        size_t needed = strlen(json) + strlen(book_json) + 10;

        if (needed > capacity) {
            capacity = needed * 2;
            json = realloc(json, capacity);
        }

        strcat(json, book_json);
        if (i < list->count - 1) strcat(json, ",");
        free(book_json);
    }

    strcat(json, "]");
    return json;
}

/* Simple JSON parser for extracting values */
static char* find_json_value(const char *json, const char *key) {
    char search[256];
    snprintf(search, 256, "\"%s\"", key);

    const char *pos = strstr(json, search);
    if (!pos) return NULL;

    pos += strlen(search);
    while (*pos && (*pos == ' ' || *pos == ':')) pos++;

    return (char*)pos;
}

char* json_get_string(const char *json, const char *key) {
    char *pos = find_json_value(json, key);
    if (!pos) return NULL;

    if (*pos == 'n' && strncmp(pos, "null", 4) == 0) return NULL;
    if (*pos != '"') return NULL;

    pos++; /* Skip opening quote */
    const char *end = pos;
    while (*end && *end != '"') {
        if (*end == '\\') end++; /* Skip escaped chars */
        end++;
    }

    size_t len = end - pos;
    char *value = malloc(len + 1);
    strncpy(value, pos, len);
    value[len] = '\0';

    return value;
}

int* json_get_int(const char *json, const char *key) {
    char *pos = find_json_value(json, key);
    if (!pos) return NULL;

    if (*pos == 'n' && strncmp(pos, "null", 4) == 0) return NULL;

    int *value = malloc(sizeof(int));
    *value = atoi(pos);
    return value;
}

int json_has_key(const char *json, const char *key) {
    return find_json_value(json, key) != NULL;
}

Book* book_from_json(const char *json) {
    Book *book = book_new();

    book->title = json_get_string(json, "title");
    book->author = json_get_string(json, "author");
    book->open_library_id = json_get_string(json, "openLibraryId");
    book->isbn = json_get_string(json, "isbn");
    book->comments = json_get_string(json, "comments");
    book->cover_url = json_get_string(json, "coverUrl");
    book->series = json_get_string(json, "series");
    book->rating = json_get_int(json, "rating");
    book->series_index = json_get_int(json, "seriesIndex");

    char *status_str = json_get_string(json, "status");
    if (status_str) {
        book->status = book_status_from_string(status_str);
        free(status_str);
    }

    char *type_str = json_get_string(json, "type");
    if (type_str) {
        book->type = book_type_from_string(type_str);
        free(type_str);
    }

    return book;
}

char* json_error(const char *message) {
    char *escaped = escape_json_string(message);
    char *json = malloc(strlen(escaped) + 64);
    sprintf(json, "{\"error\":%s}", escaped);
    free(escaped);
    return json;
}

char* json_success(const char *message) {
    char *escaped = escape_json_string(message);
    char *json = malloc(strlen(escaped) + 64);
    sprintf(json, "{\"message\":%s}", escaped);
    free(escaped);
    return json;
}

/* URL encoding/decoding */
char* url_decode(const char *str) {
    size_t len = strlen(str);
    char *decoded = malloc(len + 1);
    char *p = decoded;

    for (size_t i = 0; i < len; i++) {
        if (str[i] == '+') {
            *p++ = ' ';
        } else if (str[i] == '%' && i + 2 < len) {
            int value;
            sscanf(&str[i + 1], "%2x", &value);
            *p++ = (char)value;
            i += 2;
        } else {
            *p++ = str[i];
        }
    }
    *p = '\0';

    return decoded;
}

char* url_encode(const char *str) {
    size_t len = strlen(str);
    char *encoded = malloc(len * 3 + 1); /* Worst case: all chars need encoding */
    char *p = encoded;

    for (size_t i = 0; i < len; i++) {
        if (isalnum(str[i]) || str[i] == '-' || str[i] == '_' || str[i] == '.' || str[i] == '~') {
            *p++ = str[i];
        } else if (str[i] == ' ') {
            *p++ = '+';
        } else {
            sprintf(p, "%%%02X", (unsigned char)str[i]);
            p += 3;
        }
    }
    *p = '\0';

    return encoded;
}
