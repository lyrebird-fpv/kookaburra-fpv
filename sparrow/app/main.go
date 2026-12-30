// SPDX-License-Identifier: GPL-2.0-only
// Kookaburra Sparrow test: Kookaburra's other way to transmit, through the G3's main radio, in four steps that open one after the other. A program of its own beside the Kookaburra Helper: own folders, own files on the goggles, nothing of the helper's is touched.
package main

import (
	"archive/zip"
	"bufio"
	"bytes"
	"context"
	"crypto/rand"
	"crypto/sha256"
	"embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"time"
)

//go:embed ui.html
var page []byte

//go:embed files/*
var files embed.FS

// The steps that transmit with the main radio: open since the cut-off against heat was seen to work on real goggles (S18, three runs with the amplifier off)
const transmits = true
const version = "S21"
const remote = "/data/local/tmp/kooka-sparrow"

var onGoggles = []string{"sparrow.sh", "sparrow-core", "sparrow-rx", "ap.bin", "l1c-rx.bin", "l1c-tx.bin", "notes.bin"}
var adbURL = "https://dl.google.com/android/repository/platform-tools-latest-windows.zip"

type Conn struct {
	State  string `json:"state"` // none, unauthorized, offline, several, ok
	Serial string `json:"serial"`
	Build  string `json:"build"`
	Root   bool   `json:"root"`
	Show   bool   `json:"show"` // tinkerglass's PC Display is there
	Left   bool   `json:"left"` // files of ours are on the goggles
}
type Run struct {
	OK     bool     `json:"ok"`
	Why    string   `json:"why"`
	Time   string   `json:"time"`
	Secs   float64  `json:"secs"`
	Blocks int      `json:"blocks"`
	Of     int      `json:"of"`
	SNR    string   `json:"snr"`
	Hears  string   `json:"hears"` // how well the VTX hears the goggles, dB
	Off    string   `json:"off"`
	Good   []string `json:"good"`
	Bad    []string `json:"bad"`
	Power  string   `json:"power"`
}
type State struct {
	Version  string          `json:"version"`
	FilesErr string          `json:"filesErr"`
	Adb      string          `json:"adb"`
	Conn     Conn            `json:"conn"`
	Vtx      string          `json:"vtx"`
	Kind     string          `json:"kind"`
	Running  bool            `json:"running"`
	Phase    string          `json:"phase"`
	Now      string          `json:"now"`
	Err      string          `json:"err"`
	Log      []string        `json:"log"`
	Runs     map[string]*Run `json:"runs"`
	RadioBad bool            `json:"radioBad"`
	Restart  bool            `json:"restart"`
	Folder   string          `json:"folder"`
	CanFetch bool            `json:"canFetch"`
	Removed  bool            `json:"removed"`
	Auto     []string        `json:"auto"`
	Round    string          `json:"round"`
}
type App struct {
	mu       sync.Mutex
	poll     sync.Mutex
	s        State
	dir, rec string
	token    string
	id       string // of these very files: a step that was passed with others does not count
	seen     time.Time
	ownAdb   bool
	halt     bool // Stop was pressed: nothing further is started by itself
	ctx      context.Context
	cancel   context.CancelFunc
}

func isFile(p string) bool        { i, e := os.Stat(p); return e == nil && i.Mode().IsRegular() }
func (a *App) set(f func(*State)) { a.mu.Lock(); f(&a.s); a.mu.Unlock() }
func (a *App) halted() bool       { a.mu.Lock(); defer a.mu.Unlock(); return a.halt }
func (a *App) phase(p string)     { a.set(func(s *State) { s.Phase = p }); a.log("- " + p) }
func (a *App) get() (s State) {
	a.mu.Lock()
	defer a.mu.Unlock()
	b, _ := json.Marshal(a.s)
	_ = json.Unmarshal(b, &s)
	return s
}
func (a *App) log(l string) {
	a.set(func(s *State) {
		s.Log = append(s.Log, l)
		if n := len(s.Log); n > 500 {
			s.Log = append([]string{}, s.Log[n-500:]...)
		}
	})
}

