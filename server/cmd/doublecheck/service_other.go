//go:build !windows

package main

import "errors"

func runningAsService() bool { return false }

func runService() error { return errors.New("not a Windows service") }

func serviceCommand([]string) error {
	return errors.New("the service command is only available on Windows; use systemd or Docker elsewhere")
}
