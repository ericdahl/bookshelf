#define _POSIX_C_SOURCE 200809L
#include "http.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <time.h>

#define MAX_ROUTES 64
#define MAX_REQUEST_SIZE 1048576  /* 1 MB */

typedef struct {
    char *method;
    char *path;
    RouteHandler handler;
} Route;

static Route routes[MAX_ROUTES];
static int route_count = 0;

void http_route(const char *method, const char *path, RouteHandler handler) {
    if (route_count >= MAX_ROUTES) return;

    routes[route_count].method = strdup(method);
    routes[route_count].path = strdup(path);
    routes[route_count].handler = handler;
    route_count++;
}

HttpRequest* http_request_parse(const char *raw) {
    HttpRequest *req = calloc(1, sizeof(HttpRequest));

    /* Parse request line */
    char *line_end = strstr(raw, "\r\n");
    if (!line_end) {
        free(req);
        return NULL;
    }

    size_t line_len = line_end - raw;
    char *line = strndup(raw, line_len);

    /* Extract method */
    char *space = strchr(line, ' ');
    if (space) {
        req->method = strndup(line, space - line);

        /* Extract path and query */
        char *path_start = space + 1;
        char *path_end = strchr(path_start, ' ');
        if (path_end) {
            char *query_sep = strchr(path_start, '?');
            if (query_sep && query_sep < path_end) {
                req->path = strndup(path_start, query_sep - path_start);
                req->query = strndup(query_sep + 1, path_end - query_sep - 1);
            } else {
                req->path = strndup(path_start, path_end - path_start);
            }
        }
    }
    free(line);

    /* Find headers */
    const char *headers_start = line_end + 2;
    const char *body_sep = strstr(headers_start, "\r\n\r\n");
    if (body_sep) {
        size_t headers_len = body_sep - headers_start;
        req->headers = strndup(headers_start, headers_len);

        /* Extract body */
        const char *body_start = body_sep + 4;
        req->body_length = strlen(body_start);
        if (req->body_length > 0) {
            req->body = strdup(body_start);
        }
    }

    return req;
}

void http_request_free(HttpRequest *req) {
    if (!req) return;
    free(req->method);
    free(req->path);
    free(req->query);
    free(req->headers);
    free(req->body);
    free(req);
}

HttpResponse* http_response_new(void) {
    HttpResponse *res = calloc(1, sizeof(HttpResponse));
    res->status_code = 200;
    res->status_text = strdup("OK");
    res->content_type = strdup("text/plain");
    return res;
}

void http_response_free(HttpResponse *res) {
    if (!res) return;
    free(res->status_text);
    free(res->content_type);
    free(res->body);
    free(res);
}

void http_response_set_status(HttpResponse *res, int code, const char *text) {
    res->status_code = code;
    free(res->status_text);
    res->status_text = strdup(text);
}

void http_response_set_json(HttpResponse *res, const char *json) {
    free(res->content_type);
    res->content_type = strdup("application/json");
    free(res->body);
    res->body = strdup(json);
    res->body_length = strlen(json);
}

void http_response_set_text(HttpResponse *res, const char *text) {
    free(res->content_type);
    res->content_type = strdup("text/plain");
    free(res->body);
    res->body = strdup(text);
    res->body_length = strlen(text);
}

void http_response_set_error(HttpResponse *res, int code, const char *message) {
    const char *status_text[] = {
        [200] = "OK", [201] = "Created", [204] = "No Content",
        [400] = "Bad Request", [404] = "Not Found", [500] = "Internal Server Error",
        [502] = "Bad Gateway"
    };

    http_response_set_status(res, code, status_text[code] ? status_text[code] : "Error");

    char *json = malloc(strlen(message) + 64);
    sprintf(json, "{\"error\":\"%s\"}", message);
    http_response_set_json(res, json);
    free(json);
}

char* http_response_build(HttpResponse *res) {
    if (res->no_content) {
        char *response = malloc(256);
        sprintf(response,
            "HTTP/1.1 204 No Content\r\n"
            "Connection: close\r\n"
            "\r\n");
        return response;
    }

    size_t size = 1024 + (res->body ? res->body_length : 0);
    char *response = malloc(size);

    time_t now = time(NULL);
    char date_buf[128];
    strftime(date_buf, sizeof(date_buf), "%a, %d %b %Y %H:%M:%S GMT", gmtime(&now));

    int offset = snprintf(response, size,
        "HTTP/1.1 %d %s\r\n"
        "Date: %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n",
        res->status_code,
        res->status_text,
        date_buf,
        res->content_type,
        res->body_length
    );

    if (res->body && res->body_length > 0) {
        memcpy(response + offset, res->body, res->body_length);
        offset += res->body_length;
    }

    response[offset] = '\0';
    return response;
}