func (a *App) unpack() error {
	if err := os.MkdirAll(a.dir, 0o755); err != nil {
		return err
	}
	h := sha256.New()
	for _, n := range onGoggles {
		b, err := files.ReadFile("files/" + n)
		if err != nil {
			return err
		}
		h.Write(b)
		p := filepath.Join(a.dir, n)
		if have, err := os.ReadFile(p); err == nil && bytes.Equal(have, b) {
			continue
		}
		if err := os.WriteFile(p, b, 0o755); err != nil {
			return err
		}
	}
	a.id = hex.EncodeToString(h.Sum(nil))[:16]
	return nil
}

func (a *App) cmd(limit time.Duration, name string, arg ...string) (string, error) {
	ctx, stop := context.WithTimeout(context.Background(), limit)
	defer stop()
	c := exec.CommandContext(ctx, name, arg...)
	hide(c)
	c.WaitDelay = time.Second // the adb server it may start keeps the pipe open
	b, err := c.CombinedOutput()
	if errors.Is(err, exec.ErrWaitDelay) {
		err = nil
	}
	out := strings.TrimSpace(strings.ReplaceAll(string(b), "\r\n", "\n"))
	if ctx.Err() != nil {
		return out, errors.New("no answer in time")
	}
	if err != nil && out != "" {
		return out, errors.New(out)
	}
	return out, err
}
func (a *App) findAdb() {
	p := ""
	base := filepath.Dir(a.dir)
	for _, c := range append([]string{filepath.Join(a.dir, "platform-tools", adbName), filepath.Join(base, "Kookaburra", "platform-tools", adbName)}, adbPlaces()...) {
		if filepath.IsAbs(c) && isFile(c) {
			p = c
			break
		}
	}
	if p == "" {
		if q, err := exec.LookPath("adb"); err == nil {
			p = q
		}
	}
	if p != "" {
		if _, err := a.cmd(20*time.Second, p, "version"); err != nil {
			p = ""
		}
	}
	a.set(func(s *State) { s.Adb = p })
}

const probe = `echo "b=$(getprop ro.dji.build.version)"; echo "t=$(ls -d /vendor/tinkerglass /data/tinkerglass 2>/dev/null | head -n 1)"; echo "u=$(id -u)"; [ -x /vendor/tinkerglass/current/mods/pcdisplay/bin/pcdisplay_bridge ] && echo s=1; [ -d ` + remote + ` ] && echo l=1; for f in /data/tinkerglass/data/kookaburra/vtx /data/local/tmp/kooka-app/vtx ` + remote + `/vtx; do [ -f $f ] && echo "v=$(head -c 8 $f)"; done; true`

var vtxID = regexp.MustCompile(`^[0-9a-f]{8}$`)

func (a *App) look() {
	a.poll.Lock()
	defer a.poll.Unlock()
	s := a.get()
	if s.Adb == "" || s.Running {
		return
	}
	out, _ := a.cmd(25*time.Second, s.Adb, "devices")
	c := Conn{State: "none"}
	n := 0
	vtx := ""
	for _, l := range strings.Split(out, "\n") {
		f := strings.Split(strings.TrimSpace(l), "\t")
		if len(f) != 2 {
			continue
		}
		if f[1] != "device" {
			if c.State == "none" {
				c.State, c.Serial = "offline", f[0]
				if f[1] == "unauthorized" {
					c.State = "unauthorized"
				}
			}
			continue
		}
		r, err := a.cmd(12*time.Second, s.Adb, "-s", f[0], "shell", probe)
		d := Conn{State: "ok", Serial: f[0]}
		tg := false
		for _, k := range strings.Split(r, "\n") {
			k, v, _ := strings.Cut(strings.TrimSpace(k), "=")
			switch k {
			case "b":
				d.Build = v
			case "t":
				tg = v != ""
			case "u":
				d.Root = v == "0"
			case "s":
				d.Show = true
			case "l":
				d.Left = true
			case "v":
				if vtxID.MatchString(v) {
					vtx = v
				}
			}
		}
		if err == nil && (d.Build != "" || tg) {
			if n++; n > 1 {
				d = Conn{State: "several"}
			}
			c = d
		}
	}
	a.set(func(s *State) {
		if !s.Running {
			s.Conn = c
			if s.Vtx == "" && vtx != "" {
				s.Vtx = vtx
			}
		}
	})
}

