package db

import (
	"database/sql"
	"fmt"
	"log/slog"
	"os"
	"path/filepath"

	_ "github.com/mattn/go-sqlite3" // SQLite driver
)

// InitDB initializes the SQLite database connection and creates the necessary tables if they don't exist.
func InitDB(dataSourceName string) (*sql.DB, error) {
	// Ensure the directory for the database file exists
	dir := filepath.Dir(dataSourceName)
	if _, err := os.Stat(dir); os.IsNotExist(err) {
		slog.Info("Creating database directory", "dir", dir)
		if err := os.MkdirAll(dir, 0755); err != nil {
			return nil, fmt.Errorf("failed to create database directory %s: %w", dir, err)
		}
	} else if err != nil {
		return nil, fmt.Errorf("failed to check database directory %s: %w", dir, err)
	}


	slog.Info("Initializing database connection", "dataSourceName", dataSourceName)
	db, err := sql.Open("sqlite3", dataSourceName+"?_foreign_keys=on") // Enable foreign key support if needed later
	if err != nil {
		return nil, fmt.Errorf("failed to open database: %w", err)
	}

	// Check the connection
	if err = db.Ping(); err != nil {
		db.Close()
		return nil, fmt.Errorf("failed to connect to database: %w", err)
	}

	slog.Info("Database connection successful")

	// Create tables if they don't exist
	if err = CreateSchema(db); err != nil {
		db.Close()
		return nil, fmt.Errorf("failed to create database schema: %w", err)
	}

	slog.Info("Database schema verified/created")
	return db, nil
}

// CreateSchema defines and executes the SQL statements to create the database tables.
// Exported for testing purposes.
func CreateSchema(db *sql.DB) error {
	// Create normalized schema with separate tables for authors and series
	schema := `
    -- Authors table
    CREATE TABLE IF NOT EXISTS authors (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        name TEXT NOT NULL UNIQUE,
        created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
        updated_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
    );

    -- Series table
    CREATE TABLE IF NOT EXISTS series (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        name TEXT NOT NULL UNIQUE,
        created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
        updated_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
    );

    -- Books table (normalized - removed author and series text fields)
    CREATE TABLE IF NOT EXISTS books (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        title TEXT NOT NULL,
        open_library_id TEXT NOT NULL UNIQUE,
        isbn TEXT,
        status TEXT NOT NULL CHECK(status IN ('Want to Read', 'Currently Reading', 'Read')),
        type TEXT NOT NULL DEFAULT 'book' CHECK(type IN ('book', 'audiobook')),
        rating INTEGER CHECK(rating IS NULL OR (rating >= 1 AND rating <= 10)),
        comments TEXT,
        cover_url TEXT,
        series_id INTEGER,
        series_index INTEGER,
        created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
        updated_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
        FOREIGN KEY (series_id) REFERENCES series(id) ON DELETE SET NULL
    );

    -- Book-Authors junction table (many-to-many relationship)
    CREATE TABLE IF NOT EXISTS book_authors (
        book_id INTEGER NOT NULL,
        author_id INTEGER NOT NULL,
        author_order INTEGER NOT NULL DEFAULT 0,
        PRIMARY KEY (book_id, author_id),
        FOREIGN KEY (book_id) REFERENCES books(id) ON DELETE CASCADE,
        FOREIGN KEY (author_id) REFERENCES authors(id) ON DELETE CASCADE
    );

    -- Create indices for better query performance
    CREATE INDEX IF NOT EXISTS idx_book_authors_book_id ON book_authors(book_id);
    CREATE INDEX IF NOT EXISTS idx_book_authors_author_id ON book_authors(author_id);
    CREATE INDEX IF NOT EXISTS idx_books_series_id ON books(series_id);
    CREATE INDEX IF NOT EXISTS idx_books_status ON books(status);
    `
	slog.Info("Executing schema creation SQL")
	_, err := db.Exec(schema)
	if err != nil {
		slog.Error("Error executing schema SQL", "error", err)
		return fmt.Errorf("failed to execute schema creation: %w", err)
	}
	slog.Info("Schema execution successful")

	// Migrate existing data if needed
	if err := migrateExistingData(db); err != nil {
		slog.Error("Error migrating existing data", "error", err)
		return fmt.Errorf("failed to migrate existing data: %w", err)
	}

	return nil
}

