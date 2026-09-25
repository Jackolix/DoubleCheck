package main

import (
	"context"
	"crypto/tls"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"os/signal"
	"strings"
	"syscall"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/httpapi"
	"github.com/Jackolix/DoubleCheck/server/internal/web"
)

func serveUntilSignal() error {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	return serve(ctx, os.Stderr)
}

// serve runs the HTTP server and background jobs until ctx is cancelled.
func serve(ctx context.Context, logOut io.Writer) error {
	a, err := openApp(ctx, logOut)
	if err != nil {
		return err
	}
	defer a.Store.Close()
	cfg := a.Cfg

	token, err := a.Bootstrap(ctx)
	if err != nil {
		return err
	}
	if token != "" {
		announceSetup(a, token)
	}

	handler, err := httpapi.New(a, web.Handler())
	if err != nil {
		return err
	}
	srv := &http.Server{
		Addr:              cfg.Listen,
		Handler:           handler,
		ReadHeaderTimeout: 10 * time.Second,
		ReadTimeout:       30 * time.Second,
		WriteTimeout:      60 * time.Second,
		IdleTimeout:       120 * time.Second,
		MaxHeaderBytes:    64 << 10,
	}
	if cfg.TLSCert != "" {
		srv.TLSConfig = &tls.Config{MinVersion: tls.VersionTLS12}
	}

	jobsCtx, stopJobs := context.WithCancel(ctx)
	defer stopJobs()
	go a.RunJobs(jobsCtx)

	errc := make(chan error, 1)
	go func() {
		a.Log.Info("DoubleCheck server started", "version", app.Version, "mode", cfg.Mode, "listen", cfg.Listen,
			"tls", cfg.TLSCert != "", "database", string(a.Store.Dialect()))
		if cfg.TLSCert != "" {
			errc <- srv.ListenAndServeTLS(cfg.TLSCert, cfg.TLSKey)
		} else {
			errc <- srv.ListenAndServe()
		}
	}()

	select {
	case err := <-errc:
		if !errors.Is(err, http.ErrServerClosed) {
			return err
		}
	case <-ctx.Done():
		a.Log.Info("shutting down")
		shutdownCtx, cancel := context.WithTimeout(context.Background(), 20*time.Second)
		defer cancel()
		if err := srv.Shutdown(shutdownCtx); err != nil {
			return err
		}
	}
	return nil
}

// announceSetup prints the one-time setup token and writes it to a file.
func announceSetup(a *app.App, token string) {
	path := a.Cfg.SetupTokenFile()
	if err := os.WriteFile(path, []byte(token+"\n"), 0o600); err != nil {
		a.Log.Warn("could not write setup token file", "file", path, "err", err)
	}
	url := a.Cfg.PublicURL
	if url == "" {
		scheme, host := "http", a.Cfg.Listen
		if a.Cfg.TLSCert != "" {
			scheme = "https"
		}
		if strings.HasPrefix(host, ":") {
			host = "<this server>" + host
		}
		url = scheme + "://" + host
	}
	a.Log.Warn(fmt.Sprintf("No administrator exists yet. Open %s and enter the setup token %s (also stored in %s).", url, token, path))
}
