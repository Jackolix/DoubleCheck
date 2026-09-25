// Package store is the database layer. It supports SQLite (single-tenant
// installs) and PostgreSQL (multi-tenant and larger installs) with one set of
// portable queries: `?` placeholders are rebound per driver, times are always
// passed in from Go as UTC, and case-insensitive lookups use *_norm columns.
package store

import (
	"context"
	"database/sql"
	"embed"
	"errors"
	"fmt"
	"hash/fnv"
	"io/fs"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"time"

	_ "github.com/jackc/pgx/v5/stdlib"
	"github.com/jmoiron/sqlx"
	"github.com/pressly/goose/v3"
	"github.com/pressly/goose/v3/lock"
	_ "modernc.org/sqlite"
)

//go:embed migrations
var migrationsFS embed.FS

// Dialect identifies the SQL database in use.
type Dialect string

const (
	SQLite   Dialect = "sqlite"
	Postgres Dialect = "postgres"
)

// ErrNotFound is returned when a row does not exist (in the caller's tenant).
var ErrNotFound = errors.New("not found")

// ErrConflict is returned when a unique constraint is violated.
var ErrConflict = errors.New("conflict")

func init() {
	sqlx.BindDriver("sqlite", sqlx.QUESTION)
}

// Store owns the connection pool.
type Store struct {
	*Q
	db      *sqlx.DB
	dialect Dialect
}

// Q runs queries against the pool or inside a transaction.
type Q struct {
	x       sqlx.ExtContext
	dialect Dialect
}

// Open connects to the database described by databaseURL:
//
//	sqlite:///var/lib/doublecheck/doublecheck.db   (or sqlite://C:/ProgramData/DoubleCheck/doublecheck.db)
//	postgres://user:pass@host:5432/db?sslmode=require
func Open(ctx context.Context, databaseURL string) (*Store, error) {
	dialect, driver, dsn, err := parseURL(databaseURL)
	if err != nil {
		return nil, err
	}
	if dialect == SQLite {
		if dir := filepath.Dir(sqlitePath(dsn)); dir != "" {
			if err := os.MkdirAll(dir, 0o700); err != nil {
				return nil, fmt.Errorf("create database directory: %w", err)
			}
		}
	}
	db, err := sqlx.Open(driver, dsn)
	if err != nil {
		return nil, err
	}
	switch dialect {
	case SQLite:
		// WAL + busy timeout + IMMEDIATE transactions let a handful of
		// connections share the file without "database is locked" errors.
		db.SetMaxOpenConns(8)
		db.SetMaxIdleConns(8)
	case Postgres:
		db.SetMaxOpenConns(25)
		db.SetMaxIdleConns(10)
		db.SetConnMaxLifetime(30 * time.Minute)
	}
	pingCtx, cancel := context.WithTimeout(ctx, 10*time.Second)
	defer cancel()
	if err := db.PingContext(pingCtx); err != nil {
		db.Close()
		return nil, fmt.Errorf("connect to %s database: %w", dialect, err)
	}
	return &Store{Q: &Q{x: db, dialect: dialect}, db: db, dialect: dialect}, nil
}

func parseURL(raw string) (dialect Dialect, driver, dsn string, err error) {
	switch {
	case strings.HasPrefix(raw, "postgres://"), strings.HasPrefix(raw, "postgresql://"):
		return Postgres, "pgx", raw, nil
	case strings.HasPrefix(raw, "sqlite://"):
		path := strings.TrimPrefix(raw, "sqlite://")
		// sqlite:///abs/path -> /abs/path ; sqlite://C:/x -> C:/x ; sqlite://rel/path -> rel/path
		if strings.HasPrefix(path, "/") && len(path) > 2 && path[2] == ':' {
			path = path[1:] // sqlite:///C:/x on Windows
		}
		if path == "" {
			return "", "", "", errors.New("sqlite database URL needs a file path")
		}
		q := url.Values{}
		q.Add("_pragma", "busy_timeout(10000)")
		q.Add("_pragma", "journal_mode(WAL)")
		q.Add("_pragma", "foreign_keys(1)")
		q.Add("_pragma", "synchronous(NORMAL)")
		q.Set("_txlock", "immediate")
		q.Set("_time_format", "sqlite")
		return SQLite, "sqlite", "file:" + path + "?" + q.Encode(), nil
	default:
		return "", "", "", fmt.Errorf("unsupported database URL %q (use sqlite://... or postgres://...)", redact(raw))
	}
}

func sqlitePath(dsn string) string {
	p := strings.TrimPrefix(dsn, "file:")
	if i := strings.IndexByte(p, '?'); i >= 0 {
		p = p[:i]
	}
	return p
}

func redact(raw string) string {
	u, err := url.Parse(raw)
	if err != nil {
		return "<invalid>"
	}
	return u.Redacted()
}

