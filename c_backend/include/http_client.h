#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include <stddef.h>

/* HTTP client response */
typedef struct {
    int status_code;
    char *body;
    size_t body_length;
} HttpClientResponse;

/* HTTP client functions */
HttpClientResponse* http_client_get(const char *url);
void http_client_response_free(HttpClientResponse *res);

#endif /* HTTP_CLIENT_H */
