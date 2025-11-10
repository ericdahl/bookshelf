#ifndef JSON_H
#define JSON_H

#include "model.h"
#include "db.h"

/* JSON serialization/deserialization */
char* book_to_json(const Book *book);
char* book_list_to_json(const BookList *list);
Book* book_from_json(const char *json);
char* json_error(const char *message);
char* json_success(const char *message);

/* JSON parsing helpers */
char* json_get_string(const char *json, const char *key);
int* json_get_int(const char *json, const char *key);
int json_has_key(const char *json, const char *key);

/* URL encoding/decoding */
char* url_decode(const char *str);
char* url_encode(const char *str);

#endif /* JSON_H */
