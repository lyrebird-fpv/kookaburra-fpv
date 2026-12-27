// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	_ "embed"
	"os"
	"os/exec"
	"path/filepath"
	"syscall"
)

//go:embed files/kooka-core.exe
var decoderBin []byte

const decoderName, adbName = "kooka-core.exe", "adb.exe"

func hide(c *exec.Cmd) {
	c.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: 0x08000000}
}

func adbPlaces() []string {
	return []string{filepath.Join(os.Getenv("LOCALAPPDATA"), `Android\Sdk\platform-tools\adb.exe`), filepath.Join(os.Getenv("ANDROID_HOME"), `platform-tools\adb.exe`), `C:\platform-tools\adb.exe`}
}
func players() []string {
	return []string{filepath.Join(os.Getenv("ProgramFiles"), `VideoLAN\VLC\vlc.exe`), filepath.Join(os.Getenv("ProgramFiles(x86)"), `VideoLAN\VLC\vlc.exe`)}
}
func openThing(s string) error {
	c := exec.Command("rundll32", "url.dll,FileProtocolHandler", s)
	return c.Start()
}

// The app's window: Edge or Chrome without tabs, else the usual browser.
func openWindow(url string) {
	for _, r := range []string{"ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"} {
		for _, b := range []string{`Microsoft\Edge\Application\msedge.exe`, `Google\Chrome\Application\chrome.exe`} {
			p := filepath.Join(os.Getenv(r), b)
			if os.Getenv(r) != "" && isFile(p) && exec.Command(p, "--app="+url, "--window-size=1040,800").Start() == nil {
				return
			}
		}
	}
	_ = openThing(url)
}
