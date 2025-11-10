#define _POSIX_C_SOURCE 200809L
#include "model.h"
#include "db.h"
#include "json.h"
#include "http.h"
#include "handlers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <signal.h>

/* Configuration */
typedef struct {
    int port;
    char *db_file;
    char *web_dir;
    int verbose;
} Config;

static HttpServer *global_server = NULL;

void signal_handler(int signum) {
    if (global_server) {
        printf("\nShutting down server...\n");
        http_server_stop(global_server);
        exit(0);
    }
}

void print_usage(const char *program_name) {
    printf("Usage: %s [OPTIONS]\n", program_name);
    printf("Options:\n");
    printf("  --port PORT         HTTP server port (default: 8080)\n");
    printf("  --db-file FILE      SQLite database path (default: ./bookshelf.db)\n");
    printf("  --web-dir DIR       Static web assets directory (default: ./web)\n");
    printf("  --verbose           Enable verbose logging\n");
    printf("  --help              Show this help message\n");
}

int main(int argc, char *argv[]) {
    /* Default configuration */
    Config config = {
        .port = 8080,
        .db_file = strdup("./bookshelf.db"),
        .web_dir = strdup("./web"),
        .verbose = 0
    };

    /* Parse command-line arguments */
    static struct option long_options[] = {
        {"port", required_argument, 0, 'p'},
        {"db-file", required_argument, 0, 'd'},
        {"web-dir", required_argument, 0, 'w'},
        {"verbose", no_argument, 0, 'v'},
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0}
    };

    int opt;
    int option_index = 0;

    while ((opt = getopt_long(argc, argv, "p:d:w:vh", long_options, &option_index)) != -1) {
        switch (opt) {
            case 'p':
                config.port = atoi(optarg);
                break;
            case 'd':
                free(config.db_file);
                config.db_file = strdup(optarg);
                break;
            case 'w':
                free(config.web_dir);
                config.web_dir = strdup(optarg);
                break;
            case 'v':
                config.verbose = 1;
                break;
            case 'h':
                print_usage(argv[0]);
                return 0;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    /* Initialize database */
    printf("Initializing database: %s\n", config.db_file);
    Database *db = db_init(config.db_file);
    if (!db) {
        fprintf(stderr, "Failed to initialize database\n");
        return 1;
    }

    if (!db_create_schema(db)) {
        fprintf(stderr, "Failed to create database schema\n");
        db_close(db);
        return 1;
    }

    /* Create HTTP server */
    HttpServer *server = http_server_new(config.port, config.web_dir);
    http_server_set_context(server, db);
    global_server = server;

    /* Register signal handler for graceful shutdown */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    /* Register API routes */
    http_route("GET", "/api/books", handler_get_books);
    http_route("POST", "/api/books", handler_add_book);
    http_route("PUT", "/api/books/{id}", handler_update_book_status);
    http_route("PUT", "/api/books/{id}/type", handler_update_book_type);
    http_route("PUT", "/api/books/{id}/details", handler_update_book_details);
    http_route("DELETE", "/api/books/{id}", handler_delete_book);
    http_route("GET", "/api/search", handler_search_books);

    printf("Starting server on port %d\n", config.port);
    printf("Serving static files from: %s\n", config.web_dir);
    printf("Database: %s\n", config.db_file);

    if (config.verbose) {
        printf("Verbose logging enabled\n");
    }

    /* Start server (blocking) */
    if (!http_server_start(server)) {
        fprintf(stderr, "Failed to start server\n");
        db_close(db);
        free(config.db_file);
        free(config.web_dir);
        return 1;
    }

    /* Cleanup (only reached if server stops) */
    db_close(db);
    free(config.db_file);
    free(config.web_dir);

    return 0;
}
