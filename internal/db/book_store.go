package db

import (
	"database/sql"
	"fmt"
	"log/slog"

	"github.com/ericdahl/bookshelf/internal/model"
)

// BookStore defines the interface for database operations on books.
type BookStore interface {
	AddBook(book *model.Book) (int64, error)
	GetBooks() ([]model.Book, error)
	GetBookByID(id int64) (*model.Book, error)
	UpdateBookStatus(id int64, status model.BookStatus) error
	UpdateBookType(id int64, bookType model.BookType) error
	UpdateBookDetails(id int64, rating *int, comments *string, series *string, seriesIndex *int) error
	DeleteBook(id int64) error
}

// SQLiteBookStore implements the BookStore interface using SQLite.
type SQLiteBookStore struct {
	DB *sql.DB
}

// NewSQLiteBookStore creates a new SQLiteBookStore.
func NewSQLiteBookStore(db *sql.DB) *SQLiteBookStore {
	return &SQLiteBookStore{DB: db}
}

// AddBook inserts a new book into the database with normalized author and series relationships.
// It sets the book's ID after successful insertion.
func (s *SQLiteBookStore) AddBook(book *model.Book) (int64, error) {
	// Default status if not provided
	if book.Status == "" {
		book.Status = model.StatusWantToRead
	} else if !book.Status.IsValid() {
		return 0, fmt.Errorf("invalid status: %s", book.Status)
	}

	if err := book.Validate(); err != nil {
		return 0, fmt.Errorf("validation failed: %w", err)
	}

	// Begin transaction
	tx, err := s.DB.Begin()
	if err != nil {
		return 0, fmt.Errorf("failed to begin transaction: %w", err)
	}
	defer tx.Rollback()

	// Handle series if provided
	var seriesID sql.NullInt64
	if book.Series != nil && book.Series.Name != "" {
		// Insert or get series
		_, err := tx.Exec(`INSERT OR IGNORE INTO series (name) VALUES (?)`, book.Series.Name)
		if err != nil {
			return 0, fmt.Errorf("failed to insert series: %w", err)
		}

		var sid int64
		err = tx.QueryRow(`SELECT id FROM series WHERE name = ?`, book.Series.Name).Scan(&sid)
		if err != nil {
			return 0, fmt.Errorf("failed to get series ID: %w", err)
		}
		seriesID.Int64 = sid
		seriesID.Valid = true
	}

	// Insert book
	query := `
        INSERT INTO books (title, open_library_id, isbn, status, type, rating, comments, cover_url, series_id, series_index)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    `
	slog.Info("SQL: Executing AddBook query",
		"title", book.Title,
		"openLibraryID", book.OpenLibraryID,
		"isbn", book.ISBN,
		"status", book.Status,
		"type", book.Type,
		"rating", book.Rating,
		"comments", book.Comments,
		"coverURL", book.CoverURL,
		"seriesID", seriesID,
		"seriesIndex", book.SeriesIndex)

	res, err := tx.Exec(query, book.Title, book.OpenLibraryID, book.ISBN, book.Status, book.Type, book.Rating, book.Comments, book.CoverURL, seriesID, book.SeriesIndex)
	if err != nil {
		slog.Error("SQL Error: Executing AddBook statement failed", "error", err)
		return 0, fmt.Errorf("failed to execute insert statement: %w", err)
	}

	id, err := res.LastInsertId()
	if err != nil {
		slog.Error("SQL Error: Failed to get last insert ID", "error", err)
		return 0, fmt.Errorf("failed to retrieve last insert ID: %w", err)
	}

	// Insert authors
	for order, author := range book.Authors {
		// Insert or get author
		_, err := tx.Exec(`INSERT OR IGNORE INTO authors (name) VALUES (?)`, author.Name)
		if err != nil {
			return 0, fmt.Errorf("failed to insert author: %w", err)
		}

		var authorID int64
		err = tx.QueryRow(`SELECT id FROM authors WHERE name = ?`, author.Name).Scan(&authorID)
		if err != nil {
			return 0, fmt.Errorf("failed to get author ID: %w", err)
		}

		// Insert book-author relationship
		_, err = tx.Exec(`INSERT INTO book_authors (book_id, author_id, author_order) VALUES (?, ?, ?)`, id, authorID, order)
		if err != nil {
			return 0, fmt.Errorf("failed to insert book-author relationship: %w", err)
		}
	}

	// Commit transaction
	if err := tx.Commit(); err != nil {
		return 0, fmt.Errorf("failed to commit transaction: %w", err)
	}

	book.ID = id
	slog.Info("SQL: Successfully added book", "id", id)
	return id, nil
}