// Runs a program and passes its lines on.
func (a *App) stream(limit time.Duration, line func(string), arg ...string) error {
	s := a.get()
	ctx, stop := context.WithTimeout(a.ctx, limit)
	defer stop()
	c := exec.CommandContext(ctx, s.Adb, append([]string{"-s", s.Conn.Serial}, arg...)...)
	hide(c)
	c.WaitDelay = 2 * time.Second
	r, w := io.Pipe()
	c.Stdout, c.Stderr = w, w
	if err := c.Start(); err != nil {
		return err
	}
	last := ""
	done := make(chan struct{})
	go func() {
		sc := bufio.NewScanner(r)
		sc.Buffer(nil, 1<<20)
		for sc.Scan() {
			t := strings.TrimSpace(sc.Text())
			if t == "" {
				continue
			}
			last = t
			if strings.HasPrefix(t, "radio: back") || strings.HasPrefix(t, "radio: NOT") {
				a.set(func(s *State) { s.RadioBad = strings.Contains(t, "NOT") })
			}
			if t == "restart needed" {
				a.set(func(s *State) { s.Restart = true })
			}
			if strings.HasPrefix(t, "live ") {
				a.set(func(s *State) { s.Now = t })
				continue
			}
			a.log(t)
			line(t)
		}
		_, _ = io.Copy(io.Discard, r)
		close(done)
	}()
	err := c.Wait()
	w.Close()
	<-done
	if a.ctx.Err() != nil {
		return errors.New("stopped by you")
	}
	if ctx.Err() != nil {
		return errors.New("took too long")
	}
	if err != nil {
		if last == "" {
			last = "adb " + arg[0] + " failed"
		}
		return errors.New(last)
	}
	return nil
}

// A browser with a tinkerglass page open takes the goggles away for a moment, again and again.
func (a *App) again(arg ...string) error {
	var err error
	for i := 0; i < 5; i++ {
		if err = a.stream(2*time.Minute, func(string) {}, arg...); err == nil || a.ctx.Err() != nil {
			return err
		}
		a.log("the connection was lost; trying again. Is a tinkerglass page still open? Close it")
		time.Sleep(2 * time.Second)
	}
	return fmt.Errorf("the goggles kept dropping the connection. Close every tinkerglass page and try again (%w)", err)
}
func (a *App) push() error {
	a.phase("Copying the test's files to the goggles")
	if err := a.again("shell", "mkdir -p "+remote+"; rm -f "+remote+"/stop "+remote+"/result"); err != nil {
		return err
	}
	for _, n := range onGoggles {
		if err := a.again("push", filepath.Join(a.dir, n), remote+"/"+n); err != nil {
			return err
		}
	}
	return a.again("shell", "chmod 755 "+remote+"/sparrow*")
}

var resultRe = regexp.MustCompile(`^RESULT: live [\d.]+ s bursts \d+ blocks (\d+) of (\d+)`)
var snrRe = regexp.MustCompile(`^signal .*SNR ([\d.]+) dB`)
var hearsRe = regexp.MustCompile(`^the VTX +hears us with ([\d.]+) dB in the middle, ([-\d.]+) at the least`)
var offRe = regexp.MustCompile(`^live: the signal is ([-+]?\d+ kHz)`)
var secsRe = regexp.MustCompile(`^RESULT: live ([\d.]+) s`)
var says = map[string]string{"looking for the VTX": "Calling the VTX", "connected": "Connected to the VTX", "lost": "The VTX is gone, calling again", "found, taking it over": "Found a VTX in bind mode, pairing it", "waiting for it to restart": "Paired. Waiting for the VTX to restart", "listening only": "Listening"}

