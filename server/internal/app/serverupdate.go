package app

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const (
	// latestReleaseURL is GitHub's newest release that is neither a draft nor
	// a pre-release.
	latestReleaseURL = "https://api.github.com/repos/Jackolix/DoubleCheck/releases/latest"
	releaseNotesURL  = "https://github.com/Jackolix/DoubleCheck/releases/tag/v"

	releaseCheckEvery   = 24 * time.Hour
	releaseCheckTimeout = 10 * time.Second
	releaseCheckKey     = "server_release"
)

// releaseCheck is what the server remembers of its checks for a new release,
// for all replicas and across restarts.
type releaseCheck struct {
	CheckedAt time.Time `json:"checked_at"` // the last attempt, also one that failed
	Version   string    `json:"version"`    // the newest release, as of the last check that worked
}

// ServerUpdate is what the console shows about new versions of the server.
type ServerUpdate struct {
	CheckEnabled bool
	Version      string // what this server runs
	Available    string // a newer release; "" when none is known
}

// ReleaseNotesURL is the page of the available release.
func (u ServerUpdate) ReleaseNotesURL() string { return releaseNotesURL + u.Available }

// serverSettings returns the settings of the tenant whose administrators run
// the server: the only one, or the platform's in multi mode.
func (a *App) serverSettings(ctx context.Context) (Settings, error) {
	tenant := a.DefaultTenant
	if a.Mode() == config.ModeMulti {
		tenant = a.PlatformTenant
	}
	t, err := tenant(ctx)
	if err != nil {
		return Settings{}, err
	}
	return parseSettings(t.Settings), nil
}

func (a *App) lastReleaseCheck(ctx context.Context) (c releaseCheck, err error) {
	raw, err := a.Store.GetState(ctx, releaseCheckKey)
	if errors.Is(err, store.ErrNotFound) {
		return c, nil
	}
	if err != nil {
		return c, err
	}
	return c, json.Unmarshal([]byte(raw), &c)
}

// GetServerUpdate tells the administrators who can update the server whether
// there is a newer release. In multi mode these are the platform admins.
func (a *App) GetServerUpdate(ctx context.Context, actor Actor) (ServerUpdate, error) {
	if a.Mode() == config.ModeMulti && actor.Role != store.RolePlatformAdmin {
		return ServerUpdate{}, Forbidden("only platform administrators can update the server")
	}
	s, err := a.serverSettings(ctx)
	if err != nil {
		return ServerUpdate{}, err
	}
	u := ServerUpdate{CheckEnabled: s.CheckServerUpdates, Version: Version}
	if !u.CheckEnabled {
		return u, nil
	}
	c, err := a.lastReleaseCheck(ctx)
	if err != nil {
		return ServerUpdate{}, err
	}
	if serverOutdated(c.Version) {
		u.Available = c.Version
	}
	return u, nil
}

// SetServerUpdateCheck turns the check for new releases on or off for a
// platform administrator. In single mode it is one of the settings.
func (a *App) SetServerUpdateCheck(ctx context.Context, actor Actor, on bool) (ServerUpdate, error) {
	s, err := a.GetSettings(ctx, actor.TenantID)
	if err != nil {
		return ServerUpdate{}, err
	}
	s.CheckServerUpdates = on
	if _, err := a.UpdateSettings(ctx, actor, s); err != nil {
		return ServerUpdate{}, err
	}
	return a.GetServerUpdate(ctx, actor)
}

// CheckServerReleaseIfDue asks GitHub once a day for the newest release. It
// does not while the check is off, before the setup is done, or when this
// server is not a release itself. A failed check is not repeated before the
// next day either, and keeps what is known.
func (a *App) CheckServerReleaseIfDue(ctx context.Context) {
	if _, ok := parseRelease(Version); !ok {
		return
	}
	release, ok, err := a.Store.TryLock(ctx, "server-release")
	if err != nil || !ok {
		return
	}
	defer release()
	if err := a.checkServerRelease(ctx); err != nil {
		a.Log.Error("check for a new server version", "err", err)
	}
}

func (a *App) checkServerRelease(ctx context.Context) error {
	s, err := a.serverSettings(ctx)
	if err != nil || !s.CheckServerUpdates {
		return err
	}
	if required, err := a.SetupRequired(ctx); err != nil || required {
		return err
	}
	c, err := a.lastReleaseCheck(ctx)
	if err != nil {
		return err
	}
	now := a.now()
	// A time in the future is from before the server's clock was corrected.
	if age := now.Sub(c.CheckedAt); age >= 0 && age < releaseCheckEvery {
		return nil
	}
	c.CheckedAt = now
	if v, err := fetchLatestRelease(ctx, a.ReleaseURL); err != nil {
		// Expected on servers without internet access.
		a.Log.Info("could not check for a new server version; trying again in a day", "err", err)
	} else {
		c.Version = v
	}
	raw, _ := json.Marshal(c)
	return a.Store.SetState(ctx, releaseCheckKey, string(raw))
}

// fetchLatestRelease returns the version of the newest release. The request
// says nothing about this server.
func fetchLatestRelease(ctx context.Context, url string) (string, error) {
	ctx, cancel := context.WithTimeout(ctx, releaseCheckTimeout)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, url, nil)
	if err != nil {
		return "", err
	}
	req.Header.Set("User-Agent", "DoubleCheck") // GitHub requires one
	req.Header.Set("Accept", "application/vnd.github+json")
	resp, err := httpClient.Do(req)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return "", fmt.Errorf("the release server answered %s", resp.Status)
	}
	var r struct {
		Tag        string `json:"tag_name"`
		Draft      bool   `json:"draft"`
		Prerelease bool   `json:"prerelease"`
	}
	if err := json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&r); err != nil {
		return "", fmt.Errorf("read the latest release: %w", err)
	}
	version, tagged := strings.CutPrefix(r.Tag, "v")
	if _, ok := parseRelease(version); !ok || !tagged || r.Draft || r.Prerelease {
		return "", fmt.Errorf("%.64q is not a release", r.Tag)
	}
	return version, nil
}
