// Package radius is a small RADIUS client (RFC 2865) for asking a Microsoft
// Network Policy Server for a second factor. It supports what that needs:
// Access-Request over UDP with PAP, and the answers Accept, Reject and
// Challenge.
package radius

import (
	"context"
	"crypto/hmac"
	"crypto/md5"
	"crypto/rand"
	"encoding/binary"
	"errors"
	"fmt"
	"net"
	"strings"
	"time"
	"unicode/utf8"
)

// Code is the type of a RADIUS packet.
type Code byte

const (
	AccessRequest   Code = 1
	AccessAccept    Code = 2
	AccessReject    Code = 3
	AccessChallenge Code = 11
)

const (
	attrUserName             = 1
	attrUserPassword         = 2
	attrReplyMessage         = 18
	attrState                = 24
	attrNASIdentifier        = 32
	attrMessageAuthenticator = 80

	headerSize = 20
	maxPacket  = 4096
)

var (
	// ErrTimeout: no valid answer in time. The server is not reachable, does
	// not know this client, or the user did not react.
	ErrTimeout = errors.New("the RADIUS server did not answer in time")
	// ErrBadAnswer: something answered, but not with the shared secret.
	ErrBadAnswer = errors.New("the RADIUS server's answer is not valid; check that both sides have the same shared secret")
	// ErrUnsigned: the answer has no Message-Authenticator (CVE-2024-3596).
	ErrUnsigned = errors.New("the RADIUS server's answer has no Message-Authenticator attribute; install the current Windows updates on the Network Policy Server")
)

// Client asks one RADIUS server.
type Client struct {
	Addr   string // host:port
	Secret string // the shared secret
	// NASIdentifier names this client to the server's policies.
	NASIdentifier string
	// AllowUnsigned accepts answers without a Message-Authenticator. They can
	// be forged by someone in the network path (CVE-2024-3596, BlastRADIUS).
	AllowUnsigned bool
}

// Request is what to ask.
type Request struct {
	UserName string
	Password string // or the code that answers a challenge
	State    []byte // from the challenge that is being answered
}

// Answer is the server's valid answer.
type Answer struct {
	Code    Code
	Message string // Reply-Message
	State   []byte // of a challenge, to be sent back with the answer to it
}

// resendAfter is when Exchange sends the same packet again, counted from the
// first time. UDP loses packets, and Windows drops all but the last one while it
// looks up the server's hardware address.
//
// The user still gets one notification: NPS discards a repeated request while
// the first is open, and Microsoft's extension does so for 10 seconds after the
// user approved. So no packet may be sent later than that.
var resendAfter = [...]time.Duration{2 * time.Second, 5 * time.Second}

// Exchange sends the request and waits for the answer until ctx ends.
func (c *Client) Exchange(ctx context.Context, r Request) (*Answer, error) {
	packet, err := c.encode(r)
	if err != nil {
		return nil, err
	}
	conn, err := (&net.Dialer{}).DialContext(ctx, "udp", c.Addr)
	if err != nil {
		return nil, fmt.Errorf("RADIUS server %s: %w", c.Addr, err)
	}
	defer conn.Close()
	// A read ends with ctx, also when ctx is cancelled before its deadline.
	stop := context.AfterFunc(ctx, func() { _ = conn.SetReadDeadline(time.Unix(1, 0)) })
	defer stop()

	if _, err := conn.Write(packet); err != nil {
		return nil, fmt.Errorf("RADIUS server %s: %w", c.Addr, err)
	}
	for _, after := range resendAfter {
		// An error shows in the read below, or the answer comes anyway.
		again := time.AfterFunc(after, func() { _, _ = conn.Write(packet) })
		defer again.Stop()
	}
	// Anyone can send a packet to this port. One that is not valid is
	// skipped, so that it cannot end the sign-in, and only explains a timeout.
	var invalid error
	buf := make([]byte, maxPacket+1)
	for {
		n, err := conn.Read(buf)
		if ctx.Err() != nil {
			if invalid != nil {
				return nil, invalid
			}
			if errors.Is(ctx.Err(), context.Canceled) {
				return nil, ctx.Err()
			}
			return nil, ErrTimeout
		}
		if err != nil {
			// "Connection refused": nothing listens on that port
			return nil, fmt.Errorf("RADIUS server %s: %w", c.Addr, err)
		}
		a, err := c.decode(buf[:n], packet)
		if err == nil {
			return a, nil
		}
		invalid = err
	}
}