// One step on the goggles. script: what sparrow.sh is told.
func (a *App) step(name, script string, limit time.Duration, passed func(*Run) string) func() error {
	return func() error {
		v := &Run{Good: []string{}, Bad: []string{}}
		if err := a.push(); err != nil {
			return err
		}
		a.phase("Starting the goggles' radio (about 20 seconds)")
		a.set(func(s *State) { delete(s.Runs, name) })
		done := false
		take := func(l string) {
			if w, ok := strings.CutPrefix(l, "state: "); ok && says[w] != "" {
				a.phase(says[w])
			}
			if w, ok := strings.CutPrefix(l, "good: "); ok {
				v.Good = append(v.Good, w)
			}
			if w, ok := strings.CutPrefix(l, "NOT GOOD: "); ok {
				v.Bad = append(v.Bad, w)
			}
			if strings.HasPrefix(l, "check: the practice") {
				a.phase("A practice run, amplifier off")
			}
			if m, ok := strings.CutPrefix(l, "time            ["); ok {
				v.Time = strings.TrimSuffix(m, "]")
			}
			if m, ok := strings.CutPrefix(l, "paired: "); ok && vtxID.MatchString(m) {
				a.setVtx(m)
			}
			if m := secsRe.FindStringSubmatch(l); m != nil {
				v.Secs, _ = strconv.ParseFloat(m[1], 64)
			}
			if m := resultRe.FindStringSubmatch(l); m != nil {
				v.Blocks, _ = strconv.Atoi(m[1])
				v.Of, _ = strconv.Atoi(m[2])
			}
			if m := snrRe.FindStringSubmatch(l); m != nil {
				v.SNR = m[1]
			}
			if m := hearsRe.FindStringSubmatch(l); m != nil {
				v.Hears = m[1]
			}
			if m := offRe.FindStringSubmatch(l); m != nil {
				v.Off = m[1]
			}
			if strings.HasPrefix(l, "transmitter: limit") {
				v.Power = strings.TrimPrefix(l, "transmitter: ")
			}
			if l == "check: all good" || strings.HasSuffix(l, ": finished") {
				done = true
			}
		}
		err := a.stream(limit, take, "shell", "sh "+remote+"/sparrow.sh "+script)
		if err != nil && a.ctx.Err() == nil && !done && !strings.HasPrefix(err.Error(), "failed: ") { // the cable was out for a moment: the goggles go on by themselves
			a.phase("The connection was lost. The goggles finish on their own; waiting for them")
			for end := time.Now().Add(limit); time.Now().Before(end) && a.ctx.Err() == nil; time.Sleep(3 * time.Second) {
				s := a.get()
				if o, e := a.cmd(10*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "cat "+remote+"/result 2>/dev/null; [ -e "+remote+"/pid ] && echo running; true"); e == nil && !strings.Contains(o, "running") {
					err = nil
					if m, bad := strings.CutPrefix(strings.TrimSpace(strings.Split(o, "\n")[0]), "failed: "); bad {
						err = errors.New("failed: " + m)
					}
					_ = a.stream(30*time.Second, take, "shell", "cat "+remote+"/log")
					break
				}
			}
		}
		if err != nil {
			err = errors.New(strings.TrimPrefix(err.Error(), "failed: "))
		} else if w := passed(v); w != "" {
			v.Why = w
		} else {
			v.OK = true
		}
		if err != nil {
			v.Why = err.Error()
		}
		a.set(func(s *State) { s.Runs[name] = v })
		if stop := a.ctx.Err() != nil || strings.HasPrefix(v.Why, "stopped"); stop && !v.OK {
			v.Why = "stopped by you" // what was passed before stays so
		} else if v.OK {
			_ = os.WriteFile(filepath.Join(a.dir, "passed-"+name), []byte(a.id), 0o600)
		} else {
			_ = os.Remove(filepath.Join(a.dir, "passed-"+name))
		}
		return err
	}
}

