package clientmsi

import (
	"errors"
	"testing"
	"testing/fstest"
)

func TestLoad(t *testing.T) {
	msi := []byte("an MSI")
	files := func(version string, content []byte) fstest.MapFS {
		return fstest.MapFS{"DoubleCheck.msi": {Data: content}, "update.txt": {Data: Manifest(version, msi)},
			"update.sig": {Data: []byte("signature")}}
	}
	// scripts/sign-client.sh and the client's updater rely on this exact text.
	const manifest = "DoubleCheck client update 1\nversion 2.7.0\nsize 6\n" +
		"sha256 57dc877dfd2d02ee94fa6b22360d85a823007318b0de9c9630d441d3de60dd3b\n"
	if got := string(Manifest("2.7.0", msi)); got != manifest {
		t.Fatalf("manifest: %q", got)
	}
	if p, err := load(files("2.7.0", msi), "2.7.0"); err != nil || p.Version != "2.7.0" || string(p.MSI) != "an MSI" {
		t.Fatalf("load: %v, %v", p, err)
	}
	if _, err := load(fstest.MapFS{}, "2.7.0"); !errors.Is(err, ErrNone) {
		t.Fatalf("without an MSI: %v", err)
	}
	if _, err := load(files("2.6.0", msi), "2.7.0"); err == nil {
		t.Fatal("accepted the MSI of another version")
	}
	if _, err := load(files("2.7.0", []byte("another")), "2.7.0"); err == nil {
		t.Fatal("accepted an MSI that the manifest does not describe")
	}
}
