package config

import "testing"

func TestConsoleURL(t *testing.T) {
	for _, tc := range []struct {
		name string
		cfg  Config
		want string
	}{
		{"public URL wins", Config{PublicURL: "https://2fa.example.com:8443", Listen: ":8080"}, "https://2fa.example.com:8443"},
		{"all interfaces", Config{Listen: ":8080"}, "http://localhost:8080"},
		{"TLS", Config{Listen: ":8443", TLSCert: "server.crt"}, "https://localhost:8443"},
		{"unspecified IPv4", Config{Listen: "0.0.0.0:8080"}, "http://localhost:8080"},
		{"unspecified IPv6", Config{Listen: "[::]:8080"}, "http://localhost:8080"},
		{"one address", Config{Listen: "192.0.2.10:8080"}, "http://192.0.2.10:8080"},
		{"one IPv6 address", Config{Listen: "[2001:db8::1]:8080"}, "http://[2001:db8::1]:8080"},
	} {
		t.Run(tc.name, func(t *testing.T) {
			if got := tc.cfg.ConsoleURL(); got != tc.want {
				t.Errorf("got %q, want %q", got, tc.want)
			}
		})
	}
}