func (a *App) passed(name string) bool {
	b, err := os.ReadFile(filepath.Join(a.dir, "passed-"+name))
	return err == nil && string(b) == a.id
}

func (a *App) start(kind string, needGoggles bool, f func() error) error {
	a.mu.Lock()
	defer a.mu.Unlock()
	if a.s.Running {
		return errors.New("something is still running")
	}
	if needGoggles && a.s.Conn.State != "ok" {
		return errors.New("the goggles are not connected")
	}
	a.s.Kind, a.s.Running, a.s.Err, a.s.Now, a.s.Phase, a.s.Log, a.s.Removed = kind, true, "", "", "", []string{}, false
	a.halt, a.s.Round = false, ""
	a.ctx, a.cancel = context.WithCancel(context.Background())
	go func() {
		a.poll.Lock()
		err := f()
		stopped := a.ctx.Err() != nil
		a.cancel()
		if err != nil && strings.HasPrefix(err.Error(), "stopped") {
			err = nil
		}
		if stopped { // the goggles are told as well, and tidy up by themselves
			a.phase("Stopping: the goggles give their normal radio back")
			s := a.get()
			for i := 0; i < 60; i++ {
				if o, e := a.cmd(10*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "[ -d "+remote+" ] && [ -e "+remote+"/pid ] && : >"+remote+"/stop; [ -e "+remote+"/pid ] && echo running; cat "+remote+"/radio 2>/dev/null; true"); e == nil && !strings.Contains(o, "running") {
					a.set(func(s *State) { s.RadioBad = strings.Contains(o, "NOT") })
					break
				}
				time.Sleep(time.Second)
			}
			err = nil
			a.log("stopped by you")
		}
		if kind != "fetch" && kind != "remove" && kind != "auto" { // that one saves each of its runs itself
			a.saveLogs(kind)
		}
		a.poll.Unlock()
		a.set(func(s *State) {
			s.Running, s.Now, s.Round = false, "", ""
			if err != nil {
				s.Err = err.Error()
				s.Log = append(s.Log, "stopped: "+s.Err)
			}
		})
		a.look()
	}()
	return nil
}

// Everything that helps to find out what happened, in one file. No ID of the VTX in names; the text is as the goggles wrote it.
func (a *App) saveLogs(kind string) {
	_ = os.MkdirAll(a.rec, 0o755)
	s := a.get()
	d := filepath.Join(a.dir, "last-"+kind)
	_ = os.RemoveAll(d)
	_ = os.MkdirAll(d, 0o755)
	missing := false
	for _, n := range []string{"log", "live.log", "rx.log", "calls.log", "samples.bin", "samples.bin2", "samples.bin3", "samples.bin4", "samples.bin5", "samples.bin6", "samples.bin7", "saw.bin1", "saw.bin2", "saw.bin3", "saw.bin4", "rx2.log"} {
		for i := 0; i < 6; i++ { // the USB connection comes and goes: asked again until the file is here or the goggles say that there is none
			if _, err := a.cmd(time.Minute, s.Adb, "-s", s.Conn.Serial, "pull", remote+"/"+n, filepath.Join(d, n)); err == nil {
				break
			}
			if o, err := a.cmd(10*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "[ -e "+remote+"/"+n+" ] && echo there || echo none"); err == nil && strings.Contains(o, "none") {
				break
			}
			missing = i == 5
			time.Sleep(2 * time.Second)
		}
	}
	if missing {
		a.log("some of the logs could not be copied; they stay on the goggles until the next run")
	} else {
		_, _ = a.cmd(15*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "rm -f "+remote+"/samples.bin* "+remote+"/saw.bin* "+remote+"/calls.bin "+remote+"/sensors.* "+remote+"/rx2.log")
	}
	var b strings.Builder
	r, _ := json.MarshalIndent(s.Runs, "", " ")
	fmt.Fprintf(&b, "Kookaburra Sparrow test %s (%s), %s\ngoggles %s, root %v\nstep: %s\nerror: %s\nresults: %s\n\n%s\n", version, a.id, time.Now().Format(time.RFC3339), s.Conn.Build, s.Conn.Root, kind, s.Err, r, strings.Join(s.Log, "\n"))
	_ = os.WriteFile(filepath.Join(d, "report.txt"), []byte(b.String()), 0o644)
	f, err := os.Create(filepath.Join(a.rec, "Sparrow logs.zip"))
	if err != nil {
		return
	}
	defer f.Close()
	z := zip.NewWriter(f)
	for _, k := range []string{"listen", "check", "short", "two", "five", "ten"} {
		l, _ := os.ReadDir(filepath.Join(a.dir, "last-"+k))
		for _, e := range l {
			if b, err := os.ReadFile(filepath.Join(a.dir, "last-"+k, e.Name())); err == nil {
				if w, err := z.Create(k + "/" + e.Name()); err == nil {
					_, _ = w.Write(b)
				}
			}
		}
	}
	_ = z.Close()
}

