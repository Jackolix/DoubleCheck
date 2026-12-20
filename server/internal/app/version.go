package app

import (
	"cmp"
	"context"
	"strconv"
	"strings"
)

// releaseVersion is a version number of a release, such as 2.5.1.
type releaseVersion [3]int

// parseRelease reads "2.5.1". Anything else ("dev", "main", "") is not a
// release, and cannot be compared with one.
func parseRelease(s string) (v releaseVersion, ok bool) {
	parts := strings.Split(s, ".")
	if len(parts) != len(v) {
		return v, false
	}
	for i, p := range parts {
		n, err := strconv.ParseUint(p, 10, 31)
		if err != nil {
			return v, false
		}
		v[i] = int(n)
	}
	return v, true
}

func (v releaseVersion) compare(w releaseVersion) int {
	return cmp.Or(cmp.Compare(v[0], w[0]), cmp.Compare(v[1], w[1]), cmp.Compare(v[2], w[2]))
}

// ClientOutdated reports whether a Windows client is older than this server.
// Server and client are released together with the same version number. It is
// false when one of them is not a release. Clients before the first one that
// reports its real version all say 1.1.0, so they count as outdated.
func ClientOutdated(clientVersion string) bool {
	server, ok := parseRelease(Version)
	if !ok {
		return false
	}
	client, ok := parseRelease(clientVersion)
	return ok && client.compare(server) < 0
}

// serverOutdated reports whether a release is newer than this server. It is
// false when one of them is not a release.
func serverOutdated(release string) bool {
	server, ok := parseRelease(Version)
	if !ok {
		return false
	}
	latest, ok := parseRelease(release)
	return ok && server.compare(latest) < 0
}

// outdatedClients returns the outdated versions the tenant's machines have,
// and how many machines that are.
func (a *App) outdatedClients(ctx context.Context, tenantID string) (versions []string, machines int, err error) {
	counts, err := a.Store.CountClientVersions(ctx, tenantID)
	if err != nil {
		return nil, 0, err
	}
	for _, c := range counts {
		if ClientOutdated(c.ClientVersion) {
			versions = append(versions, c.ClientVersion)
			machines += c.Machines
		}
	}
	return versions, machines, nil
}
