package main

import (
	"context"
	"crypto/tls"
	"errors"
	"flag"
	"fmt"
	"net/http"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
)

func adminCommand(args []string) error {
	if len(args) == 0 {
		return errors.New("usage: doublecheck admin create|reset [flags]")
	}
	fs := flag.NewFlagSet("admin "+args[0], flag.ExitOnError)
	email := fs.String("email", "", "administrator email (required)")
	password := fs.String("password", "", "password (at least 12 characters)")
	tenant := fs.String("tenant", "", "tenant slug (multi mode)")
	platform := fs.Bool("platform", false, "platform administrator (multi mode)")
	switch args[0] {
	case "create":
		name := fs.String("name", "Administrator", "display name")
		role := fs.String("role", "owner", "owner, admin or viewer")
		_ = fs.Parse(args[1:])
		if *email == "" || *password == "" {
			return errors.New("--email and --password are required")
		}
		return withApp(func(ctx context.Context, a *app.App) error {
			t, err := a.ResolveTenant(ctx, *tenant, *platform)
			if err != nil {
				return err
			}
			admin, err := a.CLICreateAdmin(ctx, t, *email, *name, *role, *password)
			if err != nil {
				return err
			}
			fmt.Printf("created %s (%s) in tenant %s\n", admin.Email, admin.Role, t.Slug)
			return nil
		})
	case "reset":
		disableMFA := fs.Bool("disable-mfa", false, "turn off the administrator's two-factor sign-in")
		_ = fs.Parse(args[1:])
		if *email == "" || (*password == "" && !*disableMFA) {
			return errors.New("--email and --password and/or --disable-mfa are required")
		}
		return withApp(func(ctx context.Context, a *app.App) error {
			t, err := a.ResolveAccountTenant(ctx, *tenant, *platform)
			if err != nil {
				return err
			}
			if err := a.CLIResetAdmin(ctx, t, *email, *password, *disableMFA); err != nil {
				return err
			}
			fmt.Printf("reset %s in tenant %s; existing sessions were signed out\n", *email, t.Slug)
			return nil
		})
	default:
		return fmt.Errorf("unknown admin command %q", args[0])
	}
}

func tenantCommand(args []string) error {
	if len(args) == 0 || args[0] != "create" {
		return errors.New("usage: doublecheck tenant create --name \"Acme Inc\" [--slug acme] [--owner-email ... --owner-password ...]")
	}
	fs := flag.NewFlagSet("tenant create", flag.ExitOnError)
	slug := fs.String("slug", "", "short name, also the subdomain if a base domain is set (default: made from the name)")
	name := fs.String("name", "", "display name")
	ownerEmail := fs.String("owner-email", "", "email of the first owner (optional; for an existing account give no password)")
	ownerName := fs.String("owner-name", "Owner", "name of the first owner")
	ownerPassword := fs.String("owner-password", "", "password of the first owner")
	_ = fs.Parse(args[1:])
	return withApp(func(ctx context.Context, a *app.App) error {
		t, err := a.CLICreateTenant(ctx, app.CreateTenantInput{Slug: *slug, Name: *name, OwnerEmail: *ownerEmail,
			OwnerName: *ownerName, OwnerPassword: *ownerPassword})
		if err != nil {
			return err
		}
		fmt.Printf("created tenant %s (%s)\n", t.Slug, t.ID)
		return nil
	})
}

func insecureTransport() http.RoundTripper {
	return &http.Transport{TLSClientConfig: &tls.Config{InsecureSkipVerify: true}} //nolint:gosec // local health check
}
