#ifndef MODEL_H
#define MODEL_H

#include <stdint.h>

/* Book status enum */
typedef enum {
    STATUS_WANT_TO_READ,
    STATUS_CURRENTLY_READING,
    STATUS_READ
} BookStatus;

/* Book type enum */
typedef enum {
    TYPE_BOOK,
    TYPE_AUDIOBOOK
} BookType;

/* Book structure */
typedef struct {
    int64_t id;
    char *title;
    char *author;
    char *open_library_id;
    char *isbn;              /* nullable */
    BookStatus status;
    BookType type;
    int *rating;             /* nullable, 1-10 */
    char *comments;          /* nullable */
    char *cover_url;         /* nullable */
    char *series;            /* nullable */
    int *series_index;       /* nullable */
} Book;

/* Validation errors */
typedef struct {
    char *field;
    char *message;
} ValidationError;

/* Function prototypes */
Book* book_new(void);
void book_free(Book *book);
int book_validate(const Book *book, ValidationError *error);
const char* book_status_to_string(BookStatus status);
BookStatus book_status_from_string(const char *str);
const char* book_type_to_string(BookType type);
BookType book_type_from_string(const char *str);

#endif /* MODEL_H */
