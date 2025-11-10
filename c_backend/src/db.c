#define _POSIX_C_SOURCE 200809L
#include "db.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>
#include <libgen.h>

static void create_directory_for_file(const char *filepath) {
    char *path = strdup(filepath);
    char *dir = dirname(path);

    struct stat st = {0};
    if (stat(dir, &st) == -1) {
        mkdir(dir, 0755);
    }
    free(path);
}

Database* db_init(const char *db_path) {
    Database *db = malloc(sizeof(Database));
    if (!db) return NULL;

    db->db_path = strdup(db_path);
    create_directory_for_file(db_path);

    int rc = sqlite3_open(db_path, &db->conn);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Cannot open database: %s\n", sqlite3_errmsg(db->conn));
        free(db->db_path);
        free(db);
        return NULL;
    }

    /* Enable foreign keys */
    sqlite3_exec(db->conn, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);

    return db;
}

void db_close(Database *db) {
    if (!db) return;
    if (db->conn) sqlite3_close(db->conn);
    free(db->db_path);
    free(db);
}

int db_create_schema(Database *db) {
    const char *schema =
        "CREATE TABLE IF NOT EXISTS books ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "title TEXT NOT NULL,"
        "author TEXT NOT NULL,"
        "open_library_id TEXT NOT NULL UNIQUE,"
        "isbn TEXT,"
        "status TEXT NOT NULL CHECK(status IN ('Want to Read', 'Currently Reading', 'Read')),"
        "type TEXT NOT NULL DEFAULT 'book' CHECK(type IN ('book', 'audiobook')),"
        "rating INTEGER CHECK(rating IS NULL OR (rating >= 1 AND rating <= 10)),"
        "comments TEXT,"
        "cover_url TEXT,"
        "series TEXT,"
        "series_index INTEGER"
        ");";

    char *err_msg = NULL;
    int rc = sqlite3_exec(db->conn, schema, NULL, NULL, &err_msg);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "SQL error: %s\n", err_msg);
        sqlite3_free(err_msg);
        return 0;
    }

    return 1;
}

int db_add_book(Database *db, Book *book) {
    const char *sql =
        "INSERT INTO books (title, author, open_library_id, isbn, status, type, rating, comments, cover_url, series, series_index) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    sqlite3_bind_text(stmt, 1, book->title, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, book->author, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, book->open_library_id, -1, SQLITE_TRANSIENT);

    if (book->isbn) sqlite3_bind_text(stmt, 4, book->isbn, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(stmt, 4);

    sqlite3_bind_text(stmt, 5, book_status_to_string(book->status), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, book_type_to_string(book->type), -1, SQLITE_TRANSIENT);

    if (book->rating) sqlite3_bind_int(stmt, 7, *book->rating);
    else sqlite3_bind_null(stmt, 7);

    if (book->comments) sqlite3_bind_text(stmt, 8, book->comments, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(stmt, 8);

    if (book->cover_url) sqlite3_bind_text(stmt, 9, book->cover_url, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(stmt, 9);

    if (book->series) sqlite3_bind_text(stmt, 10, book->series, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(stmt, 10);

    if (book->series_index) sqlite3_bind_int(stmt, 11, *book->series_index);
    else sqlite3_bind_null(stmt, 11);

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) {
        fprintf(stderr, "Execution failed: %s\n", sqlite3_errmsg(db->conn));
        sqlite3_finalize(stmt);
        return 0;
    }

    book->id = sqlite3_last_insert_rowid(db->conn);
    sqlite3_finalize(stmt);
    return 1;
}

static Book* book_from_row(sqlite3_stmt *stmt) {
    Book *book = book_new();

    book->id = sqlite3_column_int64(stmt, 0);
    book->title = strdup((const char*)sqlite3_column_text(stmt, 1));
    book->author = strdup((const char*)sqlite3_column_text(stmt, 2));
    book->open_library_id = strdup((const char*)sqlite3_column_text(stmt, 3));

    if (sqlite3_column_type(stmt, 4) != SQLITE_NULL)
        book->isbn = strdup((const char*)sqlite3_column_text(stmt, 4));

    book->status = book_status_from_string((const char*)sqlite3_column_text(stmt, 5));
    book->type = book_type_from_string((const char*)sqlite3_column_text(stmt, 6));

    if (sqlite3_column_type(stmt, 7) != SQLITE_NULL) {
        book->rating = malloc(sizeof(int));
        *book->rating = sqlite3_column_int(stmt, 7);
    }

    if (sqlite3_column_type(stmt, 8) != SQLITE_NULL)
        book->comments = strdup((const char*)sqlite3_column_text(stmt, 8));

    if (sqlite3_column_type(stmt, 9) != SQLITE_NULL)
        book->cover_url = strdup((const char*)sqlite3_column_text(stmt, 9));

    if (sqlite3_column_type(stmt, 10) != SQLITE_NULL)
        book->series = strdup((const char*)sqlite3_column_text(stmt, 10));

    if (sqlite3_column_type(stmt, 11) != SQLITE_NULL) {
        book->series_index = malloc(sizeof(int));
        *book->series_index = sqlite3_column_int(stmt, 11);
    }

    return book;
}

BookList* db_get_books(Database *db) {
    const char *sql = "SELECT * FROM books ORDER BY title;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return NULL;
    }

    BookList *list = malloc(sizeof(BookList));
    list->count = 0;
    list->books = NULL;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        list->books = realloc(list->books, sizeof(Book*) * (list->count + 1));
        list->books[list->count] = book_from_row(stmt);
        list->count++;
    }

    sqlite3_finalize(stmt);
    return list;
}

Book* db_get_book_by_id(Database *db, int64_t id) {
    const char *sql = "SELECT * FROM books WHERE id = ?;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return NULL;
    }

    sqlite3_bind_int64(stmt, 1, id);

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return NULL;
    }

    Book *book = book_from_row(stmt);
    sqlite3_finalize(stmt);
    return book;
}