// GetBooks retrieves all books from the database with their authors and series.
func (s *SQLiteBookStore) GetBooks() ([]model.Book, error) {
	query := `
		SELECT b.id, b.title, b.open_library_id, b.isbn, b.status, b.type,
		       b.rating, b.comments, b.cover_url, b.series_id, b.series_index,
		       b.created_at, b.updated_at,
		       s.id, s.name, s.created_at, s.updated_at
		FROM books b
		LEFT JOIN series s ON b.series_id = s.id
		ORDER BY b.title;
	`
	slog.Info("SQL: Executing GetBooks query")

	rows, err := s.DB.Query(query)
	if err != nil {
		slog.Error("SQL Error: Executing GetBooks query failed", "error", err)
		return nil, fmt.Errorf("failed to query books: %w", err)
	}
	defer rows.Close()

	bookMap := make(map[int64]*model.Book)
	var bookIDs []int64

	for rows.Next() {
		var book model.Book
		var rating sql.NullInt64
		var comments sql.NullString
		var coverURL sql.NullString
		var isbn sql.NullString
		var seriesID sql.NullInt64
		var seriesIndex sql.NullInt64
		var bookType sql.NullString
		var createdAt, updatedAt sql.NullTime

		var sID sql.NullInt64
		var sName sql.NullString
		var sCreatedAt, sUpdatedAt sql.NullTime

		if err := rows.Scan(&book.ID, &book.Title, &book.OpenLibraryID, &isbn,
			&book.Status, &bookType, &rating, &comments, &coverURL, &seriesID, &seriesIndex,
			&createdAt, &updatedAt,
			&sID, &sName, &sCreatedAt, &sUpdatedAt); err != nil {
			slog.Error("SQL Error: Scanning book row failed", "error", err)
			return nil, fmt.Errorf("failed to scan book row: %w", err)
		}

		// Set type, defaulting to "book" if NULL or invalid
		if bookType.Valid {
			book.Type = model.BookType(bookType.String)
		}
		if !book.Type.IsValid() {
			book.Type = model.TypeBook
		}

		// Convert sql.Null types
		if isbn.Valid {
			book.ISBN = isbn.String
		}
		if rating.Valid {
			r := int(rating.Int64)
			book.Rating = &r
		}
		if comments.Valid {
			book.Comments = &comments.String
		}
		if coverURL.Valid {
			book.CoverURL = &coverURL.String
		}
		if seriesIndex.Valid {
			si := int(seriesIndex.Int64)
			book.SeriesIndex = &si
		}
		if createdAt.Valid {
			book.CreatedAt = createdAt.Time
		}
		if updatedAt.Valid {
			book.UpdatedAt = updatedAt.Time
		}

		// Handle series
		if sID.Valid && sName.Valid {
			series := &model.Series{
				ID:   sID.Int64,
				Name: sName.String,
			}
			if sCreatedAt.Valid {
				series.CreatedAt = sCreatedAt.Time
			}
			if sUpdatedAt.Valid {
				series.UpdatedAt = sUpdatedAt.Time
			}
			book.Series = series
			book.SeriesName = sName.String
		}

		bookMap[book.ID] = &book
		bookIDs = append(bookIDs, book.ID)
	}

	if err = rows.Err(); err != nil {
		slog.Error("SQL Error: Error during row iteration", "error", err)
		return nil, fmt.Errorf("error iterating book rows: %w", err)
	}

	// Fetch authors for all books
	if len(bookIDs) > 0 {
		if err := s.loadAuthorsForBooks(bookMap); err != nil {
			return nil, err
		}
	}

	// Convert map to slice
	books := make([]model.Book, 0, len(bookIDs))
	for _, id := range bookIDs {
		book := bookMap[id]
		// Populate AuthorNames for backward compatibility
		authorNames := make([]string, len(book.Authors))
		for i, author := range book.Authors {
			authorNames[i] = author.Name
		}
		book.AuthorNames = joinStrings(authorNames, ", ")
		books = append(books, *book)
	}

	slog.Info("SQL: Retrieved books", "count", len(books))
	return books, nil
}

