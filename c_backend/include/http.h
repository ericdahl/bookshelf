#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>

/* HTTP request structure */
typedef struct {
    char *method;
    char *path;
    char *query;
    char *headers;
    char *body;
    size_t body_length;
} HttpRequest;

/* HTTP response structure */
typedef struct {
    int status_code;
    char *status_text;
    char *content_type;
    char *body;
    size_t body_length;
    int no_content;
} HttpResponse;

/* Route handler function pointer */
typedef void (*RouteHandler)(HttpRequest *req, HttpResponse *res, void *context);

/* HTTP server structure */
typedef struct {
    int port;
    int socket;
    char *web_dir;
    void *context; /* Application context (e.g., Database) */
} HttpServer;

/* HTTP request/response functions */
HttpRequest* http_request_parse(const char *raw);
void http_request_free(HttpRequest *req);
HttpResponse* http_response_new(void);
void http_response_free(HttpResponse *res);
void http_response_set_status(HttpResponse *res, int code, const char *text);
void http_response_set_json(HttpResponse *res, const char *json);
void http_response_set_text(HttpResponse *res, const char *text);
void http_response_set_error(HttpResponse *res, int code, const char *message);
char* http_response_build(HttpResponse *res);

/* HTTP server functions */
HttpServer* http_server_new(int port, const char *web_dir);
void http_server_set_context(HttpServer *server, void *context);
int http_server_start(HttpServer *server);
void http_server_stop(HttpServer *server);
void http_server_handle_request(HttpServer *server, int client_socket);

/* Route registration */
void http_route(const char *method, const char *path, RouteHandler handler);

/* Helper functions */
char* http_get_query_param(const char *query, const char *key);
char* read_file_contents(const char *path, size_t *size);
const char* get_mime_type(const char *path);

#endif /* HTTP_H */
