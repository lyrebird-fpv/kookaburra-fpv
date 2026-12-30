// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	"archive/zip"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
)

const bundleName = "Kookaburra logs.zip"
const clipBytes = 12 << 20 // of the newest recording: enough to work on the decoder, small enough to attach

// Only reads. No serial numbers, no Wi-Fi, no personal files.
const facts = `echo "== build"; for p in ro.dji.build.version ro.product.model ro.product.device ro.build.version.release init.svc.dji_sdrs_agent; do echo "$p=$(getprop $p)"; done; echo "selinux=$(getenforce 2>/dev/null) uid=$(id -u)"; uname -rm
echo "== up"; uptime; echo "== memory"; head -n 6 /proc/meminfo; echo "== storage"; df -k /data/local/tmp; grep -E "media_rw|sdcard" /proc/mounts; ls -la /mnt/media_rw /mnt/media_rw/sdcard0/Kookaburra 2>&1 | head -n 40; cat /sys/class/udc/*/state
echo "== processor"; grep -c ^processor /proc/cpuinfo; grep -E "Features|CPU part" /proc/cpuinfo | sort -u; for c in /sys/devices/system/cpu/cpu[0-9]*; do echo "$c $(cat $c/cpufreq/scaling_cur_freq 2>/dev/null) of $(cat $c/cpufreq/cpuinfo_max_freq 2>/dev/null)"; done
echo "== busiest"; top -b -n1 2>&1 | head -n 22; echo "== heat"; for z in /sys/class/thermal/thermal_zone*; do echo "$(cat $z/type 2>/dev/null) $(cat $z/temp 2>/dev/null)"; done
echo "== tinkerglass"; readlink /vendor/tinkerglass/current; ls /vendor/tinkerglass/current/mods; for f in last_boot last_crash; do echo "-- $f"; tail -n 20 /data/tinkerglass/state/$f 2>/dev/null; done; echo "-- log"; tail -n 200 /data/tinkerglass/log/tinkerglass.log 2>/dev/null
echo "== OpenOFDM"; for f in $(ls /data/tinkerglass/run/*/open_ofdm.log 2>/dev/null); do tail -n 100 $f; done; echo "== KOOKABURRA from the goggles' menu"; for f in live rx wifi-send; do [ -f /dev/kooka-$f.log ] && echo "-- still running: $f" && tail -c 60000 /dev/kooka-$f.log; done; for f in .3 .2 .1 ""; do [ -f /data/local/tmp/kooka-menu.log$f ] && echo "-- kooka-menu.log$f" && tail -c 60000 /data/local/tmp/kooka-menu.log$f; done; cat /data/local/tmp/kooka-add-result 2>/dev/null; echo "== recorder"; tail -n 200 /data/local/tmp/kooka-capture.log 2>/dev/null; cat /data/local/tmp/kooka-keep.log /data/local/tmp/kooka-result 2>/dev/null; echo "== Wi-Fi self-test"; cat /data/local/tmp/kooka-wifi.log /data/local/tmp/kooka-wifi-result 2>/dev/null; dmesg 2>/dev/null | grep -iE "sprd-wlan|WCN" | grep -vE "iwnpi\]|NPI_MSG|loopcheck" | tail -n 150; true`

// After every step: what happened, what the goggles say, and a piece of the newest recording, in one file.
func (a *App) saveLogs(ask bool) error {
	s := a.get()
	if ask && s.Conn.State == "ok" {
		out, err := a.cmd(40*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", facts)
		if err != nil {
			out += "\n(ended early: " + err.Error() + ")"
		}
		a.mu.Lock()
		a.facts = time.Now().Format("2006-01-02 15:04:05") + "\n" + out
		a.mu.Unlock()
	}
	flights := filepath.Join(a.rec, "kooka-logs")
	if ask && s.Conn.State == "ok" {
		a.fetchFlights(s)
	}
	a.mu.Lock()
	hist, facts := strings.Join(a.hist, "\n\n"), a.facts
	a.mu.Unlock()
	clean := func(t string) string {
		if s.Conn.Serial != "" {
			t = strings.ReplaceAll(t, s.Conn.Serial, "(serial)")
		}
		if h, err := os.UserHomeDir(); err == nil && len(h) > 3 {
			t = strings.ReplaceAll(t, h, "(home)")
		}
		return t
	}
	if err := os.MkdirAll(a.rec, 0o755); err != nil {
		return err
	}
	tmp := filepath.Join(a.rec, bundleName+".part")
	f, err := os.Create(tmp)
	if err != nil {
		return err
	}
	z := zip.NewWriter(f)
	put := func(name, text string) error {
		w, err := z.Create(name)
		if err == nil {
			_, err = io.WriteString(w, clean(text))
		}
		return err
	}
	err = put("report.txt", "helper "+version+"\n"+a.report())
	if err == nil {
		err = put("steps.txt", hist)
	}
	if err == nil {
		err = put("goggles.txt", facts)
	}
	if err == nil {
		all, _ := filepath.Glob(filepath.Join(flights, "*.log"))
		slices.Sort(all)
		for _, p := range all[max(0, len(all)-30):] {
			if b, e := os.ReadFile(p); e == nil && err == nil {
				err = put("flights/"+filepath.Base(p), string(b))
			}
		}
	}
	if b, e := os.ReadFile(filepath.Join(flights, "video.sample")); e == nil && err == nil && len(b) < 4<<20 { // the beginning of a video that the goggles could not show
		w, e := z.Create("flights/video.sample")
		if e == nil {
			_, e = w.Write(b)
		}
		err = e
	}
	if err == nil {
		err = addClip(z, a.rec)
	}
	if e := z.Close(); err == nil {
		err = e
	}
	if e := f.Close(); err == nil {
		err = e
	}
	if err != nil {
		os.Remove(tmp)
		return err
	}
	return os.Rename(tmp, filepath.Join(a.rec, bundleName))
}

func addClip(z *zip.Writer, dir string) error {
	all, _ := filepath.Glob(filepath.Join(dir, "kookaburra-*.iqp"))
	newest, at := "", time.Time{}
	for _, p := range all {
		if i, err := os.Stat(p); err == nil && i.ModTime().After(at) {
			newest, at = p, i.ModTime()
		}
	}
	if newest == "" {
		return nil
	}
	r, err := os.Open(newest)
	if err != nil {
		return err
	}
	defer r.Close()
	w, err := z.Create("clip-" + filepath.Base(newest))
	if err == nil {
		_, err = io.Copy(w, io.LimitReader(r, clipBytes))
	}
	return err
}

func (a *App) remember(kind, end string) {
	a.mu.Lock()
	defer a.mu.Unlock()
	a.hist = append(a.hist, fmt.Sprintf("=== %s, %s: %s\n%s", time.Now().Format("2006-01-02 15:04:05"), kind, end, strings.Join(a.s.Job.Log, "\n")))
	if n := len(a.hist); n > 40 {
		a.hist = a.hist[n-40:]
	}
}

// One file for every time that KOOKABURRA was open, into a folder with the same name as on the goggles.
func (a *App) fetchFlights(s State) {
	const dir = "/data/local/tmp/kooka-logs"
	a.learnID(s)
	if o, _ := a.cmd(10*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "ls "+dir+"/*.log 2>/dev/null"); !strings.Contains(o, "kooka-logs/") {
		return
	}
	if os.MkdirAll(a.rec, 0o755) != nil {
		return
	}
	if o, err := a.cmd(2*time.Minute, s.Adb, "-s", s.Conn.Serial, "pull", dir, a.rec); err != nil {
		a.log("the flight logs could not be copied: " + strings.TrimSpace(o))
	}
}