// GetBookByID retrieves a single book by its ID with authors and series.
func (s *SQLiteBookStore) GetBookByID(id int64) (*model.Book, error) {
	query := `
		SELECT b.id, b.title, b.open_library_id, b.isbn, b.status, b.type,
		       b.rating, b.comments, b.cover_url, b.series_id, b.series_index,
		       b.created_at, b.updated_at,
		       s.id, s.name, s.created_at, s.updated_at
		FROM books b
		LEFT JOIN series s ON b.series_id = s.id
		WHERE b.id = ?;
	`
	slog.Info("SQL: Executing GetBookByID query", "id", id)

	row := s.DB.QueryRow(query, id)

	var book model.Book
	var rating sql.NullInt64
	var comments sql.NullString
	var coverURL sql.NullString
	var isbn sql.NullString
	var seriesID sql.NullInt64
	var seriesIndex sql.NullInt64
	var bookType sql.NullString
	var createdAt, updatedAt sql.NullTime

	var sID sql.NullInt64
	var sName sql.NullString
	var sCreatedAt, sUpdatedAt sql.NullTime

	err := row.Scan(&book.ID, &book.Title, &book.OpenLibraryID, &isbn,
		&book.Status, &bookType, &rating, &comments, &coverURL, &seriesID, &seriesIndex,
		&createdAt, &updatedAt,
		&sID, &sName, &sCreatedAt, &sUpdatedAt)
	if err != nil {
		if err == sql.ErrNoRows {
			slog.Info("SQL: No book found", "id", id)
			return nil, fmt.Errorf("book with ID %d not found", id)
		}
		slog.Error("SQL Error: Scanning book row failed", "id", id, "error", err)
		return nil, fmt.Errorf("failed to scan book row for ID %d: %w", id, err)
	}

	// Set type, defaulting to "book" if NULL or invalid
	if bookType.Valid {
		book.Type = model.BookType(bookType.String)
	}
	if !book.Type.IsValid() {
		book.Type = model.TypeBook
	}

	// Convert sql.Null types
	if isbn.Valid {
		book.ISBN = isbn.String
	}
	if rating.Valid {
		r := int(rating.Int64)
		book.Rating = &r
	}
	if comments.Valid {
		book.Comments = &comments.String
	}
	if coverURL.Valid {
		book.CoverURL = &coverURL.String
	}
	if seriesIndex.Valid {
		si := int(seriesIndex.Int64)
		book.SeriesIndex = &si
	}
	if createdAt.Valid {
		book.CreatedAt = createdAt.Time
	}
	if updatedAt.Valid {
		book.UpdatedAt = updatedAt.Time
	}

	// Handle series
	if sID.Valid && sName.Valid {
		series := &model.Series{
			ID:   sID.Int64,
			Name: sName.String,
		}
		if sCreatedAt.Valid {
			series.CreatedAt = sCreatedAt.Time
		}
		if sUpdatedAt.Valid {
			series.UpdatedAt = sUpdatedAt.Time
		}
		book.Series = series
		book.SeriesName = sName.String
	}

	// Load authors
	bookMap := map[int64]*model.Book{book.ID: &book}
	if err := s.loadAuthorsForBooks(bookMap); err != nil {
		return nil, err
	}

	// Populate AuthorNames for backward compatibility
	authorNames := make([]string, len(book.Authors))
	for i, author := range book.Authors {
		authorNames[i] = author.Name
	}
	book.AuthorNames = joinStrings(authorNames, ", ")

	slog.Info("SQL: Retrieved book", "id", id)
	return &book, nil
}

