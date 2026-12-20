// Package config loads server settings from environment variables and an
// optional env file (`doublecheck.env` in the data directory, or the file
// named by DOUBLECHECK_CONFIG). Real environment variables win over the file.
package config

import (
	"bufio"
	"errors"
	"fmt"
	"net"
	"net/netip"
	"net/url"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"

	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
)

// Mode is the deployment mode.
type Mode string

const (
	ModeSingle Mode = "single"
	ModeMulti  Mode = "multi"
)

// Config holds all server settings.
type Config struct {
	Mode        Mode
	DataDir     string
	DatabaseURL string
	Listen      string
	TLSCert     string
	TLSKey      string
	// PublicURL is how browsers reach the server (https://2fa.example.com).
	PublicURL string
	// BaseDomain lets multi mode resolve tenants from {slug}.{BaseDomain}.
	BaseDomain string
	// Issuer is shown in authenticator apps.
	Issuer             string
	LogLevel           string
	LogFormat          string
	TrustedProxies     []netip.Prefix
	AuditRetentionDays int
	MasterKey          []byte
	// MasterKeyGenerated is set when a new key file was created on this start.
	MasterKeyGenerated bool
	MasterKeyFile      string
	// BootstrapAdmin creates the first administrator without the setup page.
	BootstrapAdminEmail    string
	BootstrapAdminPassword string
}

// SecureCookies reports whether session cookies need the Secure flag.
func (c *Config) SecureCookies() bool {
	return c.TLSCert != "" || strings.HasPrefix(strings.ToLower(c.PublicURL), "https://")
}

// ConsoleURL is where a browser on the server itself opens the web console:
// the public URL, or else the address the server listens on.
func (c *Config) ConsoleURL() string {
	if c.PublicURL != "" {
		return c.PublicURL
	}
	scheme := "http"
	if c.TLSCert != "" {
		scheme = "https"
	}
	host, port, err := net.SplitHostPort(c.Listen)
	if err != nil {
		return scheme + "://" + c.Listen
	}
	if ip, err := netip.ParseAddr(host); host == "" || err == nil && ip.IsUnspecified() {
		host = "localhost"
	}
	return scheme + "://" + net.JoinHostPort(host, port)
}

// SetupTokenFile is where the one-time setup token is written.
func (c *Config) SetupTokenFile() string { return filepath.Join(c.DataDir, "setup-token.txt") }

// DefaultDataDir is the data directory when DOUBLECHECK_DATA_DIR is unset.
func DefaultDataDir() string {
	if runtime.GOOS == "windows" {
		if pd := os.Getenv("ProgramData"); pd != "" {
			return filepath.Join(pd, "DoubleCheck")
		}
	}
	return "data"
}

// Load reads the configuration. loadKey controls whether the master key is
// loaded (commands like `version` do not need it).
func Load(loadKey bool) (*Config, error) {
	env := environment()
	dataDir := env.get("DOUBLECHECK_DATA_DIR", DefaultDataDir())
	file := env.get("DOUBLECHECK_CONFIG", filepath.Join(dataDir, "doublecheck.env"))
	if err := env.loadFile(file, os.Getenv("DOUBLECHECK_CONFIG") != ""); err != nil {
		return nil, err
	}
	dataDir = env.get("DOUBLECHECK_DATA_DIR", dataDir)

	c := &Config{
		Mode:                   Mode(strings.ToLower(env.get("DOUBLECHECK_MODE", string(ModeSingle)))),
		DataDir:                dataDir,
		DatabaseURL:            env.get("DOUBLECHECK_DATABASE_URL", ""),
		Listen:                 env.get("DOUBLECHECK_LISTEN", ":8080"),
		TLSCert:                env.get("DOUBLECHECK_TLS_CERT", ""),
		TLSKey:                 env.get("DOUBLECHECK_TLS_KEY", ""),
		PublicURL:              strings.TrimRight(env.get("DOUBLECHECK_PUBLIC_URL", ""), "/"),
		BaseDomain:             strings.ToLower(strings.Trim(env.get("DOUBLECHECK_BASE_DOMAIN", ""), ".")),
		Issuer:                 env.get("DOUBLECHECK_ISSUER", "DoubleCheck"),
		LogLevel:               strings.ToLower(env.get("DOUBLECHECK_LOG_LEVEL", "info")),
		LogFormat:              strings.ToLower(env.get("DOUBLECHECK_LOG_FORMAT", "text")),
		MasterKeyFile:          env.get("DOUBLECHECK_MASTER_KEY_FILE", ""),
		BootstrapAdminEmail:    env.get("DOUBLECHECK_BOOTSTRAP_ADMIN_EMAIL", ""),
		BootstrapAdminPassword: env.get("DOUBLECHECK_BOOTSTRAP_ADMIN_PASSWORD", ""),
	}
	if c.DatabaseURL == "" {
		c.DatabaseURL = "sqlite://" + filepath.ToSlash(filepath.Join(c.DataDir, "doublecheck.db"))
	}
	var err error
	if c.AuditRetentionDays, err = env.int("DOUBLECHECK_AUDIT_RETENTION_DAYS", 365); err != nil {
		return nil, err
	}
	for _, p := range strings.FieldsFunc(env.get("DOUBLECHECK_TRUSTED_PROXIES", ""), func(r rune) bool { return r == ',' || r == ' ' }) {
		prefix, err := netip.ParsePrefix(p)
		if err != nil {
			addr, err2 := netip.ParseAddr(p)
			if err2 != nil {
				return nil, fmt.Errorf("DOUBLECHECK_TRUSTED_PROXIES: %q is not an IP or CIDR", p)
			}
			prefix = netip.PrefixFrom(addr, addr.BitLen())
		}
		c.TrustedProxies = append(c.TrustedProxies, prefix)
	}
	if err := c.validate(); err != nil {
		return nil, err
	}
	if loadKey {
		if err := c.loadMasterKey(env.get("DOUBLECHECK_MASTER_KEY", "")); err != nil {
			return nil, err
		}
	}
	return c, nil
}

