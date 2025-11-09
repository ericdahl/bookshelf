package db

import (
	"database/sql"
	"fmt"
	"log/slog"
	"os"
	"path/filepath"

	_ "github.com/marcboeker/go-duckdb" // DuckDB driver
)

// InitDB initializes the DuckDB database connection and creates the necessary tables if they don't exist.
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
	db, err := sql.Open("duckdb", dataSourceName)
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
	// Use TEXT for status, INTEGER for rating (nullable), TEXT for comments (nullable)
	// Use TEXT for OpenLibraryID and ISBN
	// Add UNIQUE constraint on OpenLibraryID to prevent duplicates? Or handle in application logic.
	schema := `
    CREATE SEQUENCE IF NOT EXISTS books_id_seq START 1;
    CREATE TABLE IF NOT EXISTS books (
        id INTEGER PRIMARY KEY DEFAULT nextval('books_id_seq'),
        title VARCHAR NOT NULL,
        author VARCHAR NOT NULL,
        open_library_id VARCHAR NOT NULL UNIQUE,
        isbn VARCHAR,
        status VARCHAR NOT NULL CHECK(status IN ('Want to Read', 'Currently Reading', 'Read')),
        type VARCHAR NOT NULL DEFAULT 'book' CHECK(type IN ('book', 'audiobook')),
        rating INTEGER CHECK(rating IS NULL OR (rating >= 1 AND rating <= 10)),
        comments VARCHAR,
        cover_url VARCHAR,
        series VARCHAR,
        series_index INTEGER
    );
    `
	slog.Info("Executing schema creation SQL")
	_, err := db.Exec(schema)
	if err != nil {
		slog.Error("Error executing schema SQL", "error", err)
		return fmt.Errorf("failed to execute schema creation: %w", err)
	}
	slog.Info("Schema execution successful")
	return nil
}