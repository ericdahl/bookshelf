#define _POSIX_C_SOURCE 200809L
#include "handlers.h"
#include "json.h"
#include "http_client.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

int64_t extract_id_from_path(const char *path, const char *prefix) {
    const char *id_start = strstr(path, prefix);
    if (!id_start) return -1;

    id_start += strlen(prefix);
    const char *id_end = strchr(id_start, '/');
    if (!id_end) id_end = id_start + strlen(id_start);

    char id_str[32];
    size_t id_len = id_end - id_start;
    if (id_len >= sizeof(id_str)) return -1;

    strncpy(id_str, id_start, id_len);
    id_str[id_len] = '\0';

    return atoll(id_str);
}

void handler_get_books(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    BookList *list = db_get_books(db);
    if (!list) {
        http_response_set_error(res, 500, "Failed to get books");
        return;
    }

    char *json = book_list_to_json(list);
    http_response_set_json(res, json);

    free(json);
    book_list_free(list);
}

void handler_add_book(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    if (!req->body) {
        http_response_set_error(res, 400, "Request body is required");
        return;
    }

    Book *book = book_from_json(req->body);
    if (!book) {
        http_response_set_error(res, 400, "Invalid JSON");
        return;
    }

    ValidationError error = {0};
    if (!book_validate(book, &error)) {
        char err_msg[256];
        snprintf(err_msg, 256, "%s: %s", error.field, error.message);
        http_response_set_error(res, 400, err_msg);
        free(error.field);
        free(error.message);
        book_free(book);
        return;
    }

    if (!db_add_book(db, book)) {
        http_response_set_error(res, 500, "Failed to add book");
        book_free(book);
        return;
    }

    char *json = book_to_json(book);
    http_response_set_status(res, 201, "Created");
    http_response_set_json(res, json);

    free(json);
    book_free(book);
}

void handler_update_book_status(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    int64_t id = extract_id_from_path(req->path, "/api/books/");
    if (id < 0) {
        http_response_set_error(res, 400, "Invalid book ID");
        return;
    }

    if (!req->body) {
        http_response_set_error(res, 400, "Request body is required");
        return;
    }

    char *status_str = json_get_string(req->body, "status");
    if (!status_str) {
        http_response_set_error(res, 400, "status field is required");
        return;
    }

    BookStatus status = book_status_from_string(status_str);
    free(status_str);

    if (!db_update_book_status(db, id, status)) {
        http_response_set_error(res, 404, "Book not found");
        return;
    }

    char *json = json_success("Book status updated successfully");
    http_response_set_json(res, json);
    free(json);
}

void handler_update_book_type(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    int64_t id = extract_id_from_path(req->path, "/api/books/");
    if (id < 0) {
        http_response_set_error(res, 400, "Invalid book ID");
        return;
    }

    if (!req->body) {
        http_response_set_error(res, 400, "Request body is required");
        return;
    }

    char *type_str = json_get_string(req->body, "type");
    if (!type_str) {
        http_response_set_error(res, 400, "type field is required");
        return;
    }

    BookType type = book_type_from_string(type_str);
    free(type_str);

    if (!db_update_book_type(db, id, type)) {
        http_response_set_error(res, 404, "Book not found");
        return;
    }

    char *json = json_success("Book type updated successfully");
    http_response_set_json(res, json);
    free(json);
}

void handler_update_book_details(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    int64_t id = extract_id_from_path(req->path, "/api/books/");
    if (id < 0) {
        http_response_set_error(res, 400, "Invalid book ID");
        return;
    }

    if (!req->body) {
        http_response_set_error(res, 400, "Request body is required");
        return;
    }

    int *rating = json_get_int(req->body, "rating");
    char *comments = json_get_string(req->body, "comments");
    char *series = json_get_string(req->body, "series");
    int *series_index = json_get_int(req->body, "seriesIndex");

    if (!db_update_book_details(db, id, rating, comments, series, series_index)) {
        free(rating);
        free(comments);
        free(series);
        free(series_index);
        http_response_set_error(res, 404, "Book not found");
        return;
    }

    free(rating);
    free(comments);
    free(series);
    free(series_index);

    char *json = json_success("Book details updated successfully");
    http_response_set_json(res, json);
    free(json);
}

void handler_delete_book(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    int64_t id = extract_id_from_path(req->path, "/api/books/");
    if (id < 0) {
        http_response_set_error(res, 400, "Invalid book ID");
        return;
    }

    if (!db_delete_book(db, id)) {
        http_response_set_error(res, 404, "Book not found");
        return;
    }

    res->no_content = 1;
    http_response_set_status(res, 204, "No Content");
}

