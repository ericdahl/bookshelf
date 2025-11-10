#ifndef DB_H
#define DB_H

#include "model.h"
#include <sqlite3.h>

/* Database structure */
typedef struct {
    sqlite3 *conn;
    char *db_path;
} Database;

/* Book list structure */
typedef struct {
    Book **books;
    int count;
} BookList;

/* Function prototypes */
Database* db_init(const char *db_path);
void db_close(Database *db);
int db_create_schema(Database *db);

/* CRUD operations */
int db_add_book(Database *db, Book *book);
BookList* db_get_books(Database *db);
Book* db_get_book_by_id(Database *db, int64_t id);
int db_update_book_status(Database *db, int64_t id, BookStatus status);
int db_update_book_type(Database *db, int64_t id, BookType type);
int db_update_book_details(Database *db, int64_t id, int *rating, const char *comments, const char *series, int *series_index);
int db_delete_book(Database *db, int64_t id);
Book* db_get_book_by_open_library_id(Database *db, const char *open_library_id);

/* Helper functions */
void book_list_free(BookList *list);

#endif /* DB_H */