// UpdateBookStatus updates the status of a specific book.
func (s *SQLiteBookStore) UpdateBookStatus(id int64, status model.BookStatus) error {
	if !status.IsValid() {
		return fmt.Errorf("invalid status provided: %s", status)
	}

	query := `UPDATE books SET status = ?, updated_at = CURRENT_TIMESTAMP WHERE id = ?;`
	slog.Info("SQL: Executing UpdateBookStatus query", "status", status, "id", id)

	stmt, err := s.DB.Prepare(query)
	if err != nil {
		slog.Error("SQL Error: Preparing UpdateBookStatus statement failed", "error", err)
		return fmt.Errorf("failed to prepare update status statement: %w", err)
	}
	defer stmt.Close()

	res, err := stmt.Exec(status, id)
	if err != nil {
		slog.Error("SQL Error: Executing UpdateBookStatus statement failed", "error", err)
		return fmt.Errorf("failed to execute update status statement: %w", err)
	}

	rowsAffected, err := res.RowsAffected()
	if err != nil {
		slog.Error("SQL Error: Failed to get rows affected for UpdateBookStatus", "error", err)
		return fmt.Errorf("failed to get rows affected: %w", err)
	}

	if rowsAffected == 0 {
		slog.Info("SQL: No book found to update status", "id", id)
		return fmt.Errorf("book with ID %d not found", id)
	}

	slog.Info("SQL: Successfully updated status for book", "id", id)
	return nil
}

// UpdateBookType updates the type of a specific book.
func (s *SQLiteBookStore) UpdateBookType(id int64, bookType model.BookType) error {
	if !bookType.IsValid() {
		return fmt.Errorf("invalid book type provided: %s", bookType)
	}

	query := `UPDATE books SET type = ?, updated_at = CURRENT_TIMESTAMP WHERE id = ?;`
	slog.Info("SQL: Executing UpdateBookType query", "type", bookType, "id", id)

	stmt, err := s.DB.Prepare(query)
	if err != nil {
		slog.Error("SQL Error: Preparing UpdateBookType statement failed", "error", err)
		return fmt.Errorf("failed to prepare update type statement: %w", err)
	}
	defer stmt.Close()

	res, err := stmt.Exec(bookType, id)
	if err != nil {
		slog.Error("SQL Error: Executing UpdateBookType statement failed", "error", err)
		return fmt.Errorf("failed to execute update type statement: %w", err)
	}

	rowsAffected, err := res.RowsAffected()
	if err != nil {
		slog.Error("SQL Error: Failed to get rows affected for UpdateBookType", "error", err)
		return fmt.Errorf("failed to get rows affected: %w", err)
	}

	if rowsAffected == 0 {
		slog.Info("SQL: No book found to update type", "id", id)
		return fmt.Errorf("book with ID %d not found", id)
	}

	slog.Info("SQL: Successfully updated type for book", "id", id)
	return nil
}

// UpdateBookDetails updates the rating, comments, series info of a specific book.
// It handles NULL values correctly and manages series relationships.
func (s *SQLiteBookStore) UpdateBookDetails(id int64, rating *int, comments *string, series *string, seriesIndex *int) error {
	// Validate rating if provided
	if rating != nil && (*rating < 1 || *rating > 10) {
		return fmt.Errorf("rating must be between 1 and 10")
	}

	// Begin transaction
	tx, err := s.DB.Begin()
	if err != nil {
		return fmt.Errorf("failed to begin transaction: %w", err)
	}
	defer tx.Rollback()

	// Handle series - convert series name to series_id
	var seriesID sql.NullInt64
	if series != nil && *series != "" {
		// Insert or get series
		_, err := tx.Exec(`INSERT OR IGNORE INTO series (name) VALUES (?)`, *series)
		if err != nil {
			return fmt.Errorf("failed to insert series: %w", err)
		}

		var sid int64
		err = tx.QueryRow(`SELECT id FROM series WHERE name = ?`, *series).Scan(&sid)
		if err != nil {
			return fmt.Errorf("failed to get series ID: %w", err)
		}
		seriesID.Int64 = sid
		seriesID.Valid = true
	}

	query := `UPDATE books SET rating = ?, comments = ?, series_id = ?, series_index = ?, updated_at = CURRENT_TIMESTAMP WHERE id = ?;`
	slog.Info("SQL: Executing UpdateBookDetails query", "rating", rating, "comments", comments, "seriesID", seriesID, "seriesIndex", seriesIndex, "id", id)

	// Handle potential nil values for parameters when passing to Exec
	var sqlRating interface{}
	if rating != nil {
		sqlRating = *rating
	} else {
		sqlRating = nil
	}

	var sqlComments interface{}
	if comments != nil {
		sqlComments = *comments
	} else {
		sqlComments = nil
	}

	var sqlSeriesIndex interface{}
	if seriesIndex != nil {
		sqlSeriesIndex = *seriesIndex
	} else {
		sqlSeriesIndex = nil
	}

	res, err := tx.Exec(query, sqlRating, sqlComments, seriesID, sqlSeriesIndex, id)
	if err != nil {
		slog.Error("SQL Error: Executing UpdateBookDetails statement failed", "error", err)
		return fmt.Errorf("failed to execute update details statement: %w", err)
	}

	rowsAffected, err := res.RowsAffected()
	if err != nil {
		slog.Error("SQL Error: Failed to get rows affected for UpdateBookDetails", "error", err)
		return fmt.Errorf("failed to get rows affected: %w", err)
	}

	if rowsAffected == 0 {
		slog.Info("SQL: No book found to update details", "id", id)
		return fmt.Errorf("book with ID %d not found", id)
	}

	// Commit transaction
	if err := tx.Commit(); err != nil {
		return fmt.Errorf("failed to commit transaction: %w", err)
	}

	slog.Info("SQL: Successfully updated details for book", "id", id)
	return nil
}

