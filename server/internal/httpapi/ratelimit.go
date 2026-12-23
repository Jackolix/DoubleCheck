package httpapi

import (
	"net/netip"
	"sync"
	"time"

	"golang.org/x/time/rate"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
)

type limit struct {
	every time.Duration // one token per interval
	burst int
}

var (
	// Per client IP, for operations that guess secrets without a credential.
	ipLimits = map[string]limit{
		"login":          {6 * time.Second, 10},
		"loginMfa":       {6 * time.Second, 10},
		"runSetup":       {6 * time.Second, 5},
		"clientRegister": {2 * time.Second, 30},
		// Three requests per sign-in; phones of a company can share an address
		"microsoftPhone": {200 * time.Millisecond, 150},
	}
	// Per machine, for operations that check codes.
	machineLimits = map[string]limit{
		"clientVerify":         {2 * time.Second, 20},
		"clientMicrosoftStart": {10 * time.Second, 6},
		// Clients ask once a second
		"clientMicrosoftContinue": {500 * time.Millisecond, 30},
		"clientEnrollOtp":         {6 * time.Second, 10},
		"clientEnrollYubikeyOtp":  {6 * time.Second, 10},
		"clientEnrollVerify":      {3 * time.Second, 10},
		"clientEnrollConfirm":     {6 * time.Second, 10},
		"clientLogs":              {10 * time.Second, 10},
		"clientRecoveryCode":      {6 * time.Second, 10},
		"clientUpdate":            {10 * time.Second, 10},
		"clientUpdateMsi":         {60 * time.Second, 5},
	}
	// Every API call, per client IP.
	globalLimit = limit{50 * time.Millisecond, 200}
)

// limiters keeps token buckets in memory. Each replica limits on its own;
// the effective cluster limit is N times higher, which is fine for abuse
// protection (lockouts are enforced in the database).
type limiters struct {
	mu      sync.Mutex
	buckets map[string]*bucket
	calls   int
}

// maxBuckets bounds the memory of the limiter. Beyond it, buckets idle for a
// minute are dropped; if that is not enough, new clients are refused until
// buckets expire (an attacker with that many addresses is flooding the server).
const maxBuckets = 200_000

type bucket struct {
	lim  *rate.Limiter
	seen time.Time
}

func newLimiters() *limiters { return &limiters{buckets: map[string]*bucket{}} }

func (l *limiters) take(key string, lim limit) bool {
	l.mu.Lock()
	defer l.mu.Unlock()
	now := time.Now()
	l.calls++
	if l.calls%1000 == 0 {
		for k, b := range l.buckets {
			if now.Sub(b.seen) > 15*time.Minute {
				delete(l.buckets, k)
			}
		}
	}
	b, ok := l.buckets[key]
	if !ok {
		if len(l.buckets) >= maxBuckets {
			for k, b := range l.buckets {
				if now.Sub(b.seen) > time.Minute {
					delete(l.buckets, k)
				}
			}
			if len(l.buckets) >= maxBuckets {
				return false
			}
		}
		b = &bucket{lim: rate.NewLimiter(rate.Every(lim.every), lim.burst)}
		l.buckets[key] = b
	}
	b.seen = now
	return b.lim.Allow()
}

// clientKey is the address a client is limited by. An IPv6 client usually
// has a whole /64 to pick addresses from, so it counts as one client.
func clientKey(ip string) string {
	a, err := netip.ParseAddr(ip)
	if err != nil || !a.Is6() || a.Is4In6() {
		return ip
	}
	p, err := a.Prefix(64)
	if err != nil {
		return ip
	}
	return p.String()
}

func (l *limiters) allow(operationID, ip string) error {
	ip = clientKey(ip)
	if !l.take("g|"+ip, globalLimit) {
		return app.TooMany("too many requests; slow down")
	}
	if lim, ok := ipLimits[operationID]; ok && !l.take("ip|"+operationID+"|"+ip, lim) {
		return app.TooMany("too many attempts; wait a minute and try again")
	}
	return nil
}

func (l *limiters) allowMachine(operationID, machineID string) error {
	if lim, ok := machineLimits[operationID]; ok && !l.take("m|"+operationID+"|"+machineID, lim) {
		return app.TooMany("too many attempts from this machine; wait a minute and try again")
	}
	return nil
}
