#ifndef HANDLERS_H
#define HANDLERS_H

#include "http.h"
#include "db.h"

/* API handler functions */
void handler_get_books(HttpRequest *req, HttpResponse *res, void *context);
void handler_add_book(HttpRequest *req, HttpResponse *res, void *context);
void handler_update_book_status(HttpRequest *req, HttpResponse *res, void *context);
void handler_update_book_type(HttpRequest *req, HttpResponse *res, void *context);
void handler_update_book_details(HttpRequest *req, HttpResponse *res, void *context);
void handler_delete_book(HttpRequest *req, HttpResponse *res, void *context);
void handler_search_books(HttpRequest *req, HttpResponse *res, void *context);

/* Helper to extract ID from path */
int64_t extract_id_from_path(const char *path, const char *prefix);

#endif /* HANDLERS_H */