func (a *App) fetchAdb() error {
	a.phase("Downloading adb from Google")
	r, err := (&http.Client{Timeout: 10 * time.Minute}).Get(adbURL)
	if err != nil {
		return err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return fmt.Errorf("download: %s", r.Status)
	}
	b, err := io.ReadAll(io.LimitReader(r.Body, 100<<20))
	if err != nil {
		return err
	}
	z, err := zip.NewReader(bytes.NewReader(b), int64(len(b)))
	if err != nil {
		return err
	}
	d := filepath.Join(a.dir, "platform-tools")
	if err := os.MkdirAll(d, 0o755); err != nil {
		return err
	}
	for _, f := range z.File {
		n := filepath.Base(f.Name)
		if f.FileInfo().IsDir() || filepath.Ext(n) != ".exe" && filepath.Ext(n) != ".dll" && filepath.Ext(n) != ".txt" {
			continue
		}
		i, err := f.Open()
		if err != nil {
			return err
		}
		c, err := io.ReadAll(io.LimitReader(i, 60<<20))
		i.Close()
		if err != nil {
			return err
		}
		if err := os.WriteFile(filepath.Join(d, n), c, 0o755); err != nil {
			return err
		}
	}
	a.findAdb()
	if a.get().Adb == "" {
		return errors.New("the downloaded adb does not start")
	}
	return nil
}

const removeCmd = `D=` + remote + `; if [ -d $D ]; then i=0; while [ -e $D/pid ] && read N <$D/pid && [ -d "/proc/$N" ] && [ $i -lt 90 ]; do : >$D/stop; sleep 1; i=$((i+1)); done; [ -z "$(pidof sparrow-rx)" ] || { kill -KILL $(pidof sparrow-rx); $D/sparrow-rx stock; }; for p in $(pidof sparrow-core); do kill -KILL $p; done; rm -rf $D; rm -f /dev/sparrow-*; fi; [ -d $D ] && echo "failed: still there" || echo "all removed"`

// The VTX that belongs to these goggles: remembered on the PC as well.
func (a *App) setVtx(id string) {
	a.set(func(s *State) { s.Vtx = id })
	_ = os.WriteFile(filepath.Join(a.dir, "vtx-id"), []byte(id), 0o600)
}

// The runs that transmit: how long, and which step has to have passed before
var sends = map[string]struct {
	secs   int
	before string
}{"short": {40, "check"}, "two": {130, "short"}, "five": {310, "two"}, "ten": {610, "five"}}

func picture(v *Run, secs int) string {
	if v.Secs < 0.75*float64(secs) {
		return fmt.Sprintf("the picture was there for %.0f seconds only", v.Secs)
	}
	if v.Blocks < 200 {
		return "too little of the picture came through"
	}
	return ""
}

