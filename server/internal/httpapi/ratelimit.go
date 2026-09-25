package httpapi

import (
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
	}
	// Per machine, for operations that check codes.
	machineLimits = map[string]limit{
		"clientVerify":           {2 * time.Second, 20},
		"clientEnrollOtp":        {6 * time.Second, 10},
		"clientEnrollYubikeyOtp": {6 * time.Second, 10},
		"clientEnrollVerify":     {3 * time.Second, 10},
		"clientLogs":             {10 * time.Second, 10},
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
		b = &bucket{lim: rate.NewLimiter(rate.Every(lim.every), lim.burst)}
		l.buckets[key] = b
	}
	b.seen = now
	return b.lim.Allow()
}

func (l *limiters) allow(operationID, ip string) error {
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
