#define _POSIX_C_SOURCE 200809L
#include "model.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

Book* book_new(void) {
    Book *book = calloc(1, sizeof(Book));
    return book;
}

void book_free(Book *book) {
    if (!book) return;

    free(book->title);
    free(book->author);
    free(book->open_library_id);
    free(book->isbn);
    free(book->rating);
    free(book->comments);
    free(book->cover_url);
    free(book->series);
    free(book->series_index);
    free(book);
}

int book_validate(const Book *book, ValidationError *error) {
    if (!book->title || strlen(book->title) == 0) {
        if (error) {
            error->field = strdup("title");
            error->message = strdup("title is required");
        }
        return 0;
    }

    if (!book->author || strlen(book->author) == 0) {
        if (error) {
            error->field = strdup("author");
            error->message = strdup("author is required");
        }
        return 0;
    }

    if (!book->open_library_id || strlen(book->open_library_id) == 0) {
        if (error) {
            error->field = strdup("open_library_id");
            error->message = strdup("open_library_id is required");
        }
        return 0;
    }

    if (book->rating && (*book->rating < 1 || *book->rating > 10)) {
        if (error) {
            error->field = strdup("rating");
            error->message = strdup("rating must be between 1 and 10");
        }
        return 0;
    }

    return 1;
}

const char* book_status_to_string(BookStatus status) {
    switch (status) {
        case STATUS_WANT_TO_READ: return "Want to Read";
        case STATUS_CURRENTLY_READING: return "Currently Reading";
        case STATUS_READ: return "Read";
        default: return "Want to Read";
    }
}

BookStatus book_status_from_string(const char *str) {
    if (strcmp(str, "Currently Reading") == 0) return STATUS_CURRENTLY_READING;
    if (strcmp(str, "Read") == 0) return STATUS_READ;
    return STATUS_WANT_TO_READ;
}

const char* book_type_to_string(BookType type) {
    switch (type) {
        case TYPE_AUDIOBOOK: return "audiobook";
        default: return "book";
    }
}

BookType book_type_from_string(const char *str) {
    if (strcmp(str, "audiobook") == 0) return TYPE_AUDIOBOOK;
    return TYPE_BOOK;
}