func (a *App) do(what, arg string) error {
	s := a.get()
	id := strings.ToLower(strings.TrimSpace(arg))
	ready := func(before string) error {
		if s.Conn.State == "ok" && !s.Conn.Root {
			return errors.New("the goggles do not give this app the access it needs, so nothing was started")
		}
		if !s.Conn.Show && what != "check" && what != "auto" {
			return errors.New("tinkerglass's PC Display is not installed on the goggles")
		}
		if s.RadioBad || s.Restart {
			return errors.New("restart the goggles first")
		}
		if before != "" && !a.passed(before) {
			return errors.New("do the step before this one first")
		}
		if what != "check" && what != "auto" {
			switch {
			case vtxID.MatchString(id):
				a.setVtx(id)
			case id == "" && what == "listen":
				id = "-" // step 1 finds it
			case id == "":
				return errors.New("no VTX is known yet: do step 1 again")
			default:
				return errors.New("the VTX's ID has 8 digits (0 to 9, a to f)")
			}
		}
		return nil
	}
	switch what {
	case "listen":
		if err := ready(""); err != nil {
			return err
		}
		return a.start(what, true, a.step(what, "listen "+id, 7*time.Minute, func(v *Run) string { return picture(v, 0) }))
	case "check", "auto":
		if err := ready(""); err != nil {
			return err
		}
		f := a.step("check", "check", 6*time.Minute, func(v *Run) string {
			if len(v.Bad) > 0 || len(v.Good) < 10 {
				return "not every protection answered as it should"
			}
			return ""
		})
		if what == "auto" {
			f = a.auto(f)
		}
		return a.start(what, true, f)
	case "short", "two", "five", "ten":
		how := sends[what]
		if !transmits {
			return errors.New("this version does not transmit with the main radio: its protection against heat has to work on real goggles first")
		}
		if !a.passed("listen") {
			return errors.New("do step 1 first")
		}
		if err := ready(how.before); err != nil {
			return err
		}
		return a.start(what, true, a.step(what, fmt.Sprintf("send %s %d", id, how.secs), time.Duration(how.secs)*time.Second+4*time.Minute, func(v *Run) string { return picture(v, how.secs) }))
	case "stop":
		a.mu.Lock()
		defer a.mu.Unlock()
		if a.s.Running && a.cancel != nil {
			a.halt = true
			adb, serial, cancel, job := a.s.Adb, a.s.Conn.Serial, a.cancel, a.ctx
			a.s.Phase = "Stopping: the goggles give their normal radio back"
			go func() { // the goggles are told, end by themselves and still say how it went; only if that does not work is the connection cut
				if what := a.get().Kind; what != "fetch" && what != "remove" {
					for i := 0; i < 5; i++ {
						if _, e := a.cmd(10*time.Second, adb, "-s", serial, "shell", "[ ! -d "+remote+" ] || : >"+remote+"/stop"); e == nil {
							break
						}
						time.Sleep(time.Second)
					}
					select {
					case <-job.Done():
					case <-time.After(100 * time.Second):
					}
				}
				cancel()
			}()
		}
		return nil
	case "fetch":
		return a.start(what, false, a.fetchAdb)
	case "restarted":
		a.set(func(s *State) { s.RadioBad, s.Restart = false, false })
		return nil
	case "remove":
		return a.start(what, true, func() error {
			a.phase("Removing the test's files from the goggles")
			ok := false
			if err := a.stream(4*time.Minute, func(l string) { ok = ok || l == "all removed" }, "shell", removeCmd); err != nil {
				return err
			}
			if !ok {
				return errors.New("the goggles did not confirm it")
			}
			a.set(func(s *State) { s.Removed = true })
			return nil
		})
	case "logs":
		_ = os.MkdirAll(a.rec, 0o755)
		return openThing(a.rec)
	}
	return errors.New("?")
}

type view struct {
	State
	Open map[string]bool `json:"open"`
	Done map[string]bool `json:"done"`
}