// Dialect reports the database in use.
func (s *Store) Dialect() Dialect { return s.dialect }

// Close closes the pool.
func (s *Store) Close() error { return s.db.Close() }

// Ping checks connectivity (used by /readyz).
func (s *Store) Ping(ctx context.Context) error { return s.db.PingContext(ctx) }

// Migrate applies all pending migrations.
func (s *Store) Migrate(ctx context.Context) error {
	sub, err := fs.Sub(migrationsFS, "migrations/"+string(s.dialect))
	if err != nil {
		return err
	}
	gooseDialect := goose.DialectPostgres
	var opts []goose.ProviderOption
	if s.dialect == SQLite {
		gooseDialect = goose.DialectSQLite3
	} else {
		// Replicas starting together must not run migrations concurrently.
		locker, err := lock.NewPostgresSessionLocker()
		if err != nil {
			return err
		}
		opts = append(opts, goose.WithSessionLocker(locker))
	}
	provider, err := goose.NewProvider(gooseDialect, s.db.DB, sub, opts...)
	if err != nil {
		return err
	}
	if _, err := provider.Up(ctx); err != nil {
		return fmt.Errorf("migrate: %w", err)
	}
	return nil
}

// Tx runs fn in a transaction. The transaction is rolled back if fn returns
// an error or panics.
func (s *Store) Tx(ctx context.Context, fn func(q *Q) error) (err error) {
	tx, err := s.db.BeginTxx(ctx, nil)
	if err != nil {
		return err
	}
	defer func() {
		if p := recover(); p != nil {
			_ = tx.Rollback()
			panic(p)
		}
		if err != nil {
			_ = tx.Rollback()
		}
	}()
	if err = fn(&Q{x: tx, dialect: s.dialect}); err != nil {
		return err
	}
	return tx.Commit()
}

// TryLock takes a cluster-wide lock for key if the database supports it and
// returns a release function. ok is false when another process holds the lock.
// On SQLite (always a single instance) it always succeeds.
func (s *Store) TryLock(ctx context.Context, key string) (release func(), ok bool, err error) {
	if s.dialect != Postgres {
		return func() {}, true, nil
	}
	conn, err := s.db.Connx(ctx)
	if err != nil {
		return nil, false, err
	}
	h := fnv.New64a()
	h.Write([]byte(key))
	id := int64(h.Sum64())
	if err := conn.GetContext(ctx, &ok, "SELECT pg_try_advisory_lock($1)", id); err != nil {
		conn.Close()
		return nil, false, err
	}
	if !ok {
		conn.Close()
		return nil, false, nil
	}
	return func() {
		_, _ = conn.ExecContext(context.Background(), "SELECT pg_advisory_unlock($1)", id)
		conn.Close()
	}, true, nil
}

// ---------------------------------------------------------------- helpers

func (q *Q) rebind(query string) string {
	if q.dialect == Postgres {
		return sqlx.Rebind(sqlx.DOLLAR, query)
	}
	return query
}

func (q *Q) get(ctx context.Context, dest any, query string, args ...any) error {
	err := sqlx.GetContext(ctx, q.x, dest, q.rebind(query), args...)
	if errors.Is(err, sql.ErrNoRows) {
		return ErrNotFound
	}
	return err
}

func (q *Q) sel(ctx context.Context, dest any, query string, args ...any) error {
	return sqlx.SelectContext(ctx, q.x, dest, q.rebind(query), args...)
}

func (q *Q) exec(ctx context.Context, query string, args ...any) (int64, error) {
	res, err := q.x.ExecContext(ctx, q.rebind(query), args...)
	if err != nil {
		if isUniqueViolation(err) {
			return 0, ErrConflict
		}
		return 0, err
	}
	return res.RowsAffected()
}

// execOne is exec that returns ErrNotFound when no row was affected.
func (q *Q) execOne(ctx context.Context, query string, args ...any) error {
	n, err := q.exec(ctx, query, args...)
	if err != nil {
		return err
	}
	if n == 0 {
		return ErrNotFound
	}
	return nil
}

func isUniqueViolation(err error) bool {
	msg := err.Error()
	return strings.Contains(msg, "SQLSTATE 23505") || // postgres
		strings.Contains(msg, "UNIQUE constraint failed") // sqlite
}

// likePattern turns user search input into a LIKE pattern for lower(col) LIKE ?.
func likePattern(s string) string {
	s = strings.ToLower(strings.TrimSpace(s))
	r := strings.NewReplacer(`\`, `\\`, `%`, `\%`, `_`, `\_`)
	return "%" + r.Replace(s) + "%"
}

// now returns the current time as stored in the database (UTC, microseconds).
func Now() time.Time { return time.Now().UTC().Truncate(time.Microsecond) }
