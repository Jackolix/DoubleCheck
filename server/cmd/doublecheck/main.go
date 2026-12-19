// Command doublecheck is the DoubleCheck server: REST API, web console and
// background jobs in one binary.
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"net/http"
	"os"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/clientmsi"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const usage = `DoubleCheck server %s

Usage: doublecheck <command> [flags]

Commands:
  serve                    run the server (default)
  migrate                  apply database migrations and exit
  admin create             create an administrator
  admin reset              reset an administrator's password / two-factor sign-in
  tenant create            create a tenant (multi mode)
  keygen                   print a new master key
  healthcheck              exit 0 if the local server answers /healthz
  service install|uninstall|start|stop
                           manage the Windows service
  version                  print the version

Configuration comes from DOUBLECHECK_* environment variables or
<data dir>/doublecheck.env. See docs/reference/configuration.md.
`

func main() {
	if err := run(os.Args[1:]); err != nil {
		fmt.Fprintln(os.Stderr, "error:", err)
		os.Exit(1)
	}
}

func run(args []string) error {
	if runningAsService() {
		return runService()
	}
	cmd := "serve"
	if len(args) > 0 {
		cmd, args = args[0], args[1:]
	}
	switch cmd {
	case "serve":
		return serveUntilSignal()
	case "migrate":
		return withApp(func(ctx context.Context, a *app.App) error {
			fmt.Println("database is up to date")
			return nil
		})
	case "admin":
		return adminCommand(args)
	case "tenant":
		return tenantCommand(args)
	case "keygen":
		fmt.Println(secrets.EncodeKey(secrets.GenerateKey()))
		return nil
	case "healthcheck":
		return healthcheck(args)
	case "service":
		return serviceCommand(args)
	case "version", "--version", "-v":
		fmt.Println(app.Version)
		return nil
	case "help", "--help", "-h":
		fmt.Printf(usage, app.Version)
		return nil
	default:
		fmt.Fprintf(os.Stderr, usage, app.Version)
		return fmt.Errorf("unknown command %q", cmd)
	}
}

func newLogger(cfg *config.Config, w io.Writer) *slog.Logger {
	level := slog.LevelInfo
	switch cfg.LogLevel {
	case "debug":
		level = slog.LevelDebug
	case "warn", "warning":
		level = slog.LevelWarn
	case "error":
		level = slog.LevelError
	}
	opts := &slog.HandlerOptions{Level: level}
	if cfg.LogFormat == "json" {
		return slog.New(slog.NewJSONHandler(w, opts))
	}
	return slog.New(slog.NewTextHandler(w, opts))
}

// openApp loads the configuration, connects to and migrates the database.
func openApp(ctx context.Context, logOut io.Writer) (*app.App, error) {
	cfg, err := config.Load(true)
	if err != nil {
		return nil, err
	}
	log := newLogger(cfg, logOut)
	if cfg.MasterKeyGenerated {
		log.Warn("generated a new master key; back it up together with the database", "file", cfg.MasterKeyFile)
	}
	st, err := store.Open(ctx, cfg.DatabaseURL)
	if err != nil {
		return nil, err
	}
	if err := st.Migrate(ctx); err != nil {
		st.Close()
		return nil, err
	}
	keys, err := secrets.NewKeyring(cfg.MasterKey)
	if err != nil {
		st.Close()
		return nil, err
	}
	a := app.New(st, keys, cfg, log)
	if a.ClientMSI, err = clientmsi.Embedded(app.Version); err != nil && !errors.Is(err, clientmsi.ErrNone) {
		log.Error("machines cannot update their client from this server", "err", err)
	}
	if _, err := a.Bootstrap(ctx); err != nil {
		st.Close()
		return nil, err
	}
	return a, nil
}

func withApp(fn func(ctx context.Context, a *app.App) error) error {
	ctx, cancel := context.WithTimeout(context.Background(), 2*time.Minute)
	defer cancel()
	a, err := openApp(ctx, os.Stderr)
	if err != nil {
		return err
	}
	defer a.Store.Close()
	return fn(ctx, a)
}

func healthcheck(args []string) error {
	fs := flag.NewFlagSet("healthcheck", flag.ExitOnError)
	url := fs.String("url", "", "URL to check (default: http://127.0.0.1<listen>/healthz)")
	_ = fs.Parse(args)
	if *url == "" {
		cfg, err := config.Load(false)
		if err != nil {
			return err
		}
		scheme, listen := "http", cfg.Listen
		if cfg.TLSCert != "" {
			scheme = "https"
		}
		if strings.HasPrefix(listen, ":") {
			listen = "127.0.0.1" + listen
		}
		*url = scheme + "://" + listen + "/healthz"
	}
	client := &http.Client{Timeout: 5 * time.Second}
	if strings.HasPrefix(*url, "https") {
		client.Transport = insecureTransport() // local self-check only
	}
	resp, err := client.Get(*url)
	if err != nil {
		return err
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return errors.New(resp.Status)
	}
	return nil
}
