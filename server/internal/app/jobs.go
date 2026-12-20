package app

import (
	"context"
	"time"
)

// RunJobs runs background work until ctx is cancelled: scheduled directory
// syncs every minute, cleanup every hour and a check for a new server version
// every day. With PostgreSQL every job takes
// a cluster-wide lock, so N replicas run each job once.
func (a *App) RunJobs(ctx context.Context) {
	a.cleanup(ctx)
	minute := time.NewTicker(time.Minute)
	defer minute.Stop()
	lastCleanup := time.Now()
	for {
		select {
		case <-ctx.Done():
			return
		case <-minute.C:
			a.scheduleDirectorySyncs(ctx)
			a.CheckServerReleaseIfDue(ctx)
			if time.Since(lastCleanup) >= time.Hour {
				a.cleanup(ctx)
				lastCleanup = time.Now()
			}
		}
	}
}

func (a *App) scheduleDirectorySyncs(ctx context.Context) {
	configs, err := a.Store.ListEnabledDirectoryConfigs(ctx)
	if err != nil {
		a.Log.Error("list directory configs", "err", err)
		return
	}
	for _, c := range configs {
		release, ok, err := a.Store.TryLock(ctx, "directory-sync:"+c.TenantID)
		if err != nil || !ok {
			continue
		}
		func() {
			defer release()
			syncCtx, cancel := context.WithTimeout(ctx, 30*time.Minute)
			defer cancel()
			a.SyncDirectoryIfDue(syncCtx, c)
		}()
	}
}

func (a *App) cleanup(ctx context.Context) {
	release, ok, err := a.Store.TryLock(ctx, "cleanup")
	if err != nil || !ok {
		return
	}
	defer release()
	now := a.now()
	steps := []struct {
		name string
		fn   func() (int64, error)
	}{
		{"expired sessions", func() (int64, error) { return a.Store.DeleteExpiredSessions(ctx, now) }},
		{"abandoned enrollments", func() (int64, error) { return a.Store.DeletePendingMethods(ctx, now.Add(-pendingTTL)) }},
		{"old audit events", func() (int64, error) {
			if a.Cfg.AuditRetentionDays <= 0 {
				return 0, nil
			}
			return a.Store.DeleteAuditEventsBefore(ctx, now.AddDate(0, 0, -a.Cfg.AuditRetentionDays))
		}},
		{"old directory runs", func() (int64, error) { return a.Store.DeleteDirectoryRunsBefore(ctx, now.AddDate(0, 0, -90)) }},
		{"interrupted directory runs", func() (int64, error) {
			return 0, a.Store.FailStaleDirectoryRuns(ctx, now.Add(-2*time.Hour), now)
		}},
	}
	for _, s := range steps {
		n, err := s.fn()
		if err != nil {
			a.Log.Error("cleanup failed", "step", s.name, "err", err)
		} else if n > 0 {
			a.Log.Info("cleanup", "step", s.name, "removed", n)
		}
	}
}