// DeleteBook removes a book from the database by its ID.
// The CASCADE constraint will automatically delete related book_authors entries.
func (s *SQLiteBookStore) DeleteBook(id int64) error {
	query := `DELETE FROM books WHERE id = ?;`

	result, err := s.DB.Exec(query, id)
	if err != nil {
		return fmt.Errorf("failed to delete book: %w", err)
	}

	rowsAffected, err := result.RowsAffected()
	if err != nil {
		return fmt.Errorf("failed to get rows affected: %w", err)
	}

	if rowsAffected == 0 {
		return fmt.Errorf("book with ID %d not found", id)
	}

	return nil
}

// loadAuthorsForBooks loads authors for a map of books using the book_authors junction table.
func (s *SQLiteBookStore) loadAuthorsForBooks(bookMap map[int64]*model.Book) error {
	if len(bookMap) == 0 {
		return nil
	}

	// Build list of book IDs for query
	bookIDs := make([]int64, 0, len(bookMap))
	for id := range bookMap {
		bookIDs = append(bookIDs, id)
	}

	// Query authors for all books
	query := `
		SELECT ba.book_id, ba.author_order, a.id, a.name, a.created_at, a.updated_at
		FROM book_authors ba
		JOIN authors a ON ba.author_id = a.id
		WHERE ba.book_id IN (` + buildPlaceholders(len(bookIDs)) + `)
		ORDER BY ba.book_id, ba.author_order
	`

	args := make([]interface{}, len(bookIDs))
	for i, id := range bookIDs {
		args[i] = id
	}

	rows, err := s.DB.Query(query, args...)
	if err != nil {
		return fmt.Errorf("failed to query authors: %w", err)
	}
	defer rows.Close()

	for rows.Next() {
		var bookID int64
		var authorOrder int
		var author model.Author
		var createdAt, updatedAt sql.NullTime

		if err := rows.Scan(&bookID, &authorOrder, &author.ID, &author.Name, &createdAt, &updatedAt); err != nil {
			return fmt.Errorf("failed to scan author: %w", err)
		}

		if createdAt.Valid {
			author.CreatedAt = createdAt.Time
		}
		if updatedAt.Valid {
			author.UpdatedAt = updatedAt.Time
		}

		if book, exists := bookMap[bookID]; exists {
			book.Authors = append(book.Authors, author)
		}
	}

	return rows.Err()
}

// buildPlaceholders builds a string of SQL placeholders (?, ?, ?)
func buildPlaceholders(count int) string {
	if count == 0 {
		return ""
	}
	placeholders := "?"
	for i := 1; i < count; i++ {
		placeholders += ", ?"
	}
	return placeholders
}

// joinStrings joins a slice of strings with a separator
func joinStrings(strs []string, sep string) string {
	if len(strs) == 0 {
		return ""
	}
	result := strs[0]
	for i := 1; i < len(strs); i++ {
		result += sep + strs[i]
	}
	return result
}