// migrateExistingData migrates data from the old schema to the new normalized schema.
// This function checks if migration is needed by looking for the old 'author' column.
func migrateExistingData(db *sql.DB) error {
	slog.Info("Checking if data migration is needed")

	// Check if the old schema exists (books table has 'author' column)
	var hasOldSchema bool
	row := db.QueryRow(`
		SELECT COUNT(*) FROM pragma_table_info('books')
		WHERE name = 'author';
	`)
	var count int
	if err := row.Scan(&count); err != nil {
		return fmt.Errorf("failed to check schema version: %w", err)
	}
	hasOldSchema = count > 0

	if !hasOldSchema {
		slog.Info("No migration needed - schema is already normalized")
		return nil
	}

	slog.Info("Old schema detected - migrating data to normalized schema")

	// Begin transaction for migration
	tx, err := db.Begin()
	if err != nil {
		return fmt.Errorf("failed to begin migration transaction: %w", err)
	}
	defer tx.Rollback()

	// Get all existing books with old schema
	rows, err := tx.Query(`
		SELECT id, title, author, open_library_id, isbn, status, type,
		       rating, comments, cover_url, series, series_index
		FROM books
	`)
	if err != nil {
		return fmt.Errorf("failed to query existing books: %w", err)
	}
	defer rows.Close()

	type oldBook struct {
		id            int64
		title         string
		author        string
		openLibraryID string
		isbn          sql.NullString
		status        string
		bookType      string
		rating        sql.NullInt64
		comments      sql.NullString
		coverURL      sql.NullString
		series        sql.NullString
		seriesIndex   sql.NullInt64
	}

	var oldBooks []oldBook
	for rows.Next() {
		var b oldBook
		if err := rows.Scan(&b.id, &b.title, &b.author, &b.openLibraryID, &b.isbn,
			&b.status, &b.bookType, &b.rating, &b.comments, &b.coverURL,
			&b.series, &b.seriesIndex); err != nil {
			return fmt.Errorf("failed to scan old book: %w", err)
		}
		oldBooks = append(oldBooks, b)
	}
	rows.Close()

	if len(oldBooks) == 0 {
		slog.Info("No existing books to migrate")
	} else {
		slog.Info("Migrating existing books", "count", len(oldBooks))

		// Create temporary table with new schema
		if _, err := tx.Exec(`
			CREATE TABLE books_new (
				id INTEGER PRIMARY KEY AUTOINCREMENT,
				title TEXT NOT NULL,
				open_library_id TEXT NOT NULL UNIQUE,
				isbn TEXT,
				status TEXT NOT NULL CHECK(status IN ('Want to Read', 'Currently Reading', 'Read')),
				type TEXT NOT NULL DEFAULT 'book' CHECK(type IN ('book', 'audiobook')),
				rating INTEGER CHECK(rating IS NULL OR (rating >= 1 AND rating <= 10)),
				comments TEXT,
				cover_url TEXT,
				series_id INTEGER,
				series_index INTEGER,
				created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
				updated_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
				FOREIGN KEY (series_id) REFERENCES series(id) ON DELETE SET NULL
			);
		`); err != nil {
			return fmt.Errorf("failed to create new books table: %w", err)
		}

		// Migrate each book
		for _, book := range oldBooks {
			var seriesID sql.NullInt64

			// Handle series
			if book.series.Valid && book.series.String != "" {
				// Insert or get series ID
				res, err := tx.Exec(`
					INSERT OR IGNORE INTO series (name) VALUES (?)
				`, book.series.String)
				if err != nil {
					return fmt.Errorf("failed to insert series: %w", err)
				}

				// Get the series ID
				var sid int64
				err = tx.QueryRow(`SELECT id FROM series WHERE name = ?`, book.series.String).Scan(&sid)
				if err != nil {
					return fmt.Errorf("failed to get series ID: %w", err)
				}
				seriesID.Int64 = sid
				seriesID.Valid = true
			}

			// Insert book into new table
			res, err := tx.Exec(`
				INSERT INTO books_new (id, title, open_library_id, isbn, status, type,
				                       rating, comments, cover_url, series_id, series_index,
									   created_at, updated_at)
				VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)
			`, book.id, book.title, book.openLibraryID, book.isbn, book.status, book.bookType,
				book.rating, book.comments, book.coverURL, seriesID, book.seriesIndex)
			if err != nil {
				return fmt.Errorf("failed to insert book into new table: %w", err)
			}

			// Handle authors (split comma-separated string)
			authors := splitAuthors(book.author)
			for order, authorName := range authors {
				authorName = trimSpace(authorName)
				if authorName == "" {
					continue
				}

				// Insert or ignore author
				_, err := tx.Exec(`
					INSERT OR IGNORE INTO authors (name) VALUES (?)
				`, authorName)
				if err != nil {
					return fmt.Errorf("failed to insert author: %w", err)
				}

				// Get author ID
				var authorID int64
				err = tx.QueryRow(`SELECT id FROM authors WHERE name = ?`, authorName).Scan(&authorID)
				if err != nil {
					return fmt.Errorf("failed to get author ID: %w", err)
				}

				// Insert into book_authors junction table
				_, err = tx.Exec(`
					INSERT INTO book_authors (book_id, author_id, author_order)
					VALUES (?, ?, ?)
				`, book.id, authorID, order)
				if err != nil {
					return fmt.Errorf("failed to insert book_author relationship: %w", err)
				}
			}
		}

		// Drop old books table and rename new one
		if _, err := tx.Exec(`DROP TABLE books`); err != nil {
			return fmt.Errorf("failed to drop old books table: %w", err)
		}
		if _, err := tx.Exec(`ALTER TABLE books_new RENAME TO books`); err != nil {
			return fmt.Errorf("failed to rename new books table: %w", err)
		}

		// Recreate indices
		if _, err := tx.Exec(`
			CREATE INDEX IF NOT EXISTS idx_books_series_id ON books(series_id);
			CREATE INDEX IF NOT EXISTS idx_books_status ON books(status);
		`); err != nil {
			return fmt.Errorf("failed to recreate indices: %w", err)
		}

		slog.Info("Successfully migrated books", "count", len(oldBooks))
	}

	// Commit transaction
	if err := tx.Commit(); err != nil {
		return fmt.Errorf("failed to commit migration transaction: %w", err)
	}

	slog.Info("Data migration completed successfully")
	return nil
}

// splitAuthors splits a comma-separated author string into individual author names
func splitAuthors(authorStr string) []string {
	if authorStr == "" {
		return []string{}
	}

	parts := []string{}
	for _, part := range splitString(authorStr, ',') {
		trimmed := trimSpace(part)
		if trimmed != "" {
			parts = append(parts, trimmed)
		}
	}
	return parts
}

// splitString is a simple string split function
func splitString(s string, sep rune) []string {
	var parts []string
	var current []rune

	for _, r := range s {
		if r == sep {
			parts = append(parts, string(current))
			current = []rune{}
		} else {
			current = append(current, r)
		}
	}
	parts = append(parts, string(current))
	return parts
}

// trimSpace removes leading and trailing whitespace
func trimSpace(s string) string {
	start := 0
	end := len(s)

	// Trim leading space
	for start < end && isSpace(s[start]) {
		start++
	}

	// Trim trailing space
	for end > start && isSpace(s[end-1]) {
		end--
	}

	return s[start:end]
}

// isSpace checks if a byte is whitespace
func isSpace(b byte) bool {
	return b == ' ' || b == '\t' || b == '\n' || b == '\r'
}