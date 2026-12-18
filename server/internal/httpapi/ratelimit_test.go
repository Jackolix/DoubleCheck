package httpapi

import "testing"

// TestClientKey checks that the addresses of one IPv6 /64 share a rate limit.
func TestClientKey(t *testing.T) {
	for ip, want := range map[string]string{
		"192.0.2.10":                "192.0.2.10",
		"2001:db8:1:2:aaaa::1":      "2001:db8:1:2::/64",
		"2001:db8:1:2:ffff:ffff::9": "2001:db8:1:2::/64",
		"2001:db8:1:3::1":           "2001:db8:1:3::/64",
		"::ffff:192.0.2.10":         "::ffff:192.0.2.10",
		"not an address":            "not an address",
	} {
		if got := clientKey(ip); got != want {
			t.Errorf("clientKey(%q) = %q, want %q", ip, got, want)
		}
	}
	l := newLimiters()
	for i := 0; i < globalLimit.burst; i++ {
		if err := l.allow("x", "2001:db8::1"); err != nil {
			t.Fatalf("request %d refused: %v", i, err)
		}
	}
	if err := l.allow("x", "2001:db8::2"); err == nil {
		t.Fatal("another address of the same /64 got a budget of its own")
	}
}
