package radius

import (
	"bytes"
	"context"
	"encoding/hex"
	"errors"
	"net"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/radius/radiustest"
)

const secret = "a shared secret"

func exchange(t *testing.T, c *Client, r Request, wait time.Duration) (*Answer, error) {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), wait)
	defer cancel()
	return c.Exchange(ctx, r)
}

func TestExchange(t *testing.T) {
	long := strings.Repeat("0123456789", 5) // more than one block of 16 bytes
	s := radiustest.New(t, secret, func(r radiustest.Request) radiustest.Answer {
		if r.NAS != "DoubleCheck" {
			return radiustest.Answer{Code: 3, Message: "NAS " + r.NAS}
		}
		switch {
		case r.User == `CORP\push`:
			return radiustest.Answer{Code: 2}
		case r.User == `CORP\long` && r.Password == long:
			return radiustest.Answer{Code: 2, Message: "long"}
		case r.User == `CORP\code` && r.State == nil:
			return radiustest.Answer{Code: 11, Message: "Enter Your Microsoft verification code", State: []byte{0, 1, 2}}
		case r.User == `CORP\code` && bytes.Equal(r.State, []byte{0, 1, 2}) && r.Password == "123456":
			return radiustest.Answer{Code: 2}
		}
		return radiustest.Answer{Code: 3}
	})
	c := &Client{Addr: s.Addr, Secret: secret, NASIdentifier: "DoubleCheck"}

	for _, tt := range []struct {
		r    Request
		want Code
	}{
		{Request{UserName: `CORP\push`}, AccessAccept},
		{Request{UserName: `CORP\long`, Password: long}, AccessAccept},
		{Request{UserName: `CORP\other`}, AccessReject},
		{Request{UserName: `CORP\code`, State: []byte{0, 1, 2}, Password: "123456"}, AccessAccept},
		{Request{UserName: `CORP\code`, State: []byte{0, 1, 2}, Password: "123457"}, AccessReject},
	} {
		a, err := exchange(t, c, tt.r, 5*time.Second)
		if err != nil || a.Code != tt.want {
			t.Errorf("%+v: got %+v, %v, want code %d", tt.r, a, err, tt.want)
		}
	}
	a, err := exchange(t, c, Request{UserName: `CORP\code`}, 5*time.Second)
	if err != nil || a.Code != AccessChallenge || !bytes.Equal(a.State, []byte{0, 1, 2}) || a.Message != "Enter Your Microsoft verification code" {
		t.Errorf("challenge: %+v, %v", a, err)
	}
}

// An answer counts only if it was made with the shared secret.
func TestAnswerChecks(t *testing.T) {
	var answer atomic.Value
	s := radiustest.New(t, secret, func(radiustest.Request) radiustest.Answer { return answer.Load().(radiustest.Answer) })
	c := &Client{Addr: s.Addr, Secret: secret}
	try := func(c *Client, a radiustest.Answer) error {
		answer.Store(a)
		_, err := exchange(t, c, Request{UserName: "u"}, 150*time.Millisecond)
		return err
	}
	if err := try(c, radiustest.Answer{Code: 2}); err != nil {
		t.Errorf("valid answer: %v", err)
	}
	if err := try(c, radiustest.Answer{Code: 2, Secret: "another"}); !errors.Is(err, ErrBadAnswer) {
		t.Errorf("answer with another secret: %v", err)
	}
	if err := try(c, radiustest.Answer{Code: 2, BadSignature: true}); !errors.Is(err, ErrBadAnswer) {
		t.Errorf("wrong Message-Authenticator: %v", err)
	}
	if err := try(c, radiustest.Answer{Code: 2, Unsigned: true}); !errors.Is(err, ErrUnsigned) {
		t.Errorf("no Message-Authenticator: %v", err)
	}
	lax := &Client{Addr: s.Addr, Secret: secret, AllowUnsigned: true}
	if err := try(lax, radiustest.Answer{Code: 2, Unsigned: true}); err != nil {
		t.Errorf("no Message-Authenticator, allowed: %v", err)
	}
	if err := try(lax, radiustest.Answer{Code: 2, BadSignature: true}); !errors.Is(err, ErrBadAnswer) {
		t.Errorf("wrong Message-Authenticator is never allowed: %v", err)
	}
	if err := try(c, radiustest.Answer{}); !errors.Is(err, ErrTimeout) {
		t.Errorf("no answer: %v", err)
	}
	if err := try(c, radiustest.Answer{Code: 1}); !errors.Is(err, ErrBadAnswer) {
		t.Errorf("not an answer: %v", err)
	}
	// This client has another secret: the server drops the request.
	if err := try(&Client{Addr: s.Addr, Secret: "another"}, radiustest.Answer{Code: 2}); !errors.Is(err, ErrTimeout) {
		t.Errorf("request with another secret: %v", err)
	}
}

// A lost packet is sent again, unchanged: NPS takes it for the same request.
func TestResend(t *testing.T) {
	t.Parallel()
	pc, err := net.ListenPacket("udp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer pc.Close()
	c := &Client{Addr: pc.LocalAddr().String(), Secret: secret}
	done := make(chan error, 1)
	go func() {
		_, err := exchange(t, c, Request{UserName: "push"}, resendAfter[0]+time.Second)
		done <- err
	}()
	var got [2][]byte
	var from [2]string
	for i := range got {
		buf := make([]byte, maxPacket)
		_ = pc.SetReadDeadline(time.Now().Add(resendAfter[0] + 5*time.Second))
		n, addr, err := pc.ReadFrom(buf)
		if err != nil {
			t.Fatalf("packet %d: %v", i+1, err)
		}
		got[i], from[i] = buf[:n], addr.String()
	}
	if !bytes.Equal(got[0], got[1]) || from[0] != from[1] {
		t.Error("the repeated request differs from the first one")
	}
	if err := <-done; !errors.Is(err, ErrTimeout) {
		t.Errorf("got %v, want a timeout", err)
	}
	if last := resendAfter[len(resendAfter)-1]; last >= 10*time.Second {
		t.Errorf("a packet after %v can make Microsoft ask again", last)
	}
}

func TestCancel(t *testing.T) {
	s := radiustest.New(t, secret, func(radiustest.Request) radiustest.Answer { return radiustest.Answer{} })
	ctx, cancel := context.WithCancel(context.Background())
	time.AfterFunc(20*time.Millisecond, cancel)
	if _, err := (&Client{Addr: s.Addr, Secret: secret}).Exchange(ctx, Request{UserName: "u"}); !errors.Is(err, context.Canceled) {
		t.Errorf("cancelled: %v", err)
	}
}

// The example of RFC 2865, 7.1: user nemo with the password "arctangent".
func TestHidePasswordRFC(t *testing.T) {
	authenticator, _ := hex.DecodeString("0f403f9473978057bd83d5cb98f4227a")
	if got := hex.EncodeToString(hidePassword("arctangent", "xyzzy5461", authenticator)); got != "0dbe708d93d413ce3196e43f782a0aee" {
		t.Errorf("got %s", got)
	}
}

// No packet, whatever it holds, makes the client fail badly or accept it.
func FuzzDecode(f *testing.F) {
	c := &Client{Addr: "x", Secret: secret, AllowUnsigned: true}
	request, _ := c.encode(Request{UserName: "u"})
	f.Add([]byte{2, request[1], 0, 20})
	f.Add(append([]byte{2, request[1], 0, 22}, make([]byte, 18)...))
	f.Fuzz(func(t *testing.T, p []byte) {
		if a, err := c.decode(p, request); err == nil {
			t.Errorf("accepted %x: %+v", p, a)
		}
	})
}
