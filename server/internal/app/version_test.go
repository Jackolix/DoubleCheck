package app

import "testing"

func TestClientOutdated(t *testing.T) {
	old := Version
	defer func() { Version = old }()
	for _, c := range []struct {
		server, client string
		want           bool
	}{
		{"2.6.0", "1.1.0", true}, // every client up to 2.6.0 says so
		{"2.6.0", "2.5.9", true},
		{"2.10.0", "2.9.0", true}, // numbers, not text
		{"2.6.0", "2.6.0", false},
		{"2.6.0", "2.6.1", false},
		{"2.6.0", "3.0.0", false},
		{"2.6.0", "", false},
		{"2.6.0", "dev", false},
		{"2.6.0", "2.5", false},
		{"2.6.0", "2.5.-1", false},
		{"dev", "1.1.0", false},
		{"main", "1.1.0", false},
	} {
		Version = c.server
		if got := ClientOutdated(c.client); got != c.want {
			t.Errorf("server %q, client %q: outdated = %v, want %v", c.server, c.client, got, c.want)
		}
	}
}
