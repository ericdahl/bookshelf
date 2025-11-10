# Bookshelf C Backend

This is a plain C rewrite of the Golang backend for the Bookshelf application, with minimal dependencies.

## Dependencies

The C backend has only essential dependencies:

- **SQLite3** - Embedded database (libsqlite3-dev)
- **POSIX sockets** - For HTTP server and client (standard on Linux/Unix)
- **Standard C library** - C11 standard

## Building

To build the server:

```bash
make
```

This will create the executable at `bin/bookshelf-server`.

## Running

To run the server:

```bash
make run
```

Or manually:

```bash
./bin/bookshelf-server --port 8080 --db-file ./bookshelf.db --web-dir ./web
```

### Command-line Options

- `--port PORT` - HTTP server port (default: 8080)
- `--db-file FILE` - SQLite database path (default: ./bookshelf.db)
- `--web-dir DIR` - Static web assets directory (default: ./web)
- `--verbose` - Enable verbose logging
- `--help` - Show help message

## Architecture

The C backend implements the same REST API as the Go version:

### API Endpoints

- `GET /api/books` - Get all books
- `POST /api/books` - Add a new book
- `PUT /api/books/{id}` - Update book status
- `PUT /api/books/{id}/type` - Update book type
- `PUT /api/books/{id}/details` - Update book details (rating, comments, series)
- `DELETE /api/books/{id}` - Delete a book
- `GET /api/search?q={query}` - Search Open Library API

### Code Structure

```
c_backend/
├── include/          # Header files
│   ├── model.h       # Data structures (Book, BookStatus, BookType)
│   ├── db.h          # Database operations
│   ├── json.h        # JSON parsing/serialization
│   ├── http.h        # HTTP server
│   ├── http_client.h # HTTP client for Open Library API
│   └── handlers.h    # API route handlers
├── src/              # Implementation files
│   ├── model.c
│   ├── db.c
│   ├── json.c
│   ├── http.c
│   ├── http_client.c
│   ├── handlers.c
│   └── main.c        # Entry point
├── Makefile          # Build system
└── README.md         # This file
```

## Features

- ✅ REST API compatible with the Go version
- ✅ SQLite database with same schema
- ✅ JSON request/response handling
- ✅ Open Library API integration
- ✅ Static file serving for frontend
- ✅ SPA routing support
- ✅ No external dependencies (except SQLite)
- ✅ Clean, modular architecture

## Differences from Go Version

1. **No third-party web framework** - Custom HTTP server using raw sockets
2. **Manual memory management** - All allocations are properly freed
3. **Simple JSON parsing** - Custom lightweight JSON parser instead of encoding/json
4. **No middleware chain** - Direct handler functions
5. **Basic logging** - Simple printf-based logging instead of structured logging

## Installation

To install system-wide:

```bash
sudo make install
```

To uninstall:

```bash
sudo make uninstall
```

## Cleaning

To remove build artifacts:

```bash
make clean
```

## Compatibility

The C backend is fully compatible with the existing frontend. Simply run the C server instead of the Go server:

```bash
cd c_backend
make run
```

Then open http://localhost:8080 in your browser.