void handler_search_books(HttpRequest *req, HttpResponse *res, void *context) {
    Database *db = (Database*)context;

    char *query = http_get_query_param(req->query, "q");
    if (!query) {
        http_response_set_error(res, 400, "Query parameter 'q' is required");
        return;
    }

    /* URL encode the query */
    char *encoded_query = url_encode(query);
    free(query);

    /* Build Open Library API URL */
    char url[512];
    snprintf(url, sizeof(url), "http://openlibrary.org/search.json?q=%s&limit=20", encoded_query);
    free(encoded_query);

    /* Make HTTP request */
    HttpClientResponse *api_res = http_client_get(url);
    if (!api_res || api_res->status_code != 200) {
        http_client_response_free(api_res);
        http_response_set_error(res, 502, "Failed to fetch from Open Library API");
        return;
    }

    /* Parse response and enrich with local library info */
    char *response_json = malloc(api_res->body_length + 4096);
    strcpy(response_json, "[");

    /* Simple JSON parsing - extract docs array */
    char *docs_start = strstr(api_res->body, "\"docs\":[");
    if (docs_start) {
        docs_start += 7; /* Skip "docs":[ */

        /* Find each book in the array */
        char *book_start = docs_start;
        int first = 1;

        while (*book_start && *book_start != ']') {
            /* Find the next book object */
            if (*book_start == '{') {
                /* Extract this book's data */
                int brace_count = 1;
                char *book_end = book_start + 1;

                while (*book_end && brace_count > 0) {
                    if (*book_end == '{') brace_count++;
                    if (*book_end == '}') brace_count--;
                    book_end++;
                }

                /* Extract key, title, author_name, isbn */
                size_t book_len = book_end - book_start;
                char *book_json = strndup(book_start, book_len);

                char *key = json_get_string(book_json, "key");
                char *title = json_get_string(book_json, "title");
                char *isbn = json_get_string(book_json, "isbn");

                /* Extract first author from author_name array */
                char *author = NULL;
                char *author_name_pos = strstr(book_json, "\"author_name\":[");
                if (author_name_pos) {
                    author_name_pos += 15;
                    if (*author_name_pos == '"') {
                        author_name_pos++;
                        char *author_end = strchr(author_name_pos, '"');
                        if (author_end) {
                            author = strndup(author_name_pos, author_end - author_name_pos);
                        }
                    }
                }

                if (key && title && author) {
                    /* Extract OpenLibraryID from key ("/works/OL123W" -> "OL123W") */
                    char *ol_id = strrchr(key, '/');
                    if (ol_id) ol_id++;
                    else ol_id = key;

                    /* Check if book exists in local library */
                    Book *existing = db_get_book_by_open_library_id(db, ol_id);

                    if (!first) strcat(response_json, ",");
                    first = 0;

                    /* Build search result JSON */
                    char result[2048];
                    snprintf(result, sizeof(result),
                        "{"
                        "\"openLibraryId\":\"%s\","
                        "\"title\":\"%s\","
                        "\"author\":\"%s\","
                        "\"isbn\":%s,"
                        "\"inLibrary\":%s,"
                        "\"shelf\":%s"
                        "}",
                        ol_id,
                        title,
                        author,
                        isbn ? (snprintf((char[256]){0}, 256, "\"%s\"", isbn), (char[256]){0}) : "null",
                        existing ? "true" : "false",
                        existing ? (snprintf((char[256]){0}, 256, "\"%s\"", book_status_to_string(existing->status)), (char[256]){0}) : "null"
                    );

                    char isbn_str[256] = "null";
                    if (isbn) snprintf(isbn_str, sizeof(isbn_str), "\"%s\"", isbn);

                    char shelf_str[256] = "null";
                    if (existing) snprintf(shelf_str, sizeof(shelf_str), "\"%s\"", book_status_to_string(existing->status));

                    snprintf(result, sizeof(result),
                        "{"
                        "\"openLibraryId\":\"%s\","
                        "\"title\":\"%s\","
                        "\"author\":\"%s\","
                        "\"isbn\":%s,"
                        "\"inLibrary\":%s,"
                        "\"shelf\":%s"
                        "}",
                        ol_id, title, author, isbn_str,
                        existing ? "true" : "false",
                        shelf_str
                    );

                    strcat(response_json, result);

                    if (existing) book_free(existing);
                }

                free(key);
                free(title);
                free(author);
                free(isbn);
                free(book_json);

                book_start = book_end;
            } else {
                book_start++;
            }
        }
    }

    strcat(response_json, "]");

    http_response_set_json(res, response_json);

    free(response_json);
    http_client_response_free(api_res);
}
