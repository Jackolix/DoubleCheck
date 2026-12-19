// Package clientmsi holds the Windows client that belongs to this server: the
// MSI of the same version, which machines download to update themselves.
//
// The release workflow puts three files into dist before it builds the server:
//
//	DoubleCheck.msi
//	update.txt      the manifest: version, size and SHA-256 of the MSI
//	update.sig      RSA signature of the manifest (scripts/sign-client.sh)
//
// The server only passes them on. Machines check the signature with the public
// keys in their own program, so a server that was taken over cannot make them
// install anything else.
package clientmsi

import (
	"bytes"
	"crypto/sha256"
	"embed"
	"encoding/hex"
	"errors"
	"fmt"
	"io/fs"
)

//go:embed all:dist
var dist embed.FS

// ErrNone means that the server was built without a client.
var ErrNone = errors.New("no Windows client in this build")

// Package is a signed client MSI.
type Package struct {
	Version   string
	MSI       []byte
	Manifest  []byte
	Signature []byte
}

// Manifest returns the manifest of an MSI. Every byte of it is signed.
func Manifest(version string, msi []byte) []byte {
	sum := sha256.Sum256(msi)
	return fmt.Appendf(nil, "DoubleCheck client update 1\nversion %s\nsize %d\nsha256 %s\n",
		version, len(msi), hex.EncodeToString(sum[:]))
}

// Embedded returns the client for this server version, or ErrNone.
func Embedded(version string) (*Package, error) {
	files, err := fs.Sub(dist, "dist")
	if err != nil {
		return nil, err
	}
	return load(files, version)
}

func load(files fs.FS, version string) (*Package, error) {
	p := &Package{Version: version}
	var err error
	if p.MSI, err = fs.ReadFile(files, "DoubleCheck.msi"); errors.Is(err, fs.ErrNotExist) {
		return nil, ErrNone
	} else if err != nil {
		return nil, err
	}
	if p.Manifest, err = fs.ReadFile(files, "update.txt"); err != nil {
		return nil, err
	}
	if p.Signature, err = fs.ReadFile(files, "update.sig"); err != nil {
		return nil, err
	}
	if !bytes.Equal(p.Manifest, Manifest(version, p.MSI)) {
		return nil, fmt.Errorf("update.txt does not describe DoubleCheck.msi as version %s", version)
	}
	return p, nil
}
