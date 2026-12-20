//go:build windows

package main

import (
	"context"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"time"

	"golang.org/x/sys/windows"
	"golang.org/x/sys/windows/registry"
	"golang.org/x/sys/windows/svc"
	"golang.org/x/sys/windows/svc/mgr"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

const (
	serviceName    = "DoubleCheck"
	serviceDisplay = "DoubleCheck Server"
	serviceDesc    = "Two-factor authentication server for Windows sign-in (API and web console)."
	shortcutName   = "DoubleCheck - Web console.url"
)

func runningAsService() bool {
	ok, err := svc.IsWindowsService()
	return err == nil && ok
}

type windowsService struct {
	logFile *rotatingFile
}

func (s *windowsService) Execute(_ []string, requests <-chan svc.ChangeRequest, status chan<- svc.Status) (bool, uint32) {
	status <- svc.Status{State: svc.StartPending}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	errc := make(chan error, 1)
	go func() { errc <- serve(ctx, s.logFile) }()
	status <- svc.Status{State: svc.Running, Accepts: svc.AcceptStop | svc.AcceptShutdown}
	for {
		select {
		case req := <-requests:
			switch req.Cmd {
			case svc.Interrogate:
				status <- req.CurrentStatus
			case svc.Stop, svc.Shutdown:
				status <- svc.Status{State: svc.StopPending, WaitHint: 25000}
				cancel()
				select {
				case <-errc:
				case <-time.After(25 * time.Second):
				}
				return false, 0
			}
		case err := <-errc:
			if err != nil {
				fmt.Fprintf(s.logFile, "time=%s level=ERROR msg=%q\n", time.Now().Format(time.RFC3339), "server stopped: "+err.Error())
				return true, 1
			}
			return false, 0
		}
	}
}

func runService() error {
	dataDir := os.Getenv("DOUBLECHECK_DATA_DIR")
	if dataDir == "" {
		dataDir = config.DefaultDataDir()
	}
	lf, err := openRotatingFile(filepath.Join(dataDir, "logs", "doublecheck.log"), 20<<20, 5)
	if err != nil {
		return err
	}
	defer lf.Close()
	if err := writeConsoleShortcut(); err != nil {
		// The server works without it.
		fmt.Fprintf(lf, "time=%s level=WARN msg=%q\n", time.Now().Format(time.RFC3339), "no Start menu link to the web console: "+err.Error())
	}
	return svc.Run(serviceName, &windowsService{logFile: lf})
}

func serviceCommand(args []string) error {
	if len(args) == 0 {
		return errors.New("usage: doublecheck service install|uninstall|start|stop")
	}
	m, err := mgr.Connect()
	if err != nil {
		return fmt.Errorf("connect to the service manager (run as administrator): %w", err)
	}
	defer m.Disconnect()

	switch args[0] {
	case "install":
		exe, err := os.Executable()
		if err != nil {
			return err
		}
		dataDir := os.Getenv("DOUBLECHECK_DATA_DIR")
		if dataDir == "" {
			dataDir = config.DefaultDataDir()
		}
		if err := secureDataDir(dataDir); err != nil {
			return err
		}
		s, err := m.CreateService(serviceName, exe, mgr.Config{
			DisplayName: serviceDisplay, Description: serviceDesc,
			StartType: mgr.StartAutomatic, DelayedAutoStart: true,
		}, "serve")
		if err != nil {
			return fmt.Errorf("create service: %w", err)
		}
		defer s.Close()
		_ = s.SetRecoveryActions([]mgr.RecoveryAction{
			{Type: mgr.ServiceRestart, Delay: 5 * time.Second},
			{Type: mgr.ServiceRestart, Delay: 30 * time.Second},
			{Type: mgr.ServiceRestart, Delay: 2 * time.Minute},
		}, 24*60*60)
		if os.Getenv("DOUBLECHECK_DATA_DIR") != "" {
			if err := setServiceEnv("DOUBLECHECK_DATA_DIR=" + dataDir); err != nil {
				return err
			}
		}
		fmt.Printf("installed service %q\n  data directory: %s\n  settings file:  %s\nStart it with: doublecheck service start\n",
			serviceName, dataDir, filepath.Join(dataDir, "doublecheck.env"))
		return nil
	case "uninstall":
		s, err := m.OpenService(serviceName)
		if err != nil {
			return fmt.Errorf("service %q is not installed", serviceName)
		}
		defer s.Close()
		_, _ = s.Control(svc.Stop)
		if err := s.Delete(); err != nil {
			return err
		}
		if err := removeConsoleShortcut(); err != nil {
			fmt.Fprintln(os.Stderr, "warning: the Start menu link was not removed:", err)
		}
		fmt.Println("service removed (the data directory was kept)")
		return nil
	case "start":
		s, err := m.OpenService(serviceName)
		if err != nil {
			return fmt.Errorf("service %q is not installed", serviceName)
		}
		defer s.Close()
		return s.Start()
	case "stop":
		s, err := m.OpenService(serviceName)
		if err != nil {
			return fmt.Errorf("service %q is not installed", serviceName)
		}
		defer s.Close()
		_, err = s.Control(svc.Stop)
		return err
	default:
		return fmt.Errorf("unknown service command %q", args[0])
	}
}

// consoleShortcutPath is the link to the web console in the Start menu of all
// users.
func consoleShortcutPath() (string, error) {
	dir, err := windows.KnownFolderPath(windows.FOLDERID_CommonPrograms, windows.KF_FLAG_DEFAULT)
	if err != nil {
		return "", err
	}
	return filepath.Join(dir, shortcutName), nil
}

// writeConsoleShortcut runs on every service start, not on install: the address
// is only configured after installing, and it can change later.
func writeConsoleShortcut() error {
	cfg, err := config.Load(false)
	if err != nil {
		return err
	}
	path, err := consoleShortcutPath()
	if err != nil {
		return err
	}
	return os.WriteFile(path, []byte("[InternetShortcut]\r\nURL="+cfg.ConsoleURL()+"\r\n"), 0o644)
}

func removeConsoleShortcut() error {
	path, err := consoleShortcutPath()
	if err != nil {
		return err
	}
	if err := os.Remove(path); err != nil && !errors.Is(err, os.ErrNotExist) {
		return err
	}
	return nil
}

// secureDataDir creates the data directory and restricts it to SYSTEM and
// Administrators: it holds the master key and the database.
func secureDataDir(dir string) error {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	out, err := exec.Command("icacls", dir, "/inheritance:r",
		"/grant:r", "*S-1-5-18:(OI)(CI)F", // SYSTEM
		"/grant:r", "*S-1-5-32-544:(OI)(CI)F", // Administrators
	).CombinedOutput()
	if err != nil {
		return fmt.Errorf("restrict permissions on %s: %v: %s", dir, err, out)
	}
	return nil
}

func setServiceEnv(vars ...string) error {
	k, err := registry.OpenKey(registry.LOCAL_MACHINE, `SYSTEM\CurrentControlSet\Services\`+serviceName, registry.SET_VALUE)
	if err != nil {
		return err
	}
	defer k.Close()
	return k.SetStringsValue("Environment", vars)
}
