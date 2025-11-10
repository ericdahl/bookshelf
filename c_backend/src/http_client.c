#define _POSIX_C_SOURCE 200809L
#include "http_client.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

#define BUFFER_SIZE 65536

/* Parse URL into components */
static int parse_url(const char *url, char **host, char **path, int *port) {
    const char *proto = strstr(url, "://");
    if (!proto) return 0;

    const char *host_start = proto + 3;
    const char *path_start = strchr(host_start, '/');

    if (path_start) {
        *host = strndup(host_start, path_start - host_start);
        *path = strdup(path_start);
    } else {
        *host = strdup(host_start);
        *path = strdup("/");
    }

    /* Default port based on protocol */
    if (strncmp(url, "https://", 8) == 0) {
        *port = 443;
    } else {
        *port = 80;
    }

    return 1;
}

HttpClientResponse* http_client_get(const char *url) {
    char *host, *path;
    int port;

    if (!parse_url(url, &host, &path, &port)) {
        return NULL;
    }

    /* Resolve hostname */
    struct hostent *he = gethostbyname(host);
    if (!he) {
        free(host);
        free(path);
        return NULL;
    }

    /* Create socket */
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        free(host);
        free(path);
        return NULL;
    }

    /* Connect to server */
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    memcpy(&addr.sin_addr, he->h_addr_list[0], he->h_length);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(sock);
        free(host);
        free(path);
        return NULL;
    }

    /* Send HTTP request */
    char request[2048];
    snprintf(request, sizeof(request),
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Connection: close\r\n"
        "User-Agent: bookshelf-c/1.0\r\n"
        "\r\n",
        path, host
    );

    send(sock, request, strlen(request), 0);

    /* Read response */
    char buffer[BUFFER_SIZE];
    ssize_t total_bytes = 0;
    ssize_t bytes;

    while ((bytes = recv(sock, buffer + total_bytes, BUFFER_SIZE - total_bytes - 1, 0)) > 0) {
        total_bytes += bytes;
        if (total_bytes >= BUFFER_SIZE - 1) break;
    }

    buffer[total_bytes] = '\0';

    close(sock);
    free(host);
    free(path);

    if (total_bytes == 0) {
        return NULL;
    }

    /* Parse response */
    HttpClientResponse *res = malloc(sizeof(HttpClientResponse));

    /* Extract status code */
    char *status_line = strstr(buffer, "HTTP/1.1 ");
    if (status_line) {
        res->status_code = atoi(status_line + 9);
    } else {
        res->status_code = 0;
    }

    /* Extract body */
    char *body_start = strstr(buffer, "\r\n\r\n");
    if (body_start) {
        body_start += 4;
        res->body_length = total_bytes - (body_start - buffer);
        res->body = malloc(res->body_length + 1);
        memcpy(res->body, body_start, res->body_length);
        res->body[res->body_length] = '\0';
    } else {
        res->body = NULL;
        res->body_length = 0;
    }

    return res;
}

void http_client_response_free(HttpClientResponse *res) {
    if (!res) return;
    free(res->body);
    free(res);
}
