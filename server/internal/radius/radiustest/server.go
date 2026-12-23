// Package radiustest is a RADIUS server for tests. It is written apart from
// the client, so that a mistake in one of them shows.
package radiustest

import (
	"bytes"
	"crypto/hmac"
	"crypto/md5"
	"encoding/binary"
	"net"
	"strings"
	"testing"
)

// Request is a request the server understood.
type Request struct {
	User, Password, NAS string
	State               []byte
}

// Answer is what the server sends. The zero value sends nothing.
type Answer struct {
	Code    byte // 2 accept, 3 reject, 11 challenge
	Message string
	State   []byte
	// Mistakes for tests of the client
	Unsigned     bool // no Message-Authenticator
	BadSignature bool // a wrong one
	Secret       string
}

// Server answers with Handle, each request in its own goroutine.
type Server struct {
	Addr string
}

// New starts a server that stops with the test.
func New(t testing.TB, secret string, handle func(Request) Answer) *Server {
	t.Helper()
	pc, err := net.ListenPacket("udp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = pc.Close() })
	go func() {
		buf := make([]byte, 5000)
		seen := map[string]bool{}
		for {
			n, from, err := pc.ReadFrom(buf)
			if err != nil {
				return
			}
			p := append([]byte(nil), buf[:n]...)
			if seen[from.String()+string(p)] {
				continue // like NPS: a repeated request is discarded
			}
			seen[from.String()+string(p)] = true
			go func() {
				r, ok := parse(p, secret)
				if !ok {
					return // like NPS: a request with a wrong signature gets no answer
				}
				if out := build(p, secret, handle(r)); out != nil {
					_, _ = pc.WriteTo(out, from)
				}
			}()
		}
	}()
	return &Server{Addr: pc.LocalAddr().String()}
}

func parse(p []byte, secret string) (Request, bool) {
	var r Request
	if len(p) < 20 || p[0] != 1 || int(binary.BigEndian.Uint16(p[2:4])) != len(p) {
		return r, false
	}
	signed := false
	for i := 20; i < len(p); i += int(p[i+1]) {
		if i+2 > len(p) || p[i+1] < 2 || i+int(p[i+1]) > len(p) {
			return r, false
		}
		v := p[i+2 : i+int(p[i+1])]
		switch p[i] {
		case 1:
			r.User = string(v)
		case 2:
			var plain []byte
			prev := p[4:20]
			for b := 0; b+16 <= len(v); b += 16 {
				key := md5.Sum(bytes.Join([][]byte{[]byte(secret), prev}, nil))
				for j := 0; j < 16; j++ {
					plain = append(plain, v[b+j]^key[j])
				}
				prev = v[b : b+16]
			}
			r.Password = strings.TrimRight(string(plain), "\x00")
		case 24:
			r.State = append([]byte(nil), v...)
		case 32:
			r.NAS = string(v)
		case 80:
			zeroed := append([]byte(nil), p...)
			for j := 0; j < 16; j++ {
				zeroed[i+2+j] = 0
			}
			m := hmac.New(md5.New, []byte(secret))
			m.Write(zeroed)
			signed = bytes.Equal(m.Sum(nil), v)
		}
	}
	return r, signed
}

func build(request []byte, secret string, a Answer) []byte {
	if a.Code == 0 {
		return nil
	}
	if a.Secret != "" {
		secret = a.Secret
	}
	p := []byte{a.Code, request[1], 0, 0}
	p = append(p, request[4:20]...)
	if a.Message != "" {
		p = append(p, 18, byte(2+len(a.Message)))
		p = append(p, a.Message...)
	}
	if len(a.State) > 0 {
		p = append(p, 24, byte(2+len(a.State)))
		p = append(p, a.State...)
	}
	at := len(p) + 2
	if !a.Unsigned {
		p = append(p, 80, 18)
		p = append(p, make([]byte, 16)...)
	}
	binary.BigEndian.PutUint16(p[2:4], uint16(len(p)))
	if !a.Unsigned {
		m := hmac.New(md5.New, []byte(secret))
		m.Write(p)
		copy(p[at:], m.Sum(nil))
		if a.BadSignature {
			p[at] ^= 1
		}
	}
	sum := md5.Sum(append(append([]byte(nil), p...), secret...))
	copy(p[4:20], sum[:])
	return p
}