Book* db_get_book_by_open_library_id(Database *db, const char *open_library_id) {
    const char *sql = "SELECT * FROM books WHERE open_library_id = ?;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return NULL;
    }

    sqlite3_bind_text(stmt, 1, open_library_id, -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return NULL;
    }

    Book *book = book_from_row(stmt);
    sqlite3_finalize(stmt);
    return book;
}

int db_update_book_status(Database *db, int64_t id, BookStatus status) {
    const char *sql = "UPDATE books SET status = ? WHERE id = ?;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    sqlite3_bind_text(stmt, 1, book_status_to_string(status), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, id);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "Update failed: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    return sqlite3_changes(db->conn) > 0;
}

int db_update_book_type(Database *db, int64_t id, BookType type) {
    const char *sql = "UPDATE books SET type = ? WHERE id = ?;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    sqlite3_bind_text(stmt, 1, book_type_to_string(type), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 2, id);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "Update failed: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    return sqlite3_changes(db->conn) > 0;
}

int db_update_book_details(Database *db, int64_t id, int *rating, const char *comments, const char *series, int *series_index) {
    const char *sql = "UPDATE books SET rating = ?, comments = ?, series = ?, series_index = ? WHERE id = ?;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    if (rating) sqlite3_bind_int(stmt, 1, *rating);
    else sqlite3_bind_null(stmt, 1);

    if (comments) sqlite3_bind_text(stmt, 2, comments, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(stmt, 2);

    if (series) sqlite3_bind_text(stmt, 3, series, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(stmt, 3);

    if (series_index) sqlite3_bind_int(stmt, 4, *series_index);
    else sqlite3_bind_null(stmt, 4);

    sqlite3_bind_int64(stmt, 5, id);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "Update failed: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    return sqlite3_changes(db->conn) > 0;
}

int db_delete_book(Database *db, int64_t id) {
    const char *sql = "DELETE FROM books WHERE id = ?;";

    sqlite3_stmt *stmt;
    int rc = sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Failed to prepare statement: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    sqlite3_bind_int64(stmt, 1, id);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "Delete failed: %s\n", sqlite3_errmsg(db->conn));
        return 0;
    }

    return sqlite3_changes(db->conn) > 0;
}

void book_list_free(BookList *list) {
    if (!list) return;
    for (int i = 0; i < list->count; i++) {
        book_free(list->books[i]);
    }
    free(list->books);
    free(list);
}