func (c *Client) encode(r Request) ([]byte, error) {
	if c.Secret == "" {
		return nil, errors.New("the RADIUS shared secret is missing")
	}
	if len(r.UserName) == 0 || len(r.UserName) > 253 {
		return nil, errors.New("the user name does not fit into a RADIUS request")
	}
	if len(r.Password) > 128 {
		return nil, errors.New("the password does not fit into a RADIUS request")
	}
	p := make([]byte, headerSize, 512)
	p[0] = byte(AccessRequest)
	if _, err := rand.Read(p[1:2]); err != nil {
		return nil, err
	}
	if _, err := rand.Read(p[4:headerSize]); err != nil {
		return nil, err
	}
	// First, so that no attribute an attacker controls comes before it
	p = appendAttr(p, attrMessageAuthenticator, make([]byte, md5.Size))
	p = appendAttr(p, attrUserName, []byte(r.UserName))
	p = appendAttr(p, attrUserPassword, hidePassword(r.Password, c.Secret, p[4:headerSize]))
	if c.NASIdentifier != "" {
		p = appendAttr(p, attrNASIdentifier, []byte(c.NASIdentifier))
	}
	if len(r.State) > 0 {
		p = appendAttr(p, attrState, r.State)
	}
	binary.BigEndian.PutUint16(p[2:], uint16(len(p)))
	copy(p[headerSize+2:], messageAuthenticator(p, c.Secret))
	return p, nil
}

func (c *Client) decode(p, request []byte) (*Answer, error) {
	if len(p) < headerSize {
		return nil, ErrBadAnswer
	}
	size := int(binary.BigEndian.Uint16(p[2:]))
	if size < headerSize || size > len(p) || size > maxPacket || p[1] != request[1] {
		return nil, ErrBadAnswer
	}
	p = append([]byte(nil), p[:size]...)

	// Response Authenticator: MD5(code, id, length, request authenticator, attributes, secret)
	var got [md5.Size]byte
	copy(got[:], p[4:headerSize])
	copy(p[4:headerSize], request[4:headerSize])
	h := md5.New()
	h.Write(p)
	h.Write([]byte(c.Secret))
	if !hmac.Equal(h.Sum(nil), got[:]) {
		return nil, ErrBadAnswer
	}

	a := &Answer{Code: Code(p[0])}
	if a.Code != AccessAccept && a.Code != AccessReject && a.Code != AccessChallenge {
		return nil, ErrBadAnswer
	}
	signed := false
	var message strings.Builder
	for rest := p[headerSize:]; len(rest) > 0; {
		if len(rest) < 2 || rest[1] < 2 || int(rest[1]) > len(rest) {
			return nil, ErrBadAnswer
		}
		value := rest[2:rest[1]]
		switch rest[0] {
		case attrReplyMessage:
			message.Write(value)
		case attrState:
			a.State = append([]byte(nil), value...)
		case attrMessageAuthenticator:
			if signed || len(value) != md5.Size {
				return nil, ErrBadAnswer
			}
			sent := append([]byte(nil), value...)
			clear(value) // value is part of p
			ok := hmac.Equal(messageAuthenticator(p, c.Secret), sent)
			copy(value, sent)
			if !ok {
				return nil, ErrBadAnswer
			}
			signed = true
		}
		rest = rest[rest[1]:]
	}
	if !signed && !c.AllowUnsigned {
		return nil, ErrUnsigned
	}
	if m := message.String(); utf8.ValidString(m) {
		a.Message = strings.TrimSpace(m)
	}
	return a, nil
}

func appendAttr(p []byte, t byte, value []byte) []byte {
	return append(append(p, t, byte(len(value)+2)), value...)
}

// messageAuthenticator is the HMAC over the packet, whose own
// Message-Authenticator is zero at that time (RFC 3579, 3.2).
func messageAuthenticator(p []byte, secret string) []byte {
	h := hmac.New(md5.New, []byte(secret))
	h.Write(p)
	return h.Sum(nil)
}

// hidePassword encodes a User-Password (RFC 2865, 5.2).
func hidePassword(password, secret string, authenticator []byte) []byte {
	out := make([]byte, max(md5.Size, (len(password)+md5.Size-1)/md5.Size*md5.Size))
	copy(out, password)
	last := authenticator
	for i := 0; i < len(out); i += md5.Size {
		b := md5.Sum(append([]byte(secret), last...))
		for j := range b {
			out[i+j] ^= b[j]
		}
		last = out[i : i+md5.Size]
	}
	return out
}