func (a *App) handler(host string) http.Handler {
	m := http.NewServeMux()
	guard := func(h http.HandlerFunc) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			if r.Host != host || r.Header.Get("X-Token") != a.token {
				http.Error(w, "no", http.StatusForbidden)
				return
			}
			a.mu.Lock()
			a.seen = time.Now()
			a.mu.Unlock()
			h(w, r)
		}
	}
	m.HandleFunc("GET /{$}", func(w http.ResponseWriter, r *http.Request) {
		if r.Host != host {
			http.Error(w, "no", http.StatusForbidden)
			return
		}
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		w.Header().Set("Content-Security-Policy", "default-src 'self' 'unsafe-inline'; frame-ancestors 'none'")
		w.Header().Set("Cache-Control", "no-store")
		_, _ = w.Write(page)
	})
	m.HandleFunc("GET /api/state", guard(func(w http.ResponseWriter, r *http.Request) {
		d, open := map[string]bool{"listen": a.passed("listen"), "check": a.passed("check")}, map[string]bool{"listen": true, "check": true}
		for _, k := range []string{"short", "two", "five", "ten"} {
			d[k] = a.passed(k)
			open[k] = transmits && d["listen"] && d["check"] && d[sends[k].before]
		}
		_ = json.NewEncoder(w).Encode(view{a.get(), open, d})
	}))
	m.HandleFunc("POST /api/do", guard(func(w http.ResponseWriter, r *http.Request) {
		var q struct{ What, Arg string }
		if json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&q) != nil {
			http.Error(w, "bad request", 400)
			return
		}
		if err := a.do(q.What, q.Arg); err != nil {
			http.Error(w, err.Error(), 409)
		}
	}))
	return m
}

func main() {
	base, err := os.UserCacheDir()
	if err != nil {
		base = os.TempDir()
	}
	home, err := os.UserHomeDir()
	if err != nil {
		home = base
	}
	if u := os.Getenv("KOOKA_ADB_URL"); u != "" {
		adbURL = u
	}
	a := &App{dir: filepath.Join(base, "Kookaburra Sparrow"), rec: filepath.Join(home, "Kookaburra Sparrow logs"), seen: time.Now().Add(time.Minute)}
	b := make([]byte, 16)
	_, _ = rand.Read(b)
	a.token = hex.EncodeToString(b)
	a.s = State{Version: version, Conn: Conn{State: "none"}, Log: []string{}, Runs: map[string]*Run{}, Folder: a.rec, CanFetch: runtime.GOOS == "windows"}
	if err := a.unpack(); err != nil {
		a.s.FilesErr = err.Error()
	}
	for _, p := range []string{filepath.Join(a.dir, "vtx-id"), filepath.Join(base, "Kookaburra", "vtx-id")} { // the helper's own note of it, read only
		if b, err := os.ReadFile(p); err == nil && a.s.Vtx == "" && vtxID.MatchString(strings.ToLower(strings.TrimSpace(string(b)))) {
			a.s.Vtx = strings.ToLower(strings.TrimSpace(string(b)))
		}
	}
	if c, err := net.DialTimeout("tcp", "127.0.0.1:5037", 300*time.Millisecond); err == nil {
		c.Close()
	} else {
		a.ownAdb = true
	}
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		os.Exit(1)
	}
	url := fmt.Sprintf("http://%s/#%s", l.Addr(), a.token)
	go func() { _ = http.Serve(l, a.handler(l.Addr().String())) }()
	if os.Getenv("KOOKA_NO_WINDOW") != "" {
		_ = os.WriteFile(filepath.Join(a.dir, "url.txt"), []byte(url), 0o600)
	} else {
		openWindow(url)
	}
	a.findAdb()
	for {
		a.look()
		time.Sleep(3 * time.Second)
		a.mu.Lock()
		gone, busy := time.Since(a.seen) > 10*time.Minute, a.s.Running
		a.mu.Unlock()
		if gone && !busy {
			break
		}
	}
	if s := a.get(); a.ownAdb && s.Adb != "" {
		_, _ = a.cmd(10*time.Second, s.Adb, "kill-server")
	}
}