HttpServer* http_server_new(int port, const char *web_dir) {
    HttpServer *server = malloc(sizeof(HttpServer));
    server->port = port;
    server->socket = -1;
    server->web_dir = strdup(web_dir);
    server->context = NULL;
    return server;
}

void http_server_set_context(HttpServer *server, void *context) {
    server->context = context;
}

int http_server_start(HttpServer *server) {
    server->socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server->socket < 0) {
        perror("socket");
        return 0;
    }

    int opt = 1;
    setsockopt(server->socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(server->port);

    if (bind(server->socket, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 0;
    }

    if (listen(server->socket, 10) < 0) {
        perror("listen");
        return 0;
    }

    printf("Server listening on port %d\n", server->port);

    /* Accept connections */
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_socket = accept(server->socket, (struct sockaddr*)&client_addr, &client_len);

        if (client_socket < 0) {
            perror("accept");
            continue;
        }

        http_server_handle_request(server, client_socket);
        close(client_socket);
    }

    return 1;
}

void http_server_stop(HttpServer *server) {
    if (server->socket >= 0) {
        close(server->socket);
    }
    free(server->web_dir);
    free(server);
}

char* http_get_query_param(const char *query, const char *key) {
    if (!query) return NULL;

    char search[256];
    snprintf(search, 256, "%s=", key);

    const char *pos = strstr(query, search);
    if (!pos) return NULL;

    pos += strlen(search);
    const char *end = strchr(pos, '&');
    if (!end) end = pos + strlen(pos);

    size_t len = end - pos;
    char *value = malloc(len + 1);
    strncpy(value, pos, len);
    value[len] = '\0';

    return value;
}

char* read_file_contents(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    fseek(f, 0, SEEK_SET);

    char *contents = malloc(*size + 1);
    fread(contents, 1, *size, f);
    contents[*size] = '\0';

    fclose(f);
    return contents;
}

const char* get_mime_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";

    if (strcmp(ext, ".html") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0) return "text/css";
    if (strcmp(ext, ".js") == 0) return "application/javascript";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".ico") == 0) return "image/x-icon";

    return "application/octet-stream";
}

void http_server_handle_request(HttpServer *server, int client_socket) {
    char buffer[MAX_REQUEST_SIZE];
    ssize_t bytes = recv(client_socket, buffer, sizeof(buffer) - 1, 0);
    if (bytes <= 0) return;

    buffer[bytes] = '\0';

    HttpRequest *req = http_request_parse(buffer);
    if (!req) return;

    printf("%s %s\n", req->method, req->path);

    HttpResponse *res = http_response_new();

    /* Try to match route */
    int matched = 0;
    for (int i = 0; i < route_count; i++) {
        if (strcmp(req->method, routes[i].method) == 0) {
            /* Simple path matching with parameter support */
            if (strcmp(req->path, routes[i].path) == 0) {
                routes[i].handler(req, res, server->context);
                matched = 1;
                break;
            }
            /* Check for path with ID parameter */
            else if (strstr(routes[i].path, "{id}")) {
                char pattern[256];
                strncpy(pattern, routes[i].path, 256);
                char *id_pos = strstr(pattern, "{id}");
                if (id_pos) {
                    *id_pos = '\0';
                    if (strncmp(req->path, pattern, strlen(pattern)) == 0) {
                        routes[i].handler(req, res, server->context);
                        matched = 1;
                        break;
                    }
                }
            }
        }
    }

    /* Serve static files if no route matched */
    if (!matched) {
        char filepath[512];
        if (strcmp(req->path, "/") == 0) {
            snprintf(filepath, 512, "%s/index.html", server->web_dir);
        } else {
            snprintf(filepath, 512, "%s%s", server->web_dir, req->path);
        }

        /* Check if file exists */
        struct stat st;
        if (stat(filepath, &st) == 0 && S_ISREG(st.st_mode)) {
            size_t file_size;
            char *contents = read_file_contents(filepath, &file_size);
            if (contents) {
                free(res->content_type);
                res->content_type = strdup(get_mime_type(filepath));
                res->body = contents;
                res->body_length = file_size;
            } else {
                http_response_set_error(res, 404, "Not Found");
            }
        } else {
            /* SPA routing: serve index.html for unknown routes */
            snprintf(filepath, 512, "%s/index.html", server->web_dir);
            size_t file_size;
            char *contents = read_file_contents(filepath, &file_size);
            if (contents) {
                res->content_type = strdup("text/html");
                res->body = contents;
                res->body_length = file_size;
            } else {
                http_response_set_error(res, 404, "Not Found");
            }
        }
    }

    /* Send response */
    char *response_str = http_response_build(res);
    send(client_socket, response_str, strlen(response_str), 0);

    free(response_str);
    http_response_free(res);
    http_request_free(req);
}