func (c *Config) validate() error {
	var errs []error
	switch c.Mode {
	case ModeSingle, ModeMulti:
	default:
		errs = append(errs, fmt.Errorf("DOUBLECHECK_MODE must be single or multi, got %q", c.Mode))
	}
	if c.Mode == ModeMulti && !strings.HasPrefix(c.DatabaseURL, "postgres") {
		errs = append(errs, errors.New("multi mode requires PostgreSQL (set DOUBLECHECK_DATABASE_URL=postgres://...)"))
	}
	if (c.TLSCert == "") != (c.TLSKey == "") {
		errs = append(errs, errors.New("set both DOUBLECHECK_TLS_CERT and DOUBLECHECK_TLS_KEY, or neither"))
	}
	if c.PublicURL != "" {
		if u, err := url.Parse(c.PublicURL); err != nil || u.Scheme == "" || u.Host == "" {
			errs = append(errs, fmt.Errorf("DOUBLECHECK_PUBLIC_URL %q is not an absolute URL", c.PublicURL))
		}
	}
	switch c.LogFormat {
	case "text", "json":
	default:
		errs = append(errs, fmt.Errorf("DOUBLECHECK_LOG_FORMAT must be text or json"))
	}
	if (c.BootstrapAdminEmail == "") != (c.BootstrapAdminPassword == "") {
		errs = append(errs, errors.New("set both DOUBLECHECK_BOOTSTRAP_ADMIN_EMAIL and _PASSWORD, or neither"))
	}
	return errors.Join(errs...)
}

// loadMasterKey takes the key from DOUBLECHECK_MASTER_KEY, the key file, or
// (single mode only) a key file generated in the data directory.
func (c *Config) loadMasterKey(inline string) error {
	switch {
	case inline != "":
		k, err := secrets.DecodeKey(inline)
		if err != nil {
			return fmt.Errorf("DOUBLECHECK_MASTER_KEY: %w", err)
		}
		c.MasterKey = k
		return nil
	case c.MasterKeyFile != "":
		data, err := os.ReadFile(c.MasterKeyFile)
		if err != nil {
			return fmt.Errorf("DOUBLECHECK_MASTER_KEY_FILE: %w", err)
		}
		k, err := secrets.DecodeKey(string(data))
		if err != nil {
			return fmt.Errorf("DOUBLECHECK_MASTER_KEY_FILE: %w", err)
		}
		c.MasterKey = k
		return nil
	case c.Mode == ModeMulti:
		return errors.New("multi mode requires DOUBLECHECK_MASTER_KEY or DOUBLECHECK_MASTER_KEY_FILE (generate one with `doublecheck keygen`)")
	default:
		c.MasterKeyFile = filepath.Join(c.DataDir, "master.key")
		k, created, err := secrets.LoadOrCreateKeyFile(c.MasterKeyFile)
		if err != nil {
			return fmt.Errorf("master key file: %w", err)
		}
		c.MasterKey, c.MasterKeyGenerated = k, created
		return nil
	}
}

// --------------------------------------------------------------- env

type envSource struct{ vals map[string]string }

func environment() *envSource {
	vals := map[string]string{}
	for _, kv := range os.Environ() {
		if k, v, ok := strings.Cut(kv, "="); ok && strings.HasPrefix(k, "DOUBLECHECK_") {
			vals[k] = v
		}
	}
	return &envSource{vals: vals}
}

func (e *envSource) get(key, def string) string {
	if v, ok := e.vals[key]; ok && v != "" {
		return v
	}
	return def
}

func (e *envSource) int(key string, def int) (int, error) {
	v := e.get(key, "")
	if v == "" {
		return def, nil
	}
	n, err := strconv.Atoi(v)
	if err != nil {
		return 0, fmt.Errorf("%s must be a number", key)
	}
	return n, nil
}

// loadFile reads KEY=VALUE lines; existing variables are not overridden.
func (e *envSource) loadFile(path string, required bool) error {
	f, err := os.Open(path)
	if err != nil {
		if errors.Is(err, os.ErrNotExist) && !required {
			return nil
		}
		return fmt.Errorf("config file: %w", err)
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for n := 1; sc.Scan(); n++ {
		line := strings.TrimSpace(sc.Text())
		if line == "" || strings.HasPrefix(line, "#") {
			continue
		}
		k, v, ok := strings.Cut(line, "=")
		if !ok {
			return fmt.Errorf("%s:%d: expected KEY=VALUE", path, n)
		}
		k, v = strings.TrimSpace(strings.TrimPrefix(k, "export ")), strings.TrimSpace(v)
		if len(v) >= 2 && (v[0] == '"' && v[len(v)-1] == '"' || v[0] == '\'' && v[len(v)-1] == '\'') {
			v = v[1 : len(v)-1]
		}
		if _, exists := e.vals[k]; !exists {
			e.vals[k] = v
		}
	}
	return sc.Err()
}
