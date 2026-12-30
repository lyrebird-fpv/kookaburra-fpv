// SPDX-License-Identifier: GPL-2.0-only
// Kookaburra Helper: guides through the speed test and the recording of kooka-core on G3 goggles. One file, its window is a local web page.
package main

import (
	"archive/zip"
	"bufio"
	"bytes"
	"context"
	"crypto/rand"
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
	"slices"
	"strconv"
	"strings"
	"sync"
	"time"
)

//go:embed ui.html
var page []byte

//go:embed files/kooka-core-goggles
var gogglesBin []byte

//go:embed files/capture.sh
var captureSh []byte

//go:embed files/usb.sh
var usbSh []byte

//go:embed files/wifi.sh
var wifiSh []byte

//go:embed files/show.sh
var showSh []byte

//go:embed files/kooka-rx
var rxBin []byte

//go:embed files/remove.sh
var removeSh []byte

// What goes into the goggles' own menu.
//
//go:embed files/menu-*
var menuFiles embed.FS

const version = "43"

const remote = "/data/local/tmp"

var adbURL = "https://dl.google.com/android/repository/platform-tools-latest-windows.zip"

var links = map[string]string{
	"tinkerglass": "https://dev.tinkerglass.org/app/",
	"safety":      "https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/safety.md",
	"adbterms":    "https://developer.android.com/tools/releases/platform-tools",
	"vlc":         "https://www.videolan.org/vlc/",
	"zadig":       "https://zadig.akeo.ie",
}

type Conn struct {
	State   string   `json:"state"` // none, unauthorized, offline, notgoggles, several, ok
	Serial  string   `json:"serial"`
	Build   string   `json:"build"`
	SELinux string   `json:"selinux"`
	OFDM    bool     `json:"ofdm"`
	OFDMRun bool     `json:"ofdmRunning"`
	Root    bool     `json:"root"`
	Busy    []string `json:"busy"`  // mods whose programs run and take much of the processor
	Left    bool     `json:"left"`  // files of ours are on the goggles
	Entry   bool     `json:"entry"` // KOOKABURRA is in the goggles' menu
	Walk    bool     `json:"walk"`  // and its picture runs now
	Others  []string `json:"others"`
	Err     string   `json:"err"`
}
type Job struct {
	Kind    string   `json:"kind"`
	Running bool     `json:"running"`
	Phase   string   `json:"phase"`
	Err     string   `json:"err"`
	Log     []string `json:"log"`
}
type Capture struct {
	MHz    int      `json:"mhz"`
	Result string   `json:"result"` // decoded, seen, none
	Lines  []string `json:"lines"`
	Video  string   `json:"video"`
	Rhythm bool     `json:"rhythm"` // something keeps the VTX's rhythm, though nothing can be read
}
type USB struct {
	Found []string `json:"found"`
}
type Shown struct {
	Pics int     `json:"pics"`
	Of   int     `json:"of"`
	Fps  float64 `json:"fps"`
	Ms   float64 `json:"ms"`
	Saw  string  `json:"saw"` // what the person saw
}
type WifiTest struct {
	Tried   int      `json:"tried"`   // packets of the first part, which tries the scrambler's places
	Found   int      `json:"found"`   // of those, with the signal
	Packets int      `json:"packets"` // heard of the second part, which has the rhythm of a real link
	Hits    int      `json:"hits"`    // of those, with the goggles' signal in them
	Late    int      `json:"late"`    // more than 20 us beside the rhythm
	Middle  float64  `json:"middle"`  // us beside the rhythm, typically
	Run     int      `json:"run"`     // the longest unbroken run
	Hung    bool     `json:"hung"`    // the chip wants a restart
	Lines   []string `json:"lines"`
}

// The VTX test: the goggles call a VTX in bind mode, and the PC looks for its answer in the recording.
type VtxTest struct {
	Calls   int      `json:"calls"`   // of our own, heard
	Right   int      `json:"right"`   // with the right content
	Order   int      `json:"order"`   // their numbers go on with the time
	Pairs   int      `json:"pairs"`   // out of so many
	Places  int      `json:"places"`  // between two calls, where an answer belongs
	Loud    int      `json:"loud"`    // something there
	Synced  int      `json:"synced"`  // a signal of a VTX's kind there
	Read    int      `json:"read"`    // answers read completely
	Vtx     string   `json:"vtx"`     // the ID it gave
	Goggles string   `json:"goggles"` // the goggles it named, ffffffff: any
	Hung    bool     `json:"hung"`
	Lines   []string `json:"lines"`
}

// The bind test: the VTX is told to belong to these goggles, and the recording says how far it went.
type BindTest struct {
	Calls    int      `json:"calls"`
	Right    int      `json:"right"`
	Order    int      `json:"order"`
	Pairs    int      `json:"pairs"`
	Steps    [4]int   `json:"steps"`  // calls heard of each step
	Found    int      `json:"found"`  // answers in the first step
	Silent   int      `json:"silent"` // places without a VTX in the third step: it restarts there
	Mine     [2]int   `json:"mine"`   // answers that name our goggles, in the third and the fourth step
	Linked   int      `json:"linked"` // of its signals in the last step
	Places   int      `json:"places"`
	Blocks   int      `json:"blocks"` // of video, read
	Pictures int      `json:"pictures"`
	Vtx      string   `json:"vtx"`
	Video    string   `json:"video"`
	Hung     bool     `json:"hung"`
	Lines    []string `json:"lines"`
}

// The live picture: the goggles call the VTX, receive, decode and show it, all by themselves.
type LiveTest struct {
	Secs     float64  `json:"secs"`
	Blocks   int      `json:"blocks"`
	Of       int      `json:"of"`
	Pictures int      `json:"pictures"`
	Late     int      `json:"late"`    // bursts there was no time for
	Dropped  int      `json:"dropped"` // pictures left out before the display
	Shown    int      `json:"shown"`
	Lag      float64  `json:"lag"`  // ms, from received to given to the display
	Time     string   `json:"time"` // a second each: . - + #
	Linked   bool     `json:"linked"`
	Saw      string   `json:"saw"`
	Hung     bool     `json:"hung"`
	Lines    []string `json:"lines"`
}
type Real struct {
	Mode string  `json:"mode"`
	X    float64 `json:"x"`
}
type State struct {
	Version  string             `json:"version"`
	Files    bool               `json:"files"`
	FilesErr string             `json:"filesErr"`
	Adb      string             `json:"adb"`
	AdbVer   string             `json:"adbVer"`
	Player   bool               `json:"player"`
	Paused   bool               `json:"paused"`
	Conn     Conn               `json:"conn"`
	Job      Job                `json:"job"`
	Bench    map[string]float64 `json:"bench"`
	Capture  *Capture           `json:"capture"`
	Idle     int                `json:"idle"`  // %, just before the speed test; -1: not known
	One      float64            `json:"one"`   // normal mode on one core
	Real     *Real              `json:"real"`  // the last recording, decoded on the goggles
	USB      *USB               `json:"usb"`   // what the goggles' own port could see
	Shown    *Shown             `json:"shown"` // a recording played in the goggles
	Vtx      *VtxTest           `json:"vtx"`   // does a VTX answer the goggles?
	Bind     *BindTest          `json:"bind"`  // does the VTX belong to these goggles now?
	Live     *LiveTest          `json:"live"`
	Now      string             `json:"now"`  // what the goggles say while the live picture runs
	Wifi     *WifiTest          `json:"wifi"` // how the goggles' own Wi-Fi chip scrambles its packets
	Recs     bool               `json:"recs"` // there is a recording to do it with
	Cleaned  bool               `json:"cleaned"`
	PCGone   bool               `json:"pcGone"`
	Logs     bool               `json:"logs"`
	RadioBad bool               `json:"radioBad"` // the goggles said that their normal radio is not back
	Wide     string             `json:"wide"`     // the picture on the whole panel: on or off, and why
	Vtxs     []string           `json:"vtxs"`     // all that belong to the goggles, the last one first
	VtxID    string             `json:"vtxId"`    // the one used last, kept in our folder on this PC
	Folder   string             `json:"folder"`
	CanFetch bool               `json:"canFetch"`
}

type App struct {
	mu       sync.Mutex
	s        State
	dir, rec string
	token    string
	seen     time.Time
	ownAdb   bool // no adb server was running before us
	poll     sync.Mutex
	wg       sync.WaitGroup
	removing sync.Mutex
	ctx      context.Context // ends when the running job is stopped
	cancel   context.CancelFunc
	hist     []string // the log of every job
	facts    string   // what the goggles said last
}

func isFile(p string) bool { i, e := os.Stat(p); return e == nil && i.Mode().IsRegular() }

func (a *App) set(f func(*State)) { a.mu.Lock(); f(&a.s); a.mu.Unlock() }
func (a *App) get() State {
	a.mu.Lock()
	defer a.mu.Unlock()
	s := a.s
	s.Job.Log = append([]string{}, s.Job.Log...)
	b := map[string]float64{}
	for k, v := range s.Bench {
		b[k] = v
	}
	s.Bench = b
	return s
}

// The parts carried inside: written again whenever one is missing or not the same.
func (a *App) unpack() error {
	if err := os.MkdirAll(a.dir, 0o755); err != nil {
		return err
	}
	all := map[string][]byte{decoderName: decoderBin, "kooka-core-goggles": gogglesBin, "kooka-rx": rxBin, "capture.sh": captureSh, "remove.sh": removeSh, "show.sh": showSh, "usb.sh": usbSh, "wifi.sh": wifiSh}
	l, err := menuFiles.ReadDir("files")
	if err != nil {
		return err
	}
	for _, e := range l {
		if all[e.Name()], err = menuFiles.ReadFile("files/" + e.Name()); err != nil {
			return err
		}
	}
	for n, b := range all {
		p := filepath.Join(a.dir, n)
		if have, err := os.ReadFile(p); err == nil && bytes.Equal(have, b) {
			continue
		}
		if err := os.WriteFile(p, b, 0o755); err != nil {
			return err
		}
	}
	return nil
}

func (a *App) findAdb() {
	var p string
	for _, c := range append([]string{filepath.Join(a.dir, "platform-tools", adbName)}, adbPlaces()...) {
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
	ver := ""
	if p != "" {
		out, err := a.cmd(20*time.Second, p, "version")
		if err != nil {
			p = ""
		} else if m := regexp.MustCompile(`(?m)^Version (\S+)`).FindStringSubmatch(out); m != nil {
			ver = m[1]
		}
	}
	a.set(func(s *State) { s.Adb, s.AdbVer = p, ver })
}

func (a *App) findPlayer() string {
	for _, p := range players() {
		if isFile(p) {
			return p
		}
	}
	for _, n := range []string{"vlc", "ffplay"} {
		if p, err := exec.LookPath(n); err == nil {
			return p
		}
	}
	return ""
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

// Which of the connected Android things are the goggles? Radios, phones and headsets are left alone.
const probe = `echo "b=$(getprop ro.dji.build.version)"; echo "t=$(ls -d /vendor/tinkerglass /data/tinkerglass 2>/dev/null | head -n 1)"; echo "e=$(getenforce 2>/dev/null)"; [ -x /vendor/tinkerglass/current/mods/open_ofdm/bin/open_ofdm_view ] && echo o=1; [ -n "$(pidof open_ofdm_view)" ] && echo r=1; [ -e /vendor/tinkerglass/current/mods/kookaburra/kookaburra.so ] && echo w=1; [ -f /data/local/tmp/kooka-wifi.pid ] && [ -d "/proc/$(cat /data/local/tmp/kooka-wifi.pid)" ] && echo n=1; echo "u=$(id -u)"; ls -l /proc/[0-9]*/exe 2>/dev/null | grep -oE "mods/[a-z_]+/bin/[a-z_]+" | sort -u | sed "s/^/m=/"; for f in /data/local/tmp/kooka*; do [ -e "$f" ] && echo l=1 && break; done; true`

// Mods that work the processor hard while their programs run.
var heavy = map[string]string{"analog": "Analog", "open_ofdm": "OpenOFDM", "pcdisplay": "PC Display", "screencast": "Screen Cast"}

func (a *App) look() {
	a.poll.Lock()
	defer a.poll.Unlock()
	s := a.get()
	if s.Adb == "" || s.Paused || s.Job.Running {
		return
	}
	out, err := a.cmd(25*time.Second, s.Adb, "devices")
	c := Conn{State: "none", Others: []string{}, Busy: []string{}}
	if err != nil {
		c.Err = err.Error()
	}
	var found []Conn
	for _, l := range strings.Split(out, "\n") {
		f := strings.Split(strings.TrimSpace(l), "\t")
		if len(f) != 2 {
			continue
		}
		if f[1] != "device" {
			if c.State == "none" {
				c.State = "offline"
				if f[1] == "unauthorized" {
					c.State = "unauthorized"
				}
				c.Serial = f[0]
			}
			continue
		}
		r, err := a.cmd(12*time.Second, s.Adb, "-s", f[0], "shell", probe)
		d := Conn{State: "ok", Serial: f[0], Busy: []string{}}
		tg := false
		for _, k := range strings.Split(r, "\n") {
			k, v, _ := strings.Cut(strings.TrimSpace(k), "=")
			switch k {
			case "b":
				d.Build = v
			case "t":
				tg = v != ""
			case "e":
				d.SELinux = v
			case "o":
				d.OFDM = true
			case "r":
				d.OFDMRun = true
			case "w":
				d.Entry = true
			case "n":
				d.Walk = true
			case "u":
				d.Root = v == "0"
			case "m":
				if p := strings.Split(v, "/"); len(p) == 4 && heavy[p[1]] != "" && !slices.Contains(d.Busy, heavy[p[1]]) {
					d.Busy = append(d.Busy, heavy[p[1]])
				}
			case "l":
				d.Left = true
			}
		}
		if err == nil && (d.Build != "" || tg) {
			found = append(found, d)
		} else {
			c.Others = append(c.Others, f[0])
		}
	}
	switch {
	case len(found) == 1:
		o := c.Others
		c = found[0]
		c.Others = o
	case len(found) > 1:
		c.State = "several"
	case c.State == "none" && len(c.Others) > 0:
		c.State = "notgoggles"
	}
	a.set(func(s *State) {
		if !s.Paused && !s.Job.Running {
			s.Conn = c
		}
	})
}

func (a *App) log(l string) {
	a.set(func(s *State) {
		s.Job.Log = append(s.Job.Log, l)
		if n := len(s.Job.Log); n > 400 {
			s.Job.Log = s.Job.Log[n-400:]
		}
	})
}
func (a *App) phase(p string) { a.set(func(s *State) { s.Job.Phase = p }); a.log("- " + p) }

// One job at a time.
func (a *App) start(kind string, needGoggles bool, f func(State) error) error {
	a.mu.Lock()
	defer a.mu.Unlock()
	if a.s.Job.Running {
		return errors.New("something is still running")
	}
	if needGoggles && a.s.Conn.State != "ok" {
		return errors.New("the goggles are not connected")
	}
	a.s.Job = Job{Kind: kind, Running: true, Log: []string{}}
	if kind != "fetch" && kind != "removepc" && kind != "remove" {
		a.s.Conn.Left = true // until a look says otherwise
	}
	a.ctx, a.cancel = context.WithCancel(context.Background())
	jobCtx := a.ctx
	s := a.s
	a.wg.Add(1)
	go func() {
		defer a.wg.Done()
		a.poll.Lock() // a look at the goggles that is under way ends first
		err := f(s)
		stopped := jobCtx.Err() != nil
		if stopped {
			err = errors.New("stopped by you")
		}
		end := "done"
		if err != nil {
			end = err.Error()
		}
		a.remember(kind, end)
		if kind != "fetch" && kind != "removepc" {
			if err != nil {
				a.set(func(s *State) { s.Job.Err = err.Error() })
			}
			if e := a.saveLogs(!stopped); e == nil { // a stopped job must not hold up the removal
				a.set(func(s *State) { s.Logs = true })
			} else {
				a.log("the logs could not be saved: " + e.Error())
			}
		}
		a.poll.Unlock()
		a.set(func(s *State) {
			s.Job.Running = false
			if err != nil {
				s.Job.Err = err.Error()
			}
		})
		if err != nil {
			a.log("stopped: " + err.Error())
		}
		a.look()
	}()
	return nil
}

// Runs a program and passes its lines on.
func (a *App) stream(limit time.Duration, line func(string), name string, arg ...string) (int, error) {
	a.mu.Lock()
	parent := a.ctx
	a.mu.Unlock()
	ctx, stop := context.WithTimeout(parent, limit)
	defer stop()
	c := exec.CommandContext(ctx, name, arg...)
	hide(c)
	c.WaitDelay = 2 * time.Second
	r, w := io.Pipe()
	c.Stdout, c.Stderr = w, w
	if err := c.Start(); err != nil {
		return -1, err
	}
	done := make(chan struct{})
	go func() {
		sc := bufio.NewScanner(r)
		sc.Buffer(nil, 1<<20)
		for sc.Scan() {
			if t := strings.TrimSpace(sc.Text()); t != "" {
				a.log(t)
				line(t)
			}
		}
		_, _ = io.Copy(io.Discard, r)
		close(done)
	}()
	err := c.Wait()
	w.Close()
	<-done
	if parent.Err() != nil {
		return -1, errors.New("stopped by you")
	}
	if ctx.Err() != nil {
		return -1, errors.New("took too long")
	}
	var ex *exec.ExitError
	if errors.As(err, &ex) {
		return ex.ExitCode(), nil
	}
	if err != nil {
		return -1, err
	}
	return 0, nil
}
func none(string) {}

func (a *App) adb(s State, limit time.Duration, line func(string), arg ...string) error {
	last := ""
	n, err := a.stream(limit, func(l string) {
		last = l
		if strings.HasPrefix(l, "radio: ") {
			a.set(func(s *State) { s.RadioBad = strings.Contains(l, "NOT") })
		}
		line(l)
	}, s.Adb, append([]string{"-s", s.Conn.Serial}, arg...)...)
	if err != nil {
		return err
	}
	if n != 0 {
		if last == "" {
			last = "adb " + arg[0] + " failed"
		}
		return errors.New(last)
	}
	return nil
}

// The newest recordings first.
func (a *App) recordings() []string {
	all, _ := filepath.Glob(filepath.Join(a.rec, "kookaburra-*.iqp"))
	at := func(p string) time.Time {
		if i, err := os.Stat(p); err == nil {
			return i.ModTime()
		}
		return time.Time{}
	}
	slices.SortFunc(all, func(x, y string) int { return at(y).Compare(at(x)) })
	return all
}

var sampleRe = regexp.MustCompile(`^SAMPLE (-?[\d.]+) kHz`)

// How fast the goggles read a piece of a real recording. It needs neither the VTX nor OpenOFDM.
func (a *App) real(s State, recs []string) error {
	a.set(func(s *State) { s.Real = nil; s.Cleaned = false })
	sig, off := filepath.Join(a.dir, "speed.iqp"), ""
	defer os.Remove(sig)
	a.phase("Taking a short piece out of your recording")
	for i, r := range recs {
		if i == 4 {
			break
		}
		if _, err := a.stream(4*time.Minute, func(l string) {
			if m := sampleRe.FindStringSubmatch(l); m != nil {
				off = m[1]
			}
		}, filepath.Join(a.dir, decoderName), "sample", r, sig); err != nil {
			return err
		}
		if off != "" {
			break
		}
	}
	if off == "" {
		return errors.New("none of your recordings has WS video in it that can be read")
	}
	a.phase("Copying it to the goggles")
	for _, f := range [][2]string{{"kooka-core-goggles", "kooka-core"}, {"speed.iqp", "kooka-speed.iqp"}} {
		if err := a.push(s, f[0], f[1]); err != nil {
			return err
		}
	}
	a.phase("Decoding it on the goggles, against the clock")
	if err := a.adb(s, 4*time.Minute, func(l string) {
		if m := speedRe.FindStringSubmatch(l); m != nil {
			v, _ := strconv.ParseFloat(m[2], 64)
			a.set(func(s *State) { s.Real = &Real{m[1], v} })
		}
	}, "shell", fmt.Sprintf("chmod 755 %[1]s/kooka-core && nice -n 10 %[1]s/kooka-core speed %[1]s/kooka-speed.iqp -O %[2]s -r 4 -j 4; rm -f %[1]s/kooka-speed.iqp", remote, off)); err != nil {
		return err
	}
	if a.get().Real == nil {
		return errors.New("the goggles could not read the recording")
	}
	return nil
}

// Can the goggles use a USB device on their own port? They watch the port alone while the cable to the PC is out.
func (a *App) usb(s State) error {
	a.set(func(s *State) { s.USB = nil; s.Cleaned = false })
	if err := a.push(s, "usb.sh", "kooka-usb.sh"); err != nil {
		return err
	}
	if err := a.adb(s, 30*time.Second, none, "shell", fmt.Sprintf("rm -f %[1]s/kooka-stop %[1]s/kooka-usb.log; $(command -v setsid) sh %[1]s/kooka-usb.sh 240 >/dev/null 2>&1 </dev/null & sleep 2; cat %[1]s/kooka-usb.log", remote)); err != nil {
		return err
	}
	there := func() bool {
		o, e := a.cmd(5*time.Second, s.Adb, "-s", s.Conn.Serial, "get-state")
		return e == nil && strings.TrimSpace(o) == "device"
	}
	a.phase("Now unplug the cable from the goggles")
	end := time.Now().Add(230 * time.Second)
	for there() {
		if a.ctx.Err() != nil || time.Now().After(end) {
			return errors.New("the cable was not unplugged")
		}
		time.Sleep(retry / 2)
	}
	a.phase("Plug the USB stick into the goggles with the OTG adapter. Wait 15 seconds, take it out, then plug the PC back in")
	for !there() {
		if a.ctx.Err() != nil {
			return a.ctx.Err()
		}
		if time.Now().After(end.Add(3 * time.Minute)) {
			return errors.New("the goggles did not come back. Plug them into the PC again; if that does not help, restart them")
		}
		time.Sleep(retry / 2)
	}
	a.phase("Reading what the goggles saw")
	u := USB{Found: []string{}}
	if err := a.again(s, func() error {
		u.Found = []string{}
		return a.adb(s, 20*time.Second, func(l string) {
			if m, ok := strings.CutPrefix(l, "FOUND "); ok && !slices.Contains(u.Found, m) {
				u.Found = append(u.Found, m)
			}
		}, "shell", fmt.Sprintf("touch %[1]s/kooka-stop; sleep 2; cat %[1]s/kooka-usb.log; rm -f %[1]s/kooka-stop", remote))
	}); err != nil {
		return err
	}
	a.set(func(s *State) { s.USB = &u })
	return nil
}

var shownRe = regexp.MustCompile(`^SHOWN (\d+) of (\d+) pictures, ([\d.]+) a second.* from received to shown ([\d.]+) ms`)

// Plays the newest recording in the goggles, on tinkerglass's own PC Display. It needs neither the VTX nor OpenOFDM.
func (a *App) show(s State, recs []string) error {
	a.set(func(s *State) { s.Shown = nil; s.Cleaned = false })
	vid := filepath.Join(a.dir, "show.hevc")
	defer os.Remove(vid)
	a.phase("Turning your recording into video")
	ok := false
	for i, r := range recs {
		if i == 4 || ok {
			break
		}
		if _, err := a.stream(6*time.Minute, func(l string) { ok = ok || l == "RESULT: WS video decoded" }, filepath.Join(a.dir, decoderName), "decode", r, "-o", vid); err != nil && a.ctx.Err() != nil {
			return err
		}
	}
	if !ok {
		return errors.New("none of your recordings has WS video in it that can be read")
	}
	a.phase("Copying it to the goggles")
	for _, f := range [][2]string{{"kooka-core-goggles", "kooka-core"}, {"show.sh", "kooka-show.sh"}, {"show.hevc", "kooka-show.hevc"}} {
		if err := a.push(s, f[0], f[1]); err != nil {
			return err
		}
	}
	a.phase("Look into the goggles now: your video plays for about 25 seconds")
	why := ""
	err := a.adb(s, 2*time.Minute, func(l string) {
		if m := shownRe.FindStringSubmatch(l); m != nil {
			v := Shown{}
			v.Pics, _ = strconv.Atoi(m[1])
			v.Of, _ = strconv.Atoi(m[2])
			v.Fps, _ = strconv.ParseFloat(m[3], 64)
			v.Ms, _ = strconv.ParseFloat(m[4], 64)
			a.set(func(s *State) { s.Shown = &v })
		}
		if m, ok := strings.CutPrefix(l, "failed: "); ok {
			why = m
		}
	}, "shell", fmt.Sprintf("rm -f %[1]s/kooka-stop; chmod 755 %[1]s/kooka-core && sh %[1]s/kooka-show.sh 4", remote))
	switch {
	case why != "":
		return errors.New(why)
	case a.get().Shown != nil: // also when only some pictures came through: the numbers say so
		return nil
	case err != nil:
		return err
	}
	return errors.New("the goggles' display did not take the video")
}
func (a *App) push(s State, from, to string) error {
	return a.again(s, func() error {
		return a.adb(s, 2*time.Minute, none, "push", filepath.Join(a.dir, from), remote+"/"+to)
	})
}

// A browser with a tinkerglass page open takes the goggles away for a moment, again and again. So: a few tries, each when they are back.
func (a *App) again(s State, f func() error) error {
	var err error
	for i := 0; i < 5; i++ {
		if err = f(); err == nil || a.ctx.Err() != nil {
			return err
		}
		a.log("the connection was lost (" + err.Error() + "); trying again. Is a tinkerglass page still open? Close it")
		for j := 0; j < 10 && a.ctx.Err() == nil; j++ {
			time.Sleep(retry)
			if o, e := a.cmd(8*time.Second, s.Adb, "-s", s.Conn.Serial, "get-state"); e == nil && strings.TrimSpace(o) == "device" {
				break
			}
		}
	}
	return fmt.Errorf("the goggles kept dropping the connection. Close every tinkerglass page, or the whole browser, and try again (%w)", err)
}

var retry = 2 * time.Second

var speedRe = regexp.MustCompile(`^(QPSK|16QAM|64QAM): .* ([\d.]+) x real time`)

// The test signals are made here, one short one at a time: the goggles have only about 90 MB of memory free.
func (a *App) bench(s State) error {
	a.set(func(s *State) { s.Bench = nil; s.Cleaned, s.Idle, s.One = false, -1, 0 })
	a.phase("Checking that the goggles have enough free memory")
	free := 0
	if err := a.adb(s, 30*time.Second, func(l string) {
		if f := strings.Fields(l); len(f) >= 2 && f[0] == "MemAvailable:" {
			free, _ = strconv.Atoi(f[1])
		}
	}, "shell", "grep MemAvailable /proc/meminfo"); err != nil {
		return err
	}
	if free < 75000 {
		return fmt.Errorf("the goggles have only %d MB of memory free and the test wants 75 MB. Restart them, open no mod, and try again", free/1000)
	}
	a.phase("Copying the test to the goggles")
	for _, f := range [][2]string{{"kooka-core-goggles", "kooka-core"}} {
		if err := a.adb(s, 2*time.Minute, none, "push", filepath.Join(a.dir, f[0]), remote+"/"+f[1]); err != nil {
			return err
		}
	}
	a.phase("Looking how busy the goggles are without the test")
	if err := a.adb(s, 30*time.Second, func(l string) {
		if f := strings.Fields(l); len(f) >= 2 && f[0] == "idle" {
			if n, err := strconv.Atoi(f[1]); err == nil {
				a.set(func(s *State) { s.Idle = n })
			}
		}
	}, "shell", fmt.Sprintf("chmod 755 %[1]s/kooka-core && sleep 1 && %[1]s/kooka-core idle; true", remote)); err != nil {
		return err
	}
	got, sig := map[string]float64{}, filepath.Join(a.dir, "speed.iqp")
	defer os.Remove(sig)
	for i, m := range [][3]string{{"2", "15", "QPSK"}, {"4", "22", "16QAM"}, {"6", "30", "64QAM"}} {
		a.phase(fmt.Sprintf("Speed test %d of 3 (%s)", i+1, m[2]))
		if n, err := a.stream(2*time.Minute, none, filepath.Join(a.dir, decoderName), "make", sig, "-m", m[0], "-s", m[1], "-n", "8"); err != nil {
			return err
		} else if n != 0 {
			return errors.New("the test signal could not be made")
		}
		if err := a.adb(s, time.Minute, none, "push", sig, remote+"/kooka-speed.iqp"); err != nil {
			return err
		}
		if err := a.adb(s, 4*time.Minute, func(l string) {
			if m := speedRe.FindStringSubmatch(l); m != nil {
				got[m[1]], _ = strconv.ParseFloat(m[2], 64)
				c := map[string]float64{}
				for k, v := range got {
					c[k] = v
				}
				a.set(func(s *State) { s.Bench = c })
			}
		}, "shell", fmt.Sprintf("chmod 755 %[1]s/kooka-core && nice -n 10 %[1]s/kooka-core speed %[1]s/kooka-speed.iqp -r 10 -j 4", remote)); err != nil {
			return err
		}
		if i == 0 { // once more on one core: what a core does without the others in its way
			if err := a.adb(s, 4*time.Minute, func(l string) {
				if m := speedRe.FindStringSubmatch(l); m != nil {
					v, _ := strconv.ParseFloat(m[2], 64)
					a.set(func(s *State) { s.One = v })
				}
			}, "shell", fmt.Sprintf("nice -n 10 %[1]s/kooka-core speed %[1]s/kooka-speed.iqp -r 5 -j 1", remote)); err != nil {
				return err
			}
		}
	}
	if len(got) != 3 {
		return errors.New("the test did not give all its figures")
	}
	return nil
}

func (a *App) capture(mhz int) func(State) error {
	return func(s State) error {
		a.set(func(s *State) { s.Capture = nil; s.Cleaned = false })
		if err := os.MkdirAll(a.rec, 0o755); err != nil {
			return err
		}
		a.phase("Copying the recorder to the goggles")
		for _, f := range [][2]string{{"capture.sh", "kooka-capture.sh"}, {"kooka-core-goggles", "kooka-core"}} {
			if err := a.push(s, f[0], f[1]); err != nil {
				return err
			}
		}
		if err := a.again(s, func() error {
			return a.adb(s, 30*time.Second, none, "shell", fmt.Sprintf("chmod 755 %[1]s/kooka-core; rm -f %[1]s/kooka-stop %[1]s/kooka-result", remote))
		}); err != nil {
			return err
		}
		a.phase(fmt.Sprintf("Recording at %d MHz (can take a minute; the goggles show OpenOFDM meanwhile)", mhz))
		if err := a.adb(s, 5*time.Minute, none, "shell", fmt.Sprintf("sh %s/kooka-capture.sh %d", remote, mhz)); err != nil {
			if a.ctx.Err() != nil {
				return err
			}
			if e := a.ending(s, err, "kooka-result", "kooka-capture.pid"); e != nil {
				return e
			}
		}
		base := filepath.Join(a.rec, fmt.Sprintf("kookaburra-%d-%s", mhz, time.Now().Format("20060102-150405")))
		a.phase("Copying the recording to this PC")
		if err := a.again(s, func() error {
			return a.adb(s, 5*time.Minute, none, "pull", remote+"/kooka.iqp", base+".iqp")
		}); err != nil {
			os.Remove(base + ".iqp") // half a file
			return err
		}
		_ = a.adb(s, time.Minute, none, "shell", "rm -f "+remote+"/kooka.iqp")
		a.phase("Looking for WS video in it")
		c := Capture{MHz: mhz}
		_, err := a.stream(10*time.Minute, func(l string) {
			c.Lines = append(c.Lines, l)
			c.Rhythm = c.Rhythm || strings.HasPrefix(l, "rhythm          yes")
			switch {
			case strings.HasPrefix(l, "RESULT: WS video"):
				c.Result = "decoded"
			case strings.HasPrefix(l, "RESULT: WS signal"):
				c.Result = "seen"
			case strings.HasPrefix(l, "RESULT: no"):
				c.Result = "none"
			}
		}, filepath.Join(a.dir, decoderName), "decode", base+".iqp", "-o", base+".hevc")
		if err != nil {
			return err
		}
		if c.Result == "" {
			return errors.New("the decoder could not read the recording: " + strings.Join(c.Lines, "; "))
		}
		if isFile(base + ".hevc") {
			c.Video = base + ".hevc"
		}
		a.set(func(s *State) { s.Capture = &c; s.Recs = true })
		if c.Result == "decoded" {
			if err := a.real(s, []string{base + ".iqp"}); err != nil {
				if a.ctx.Err() != nil {
					return err
				}
				a.log("the speed test with this recording did not work: " + err.Error()) // the recording itself did
			}
		}
		return nil
	}
}

var signalRe = regexp.MustCompile(`^RESULT: beat tried (\d+) found (\d+) heard (\d+) right (\d+) late (\d+) middle ([\d.]+) run (\d+)`)

var answerRe = regexp.MustCompile(`^RESULT: answer calls (\d+) right (\d+) order (\d+) of (\d+) windows (\d+) loud (\d+) synced (\d+) read (\d+) vtx ([0-9a-f]{8}) goggles ([0-9a-f]{8})`)

var boundRe = regexp.MustCompile(`^RESULT: bound calls (\d+) right (\d+) order (\d+) of (\d+) steps (\d+) (\d+) (\d+) (\d+) found (\d+) silent (\d+) mine (\d+) (\d+) linked (\d+) of (\d+) blocks (\d+) of \d+ pictures (\d+) lost \d+`)

var vtxID = regexp.MustCompile(`^[0-9a-f]{8}$`)

// The steps that transmit. This one: the goggles' Wi-Fi chip sends the signal of GX goggles, their main radio records it, and the PC compares it with what a VTX expects.
func (a *App) wifi(s State) error { return a.air(s, "signal", "") }

// And this one: the chip calls a VTX in bind mode for up to 30 seconds. Nothing in the VTX changes: it takes new goggles only in a later step, which this test does not send.
func (a *App) vtx(s State) error { return a.air(s, "vtx", "") }

// The whole binding of the VTX with this ID, about 50 seconds of calls. After it the VTX answers these goggles only.
func (a *App) bind(id string) func(State) error {
	return func(s State) error { return a.air(s, "bind", id) }
}

func (a *App) air(s State, kind, id string) error {
	job, compare := "", []string{"wifi-beat"}
	doing := "The goggles send the signal and listen to themselves (can take a minute)"
	switch kind {
	case "vtx":
		job, compare = " call", []string{"wifi-answer"}
		doing = "The goggles call the VTX and listen (can take a minute)"
		a.set(func(s *State) { s.Vtx = nil; s.Cleaned = false })
	case "bind":
		job, compare = " bind "+id, []string{"wifi-bound"}
		doing = "The goggles bind the VTX and record it (about 2 minutes)"
		a.set(func(s *State) { s.Bind = nil; s.Cleaned = false })
	default:
		a.set(func(s *State) { s.Wifi = nil; s.Cleaned = false })
	}
	if err := os.MkdirAll(a.rec, 0o755); err != nil {
		return err
	}
	a.phase("Copying the test to the goggles")
	for _, f := range [][2]string{{"capture.sh", "kooka-capture.sh"}, {"wifi.sh", "kooka-wifi.sh"}, {"kooka-core-goggles", "kooka-core"}} {
		if err := a.push(s, f[0], f[1]); err != nil {
			return err
		}
	}
	if err := a.again(s, func() error {
		return a.adb(s, 30*time.Second, none, "shell", fmt.Sprintf("chmod 755 %[1]s/kooka-core; rm -f %[1]s/kooka-stop %[1]s/kooka-wifi-result", remote))
	}); err != nil {
		return err
	}
	a.phase(doing)
	w, v, d := WifiTest{}, VtxTest{}, BindTest{Vtx: id}
	if err := a.adb(s, 5*time.Minute, func(l string) { w.Hung = w.Hung || l == "restart needed" }, "shell", fmt.Sprintf("sh %s/kooka-wifi.sh%s", remote, job)); err != nil {
		if a.ctx.Err() != nil {
			return err
		}
		if e := a.ending(s, err, "kooka-wifi-result", "kooka-wifi.pid"); e != nil {
			if file := filepath.Join(a.rec, "failed-"+time.Now().Format("20060102-150405")+".iqp"); a.adb(s, 2*time.Minute, none, "pull", remote+"/kooka.iqp", file) != nil { // what was on the air helps to find the fault
				os.Remove(file)
			}
			if w.Hung { // the driver keeps what the chip said when it stopped
				for _, f := range [][2]string{{"unisoc_cp2log_0.txt", "-chip-log.txt"}, {"unisoc_cp2mem_0.mem", "-chip-memory.bin"}} {
					if file := filepath.Join(a.rec, "failed-"+time.Now().Format("20060102-150405")+f[1]); a.adb(s, time.Minute, none, "pull", "/data/misc/wifi/"+f[0], file) != nil {
						os.Remove(file)
					}
				}
				return fmt.Errorf("%w. Restart the goggles before you try again", e)
			}
			return e
		}
	}
	file := filepath.Join(a.rec, kind+"-"+time.Now().Format("20060102-150405")+".iqp")
	a.phase("Copying the recording to this PC")
	if err := a.again(s, func() error {
		return a.adb(s, 5*time.Minute, none, "pull", remote+"/kooka.iqp", file)
	}); err != nil {
		os.Remove(file)
		return err
	}
	_ = a.adb(s, time.Minute, none, "shell", "rm -f "+remote+"/kooka.iqp")
	compare = append(compare, file)
	switch kind {
	case "vtx":
		a.phase("Looking for the VTX's answer")
	case "bind":
		a.phase("Looking for the VTX and its video (can take a few minutes)")
		d.Video = strings.TrimSuffix(file, ".iqp") + ".hevc"
		compare = append(compare, id, "-o", d.Video)
	default:
		a.phase("Comparing it with what a VTX expects")
	}
	ok := false
	if _, err := a.stream(12*time.Minute, func(t string) {
		w.Lines = append(w.Lines, t)
		if m := answerRe.FindStringSubmatch(t); m != nil && kind == "vtx" {
			ok = true
			for i, p := range []*int{&v.Calls, &v.Right, &v.Order, &v.Pairs, &v.Places, &v.Loud, &v.Synced, &v.Read} {
				*p, _ = strconv.Atoi(m[i+1])
			}
			v.Vtx, v.Goggles = m[9], m[10]
		}
		if m := boundRe.FindStringSubmatch(t); m != nil && kind == "bind" {
			ok = true
			for i, p := range []*int{&d.Calls, &d.Right, &d.Order, &d.Pairs, &d.Steps[0], &d.Steps[1], &d.Steps[2], &d.Steps[3], &d.Found, &d.Silent, &d.Mine[0], &d.Mine[1], &d.Linked, &d.Places, &d.Blocks, &d.Pictures} {
				*p, _ = strconv.Atoi(m[i+1])
			}
		}
		if m := signalRe.FindStringSubmatch(t); m != nil && kind == "signal" {
			ok = true
			for i, p := range []*int{&w.Tried, &w.Found, &w.Packets, &w.Hits, &w.Late} {
				*p, _ = strconv.Atoi(m[i+1])
			}
			w.Middle, _ = strconv.ParseFloat(m[6], 64)
			w.Run, _ = strconv.Atoi(m[7])
		}
	}, filepath.Join(a.dir, decoderName), compare...); err != nil {
		return err
	}
	if !ok {
		return errors.New("the recording could not be read: " + strings.Join(w.Lines, "; "))
	}
	switch kind {
	case "vtx":
		v.Hung, v.Lines = w.Hung, w.Lines
		a.set(func(s *State) { s.Vtx = &v })
	case "bind":
		if !isFile(d.Video) {
			d.Video = ""
		}
		d.Hung, d.Lines = w.Hung, w.Lines
		a.set(func(s *State) { s.Bind = &d })
	default:
		a.set(func(s *State) { s.Wifi = &w })
	}
	return nil
}

var liveRe = regexp.MustCompile(`^RESULT: live ([\d.]+) s bursts \d+ blocks (\d+) of (\d+) pictures (\d+) keys \d+ late (\d+) dropped (\d+) lost \d+ shown (\d+) lag ([\d.]+)`)

// What the goggles are at, in words for whoever wears them.
var liveSays = map[string]string{
	"press the bind button":           "Press the VTX's bind button now, once and briefly",
	"found, taking it over":           "Found it. The VTX is taking the G3",
	"waiting for it to restart":       "The VTX is restarting",
	"it did not come back, once more": "It didn't come back. Press its bind button once more",
	"looking for the VTX":             "Looking for your VTX",
	"connected":                       "Connected. Look into the goggles",
	"lost":                            "The VTX is gone. Calling it again in a moment",
}

func (a *App) watch(id string, bind bool) func(State) error {
	return func(s State) error {
		a.set(func(s *State) { s.Live, s.Now, s.Cleaned = nil, "", false })
		defer a.set(func(s *State) { s.Now = "" })
		if err := os.MkdirAll(a.rec, 0o755); err != nil {
			return err
		}
		a.phase("Copying the live receiver to the goggles")
		for _, f := range [][2]string{{"capture.sh", "kooka-capture.sh"}, {"wifi.sh", "kooka-wifi.sh"}, {"kooka-core-goggles", "kooka-core"}, {"menu-notes.bin", "notes.bin"}, {"kooka-rx", "kooka-rx"}} {
			if err := a.push(s, f[0], f[1]); err != nil {
				return err
			}
		}
		if err := a.again(s, func() error {
			return a.adb(s, 30*time.Second, none, "shell", fmt.Sprintf("chmod 755 %[1]s/kooka-core %[1]s/kooka-rx; rm -f %[1]s/kooka-stop %[1]s/kooka-wifi-result", remote))
		}); err != nil {
			return err
		}
		job := "watch"
		if bind {
			job = "watch-bind"
		}
		v := LiveTest{}
		ok := false
		a.phase("Starting the goggles' radio (about 15 seconds). Don't press the bind button yet")
		if !bind {
			a.phase("Starting the goggles' radio (about 15 seconds)")
		}
		take := func(l string) {
			v.Hung = v.Hung || l == "restart needed"
			if w, yes := strings.CutPrefix(l, "state: "); yes {
				v.Linked = v.Linked || w == "connected"
				if t := liveSays[w]; t != "" {
					a.phase(t)
				}
			}
			if strings.HasPrefix(l, "live ") {
				a.set(func(s *State) { s.Now = l })
				return
			}
			v.Lines = append(v.Lines, l)
			if m, yes := strings.CutPrefix(l, "time            ["); yes {
				v.Time = strings.TrimSuffix(m, "]")
			}
			if m := liveRe.FindStringSubmatch(l); m != nil {
				ok = true
				v.Secs, _ = strconv.ParseFloat(m[1], 64)
				for i, p := range []*int{&v.Blocks, &v.Of, &v.Pictures, &v.Late, &v.Dropped, &v.Shown} {
					*p, _ = strconv.Atoi(m[i+2])
				}
				v.Lag, _ = strconv.ParseFloat(m[8], 64)
			}
		}
		if err := a.adb(s, 9*time.Minute, take, "shell", fmt.Sprintf("sh %s/kooka-wifi.sh %s %s", remote, job, id)); err != nil {
			if a.ctx.Err() != nil {
				return err
			}
			e := a.ending(s, err, "kooka-wifi-result", "kooka-wifi.pid")
			if ok {
				a.set(func(s *State) { s.Live = &v })
			}
			if e != nil {
				if v.Hung {
					return fmt.Errorf("%w. Restart the goggles before you try again", e)
				}
				return e
			}
			if !ok { // the cable was out while they went on: what they wrote down
				_ = a.adb(s, 30*time.Second, take, "shell", "cat "+remote+"/kooka-wifi.log")
			}
		}
		if !ok {
			return errors.New("the goggles did not say how it went")
		}
		a.set(func(s *State) { s.Live = &v })
		return nil
	}
}

// Puts KOOKABURRA into the goggles' Select Aircraft menu, in memory only (add.sh). Sends nothing: that begins when somebody chooses it there.
// The VTXs that belong to the goggles are kept on this PC too: removing takes them off the goggles.
func (a *App) entry(show string) func(State) error {
	return func(s State) error {
		a.learnID(s)
		id, all := "-", a.get().Vtxs
		if len(all) > 0 {
			id = all[0]
			_ = a.adb(s, 15*time.Second, func(string) {}, "shell", "for v in "+strings.Join(all, " ")+"; do echo $v; done >"+remote+"/kooka-vtxs")
		}
		a.set(func(s *State) { s.Cleaned = false })
		a.phase("Copying the menu entry to the goggles")
		for _, f := range [][2]string{{"wifi.sh", "kooka-wifi.sh"}, {"kooka-core-goggles", "kooka-core"}, {"kooka-rx", "kooka-rx"}, {"menu-main-core", "kooka-main-core"}, {"menu-main-rx", "kooka-main-rx"}, {"menu-ap.bin", "kooka-ap.bin"}, {"menu-l1c-tx.bin", "kooka-l1c-tx.bin"}, {"menu-start.sh", "kooka-start.sh"}, {"menu-font.bin", "kooka-font.bin"}, {"menu-notes.bin", "kooka-notes.bin"}, {"menu-row.so", "kooka-row.so"}, {"menu-wide.so", "kooka-wide.so"}, {"menu-tile.rgba", "kooka-tile.rgba"}, {"menu-mod.json", "kooka-mod.json"}, {"menu-launch.sh", "kooka-launch.sh"}, {"menu-add.sh", "kooka-add.sh"}} {
			if err := a.push(s, f[0], f[1]); err != nil {
				return err
			}
		}
		a.phase("Adding it to what runs on the goggles now")
		ok := false
		take := func(l string) {
			ok = ok || strings.HasPrefix(l, "kookaburra: added")
			if w, yes := strings.CutPrefix(l, "full screen: "); yes {
				a.set(func(s *State) { s.Wide = w })
			}
			if l == "testing the graphics chip" {
				a.phase("Testing the goggles' graphics chip for the full-screen picture")
			}
			if l == "the goggles' menu starts again" {
				a.phase("The goggles' menu starts again. It goes dark for a moment (up to 2 minutes)")
			}
		}
		if err := a.adb(s, 6*time.Minute, take, "shell", "sh "+remote+"/kooka-add.sh "+id+" "+show); err != nil {
			if a.ctx.Err() != nil {
				return err
			}
			return a.ending(s, err, "kooka-add-result", "kooka-add.pid")
		}
		if !ok {
			return errors.New("the goggles did not confirm it")
		}
		return nil
	}
}

// The recorder goes on when the connection is lost, and leaves a note about how it ended.
func (a *App) ending(s State, was error, result, pid string) error {
	tries := 50
	if a.get().Job.Kind == "watch" { // it goes on for up to 5 minutes
		tries = 210
	}
	for i := 0; i < tries && a.ctx.Err() == nil; i++ {
		o, err := a.cmd(8*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", fmt.Sprintf("cat %[1]s/%[2]s 2>/dev/null; [ -f %[1]s/%[3]s ] && echo running; echo asked", remote, result, pid))
		if err == nil && strings.Contains(o, "asked") && !slices.Contains(strings.Split(strings.ReplaceAll(o, "\r", ""), "\n"), "running") {
			for _, l := range strings.Split(strings.ReplaceAll(o, "\r", ""), "\n") {
				if strings.HasPrefix(l, "radio: ") {
					a.set(func(s *State) { s.RadioBad = strings.Contains(l, "NOT") })
				}
				if m, ok := strings.CutPrefix(l, "failed: "); ok {
					return errors.New(m)
				}
				if l == "ok" {
					a.log("the connection was lost, but the goggles finished it")
					return nil
				}
			}
			return was
		}
		if i == 0 {
			a.log("the connection was lost; waiting for the goggles to finish")
		}
		time.Sleep(retry)
	}
	return was
}

// Google's own platform-tools, into our folder only.
func (a *App) fetchAdb(State) error {
	a.phase("Downloading adb from Google")
	cl := http.Client{Timeout: 10 * time.Minute}
	r, err := cl.Get(adbURL)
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
	a.phase("Unpacking")
	if err := unzipTools(b, filepath.Join(a.dir, "platform-tools")); err != nil {
		return err
	}
	a.findAdb()
	if a.get().Adb == "" {
		return errors.New("the downloaded adb does not start")
	}
	return nil
}
func unzipTools(b []byte, dir string) error {
	z, err := zip.NewReader(bytes.NewReader(b), int64(len(b)))
	if err != nil {
		return err
	}
	if err := os.MkdirAll(dir, 0o755); err != nil {
		return err
	}
	ok := false
	for _, f := range z.File {
		n, in := strings.CutPrefix(f.Name, "platform-tools/")
		if !in || n == "" || strings.ContainsAny(n, `/\:`) || strings.HasPrefix(n, "..") || !f.Mode().IsRegular() {
			continue // the few files adb needs are at the top
		}
		r, err := f.Open()
		if err != nil {
			return err
		}
		d, err := io.ReadAll(io.LimitReader(r, 100<<20))
		r.Close()
		if err != nil {
			return err
		}
		if err := os.WriteFile(filepath.Join(dir, n), d, 0o755); err != nil {
			return err
		}
		ok = ok || n == adbName
	}
	if !ok {
		return errors.New("no adb in the download")
	}
	return nil
}

// Ends what is running, gives the radio back if a recording was cut off, and takes our files off the goggles.
func (a *App) remove(s State) error {
	a.fetchFlights(s) // removing deletes them on the goggles
	a.phase("Stopping everything and removing the helper's files from the goggles")
	if err := a.adb(s, time.Minute, none, "push", filepath.Join(a.dir, "remove.sh"), remote+"/kooka-remove.sh"); err != nil {
		return err
	}
	ok := false
	if err := a.adb(s, 5*time.Minute, func(l string) { ok = ok || l == "all removed" }, "shell", "sh "+remote+"/kooka-remove.sh"); err != nil {
		return err
	}
	if !ok {
		return errors.New("the goggles did not confirm it")
	}
	a.set(func(s *State) { s.Cleaned, s.RadioBad = true, false })
	return nil
}

// Takes our folder off the PC; the recordings stay.
func (a *App) removePC(s State) error {
	a.phase("Removing the helper's files from this PC")
	if strings.HasPrefix(s.Adb, a.dir) {
		_, _ = a.cmd(10*time.Second, s.Adb, "kill-server")
	}
	var err error
	for i := 0; i < 10; i++ {
		if err = os.RemoveAll(a.dir); err == nil {
			break
		}
		time.Sleep(500 * time.Millisecond)
	}
	if err == nil {
		a.set(func(s *State) { s.PCGone, s.Adb, s.Files = true, "", false })
	}
	return err
}

func (a *App) report() string {
	s := a.get()
	var b strings.Builder
	fmt.Fprintf(&b, "Kookaburra Helper report\ngoggles: %s, build %s, SELinux %s, root %v, OpenOFDM %v\nadb: %s\n", s.Conn.State, s.Conn.Build, s.Conn.SELinux, s.Conn.Root, s.Conn.OFDM, s.AdbVer)
	for _, k := range []string{"QPSK", "16QAM", "64QAM"} {
		if v, ok := s.Bench[k]; ok {
			fmt.Fprintf(&b, "speed %s: %.2f x real time\n", k, v)
		}
	}
	if len(s.Bench) > 0 {
		fmt.Fprintf(&b, "QPSK on one core: %.2f x real time; idle before the test: %d %%; mods running: %s\n", s.One, s.Idle, strings.Join(s.Conn.Busy, ", "))
	}
	if s.Real != nil {
		fmt.Fprintf(&b, "your recording on the goggles (%s): %.2f x real time\n", s.Real.Mode, s.Real.X)
	}
	if s.USB != nil {
		fmt.Fprintf(&b, "USB devices seen on the goggles' own port: %d %s\n", len(s.USB.Found), strings.Join(s.USB.Found, " | "))
	}
	if s.Shown != nil {
		fmt.Fprintf(&b, "your recording shown in the goggles: %d of %d pictures, %.1f a second, %.1f ms from received to shown; the person saw: %s\n", s.Shown.Pics, s.Shown.Of, s.Shown.Fps, s.Shown.Ms, s.Shown.Saw)
	}
	if s.Wifi != nil {
		fmt.Fprintf(&b, "signal test (restart needed: %v):\n%s\n", s.Wifi.Hung, strings.Join(s.Wifi.Lines, "\n"))
	}
	if s.Live != nil {
		fmt.Fprintf(&b, "live picture (restart needed: %v, seen: %s):\n%s\n", s.Live.Hung, s.Live.Saw, strings.Join(s.Live.Lines, "\n"))
	}
	if s.Bind != nil {
		fmt.Fprintf(&b, "bind test (restart needed: %v):\n%s\n", s.Bind.Hung, strings.Join(s.Bind.Lines, "\n"))
	}
	if s.Vtx != nil {
		fmt.Fprintf(&b, "VTX test (restart needed: %v):\n%s\n", s.Vtx.Hung, strings.Join(s.Vtx.Lines, "\n"))
	}
	if s.Capture != nil {
		fmt.Fprintf(&b, "recording at %d MHz:\n%s\n", s.Capture.MHz, strings.Join(s.Capture.Lines, "\n"))
	}
	if s.Job.Err != "" {
		fmt.Fprintf(&b, "last error (%s): %s\n", s.Job.Kind, s.Job.Err)
	}
	fmt.Fprintf(&b, "log of the last job (%s):\n%s\n", s.Job.Kind, strings.Join(s.Job.Log, "\n"))
	return b.String()
}

// Can the goggles' main radio be used for a recording now?
func (a *App) radioFree() error {
	if c := a.get().Conn; !c.OFDM {
		return errors.New("OpenOFDM is not installed on the goggles")
	} else if !c.Root {
		return errors.New("the goggles do not give this app the access it needs to restart the radio, so nothing was started")
	} else if c.OFDMRun {
		return errors.New("OpenOFDM is open on the goggles: press BACK there first")
	} else if c.Walk {
		return errors.New("KOOKABURRA is open on the goggles: press BACK there first, and wait half a minute")
	}
	return nil
}

// The VTXs that KOOKABURRA in the goggles' menu has learned, the last one first, before those that only this PC knows.
func (a *App) learnID(s State) {
	o, _ := a.cmd(10*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "cat "+remote+"/kooka-app/vtx "+remote+"/kooka-app/vtxs 2>/dev/null")
	var all []string
	for _, v := range append(strings.Fields(o), a.get().Vtxs...) {
		if v = strings.ToLower(v); vtxID.MatchString(v) && !slices.Contains(all, v) && len(all) < 8 {
			all = append(all, v)
		}
	}
	if len(all) == 0 || slices.Equal(all, a.get().Vtxs) {
		return
	}
	a.keepID(all[0])
	a.set(func(s *State) { s.Vtxs = all })
	_ = os.WriteFile(filepath.Join(a.dir, "vtx-list"), []byte(strings.Join(all, "\n")+"\n"), 0o600)
}

// The VTX's ID is asked for once.
func (a *App) keepID(id string) {
	id = strings.ToUpper(id)
	a.set(func(s *State) { s.VtxID = id })
	_ = os.WriteFile(filepath.Join(a.dir, "vtx-id"), []byte(id), 0o600)
}

func (a *App) do(what, arg string) error {
	switch what {
	case "fetch":
		return a.start("fetch", false, a.fetchAdb)
	case "bench":
		return a.start("bench", true, a.bench)
	case "real":
		return a.start("bench", true, func(s State) error { return a.real(s, a.recordings()) })
	case "show":
		return a.start("show", true, func(s State) error { return a.show(s, a.recordings()) })
	case "usb":
		return a.start("usb", true, a.usb)
	case "watch", "watchbind":
		id := strings.ToLower(strings.TrimSpace(arg))
		if !vtxID.MatchString(id) || id == "ffffffff" || id == "00000000" {
			return errors.New("the VTX's ID has 8 characters, 0 to 9 and A to F. The VTX test shows it")
		}
		a.keepID(id)
		if err := a.radioFree(); err != nil {
			return err
		}
		return a.start("watch", true, a.watch(id, what == "watchbind"))
	case "entry": // no ID: a VTX in bind mode says its own. What to show: r the readout, o the flight controller's OSD
		if arg != "ro" && arg != "r" && arg != "o" {
			arg = "-"
		}
		if err := a.radioFree(); err != nil {
			return err
		}
		return a.start("entry", true, a.entry(arg))
	case "unwatch":
		s := a.get()
		if s.Job.Running && s.Job.Kind == "watch" {
			a.phase("Stopping. The goggles get their normal radio back (up to a minute)")
			if _, err := a.cmd(10*time.Second, s.Adb, "-s", s.Conn.Serial, "shell", "touch "+remote+"/kooka-stop"); err != nil {
				return errors.New("the goggles did not take it. They stop by themselves after 5 minutes, or when you restart them")
			}
		}
		return nil
	case "sawlive":
		if !map[string]bool{"good": true, "broken": true, "nothing": true}[arg] {
			return errors.New("unknown answer")
		}
		a.set(func(s *State) {
			if s.Live != nil {
				v := *s.Live
				v.Saw = arg
				s.Live = &v
			}
		})
		go func() { _ = a.saveLogs(false) }()
		return nil
	case "saw":
		if !map[string]bool{"good": true, "broken": true, "nothing": true}[arg] {
			return errors.New("unknown answer")
		}
		a.set(func(s *State) {
			if s.Shown != nil {
				v := *s.Shown
				v.Saw = arg
				s.Shown = &v
			}
		})
		go func() { _ = a.saveLogs(false) }()
		return nil
	case "remove": // works in the middle of a job too
		if !a.removing.TryLock() {
			return nil // already on it
		}
		defer a.removing.Unlock()
		if c := a.get(); c.Conn.State != "ok" {
			return errors.New("the goggles are not connected. Restart them: that alone brings the normal radio back. Then plug them in and press Remove again")
		} else if c.Job.Running {
			if c.Job.Kind == "remove" {
				return nil
			}
			a.mu.Lock()
			stop := a.cancel
			a.mu.Unlock()
			stop()
			a.wg.Wait()
		}
		if a.get().Conn.State != "ok" {
			return errors.New("the goggles are not connected. Restart them, plug them in and press Remove again")
		}
		return a.start("remove", true, a.remove)
	case "removepc":
		return a.start("removepc", false, a.removePC)
	case "capture":
		n, err := strconv.Atoi(arg)
		if err != nil || n < 5470 || n > 5969 {
			return errors.New("the goggles tune from 5470 to 5969 MHz")
		}
		if err := a.radioFree(); err != nil {
			return err
		}
		return a.start("capture", true, a.capture(n))
	case "wifi":
		if err := a.radioFree(); err != nil {
			return err
		}
		return a.start("wifi", true, a.wifi)
	case "vtx":
		if err := a.radioFree(); err != nil {
			return err
		}
		return a.start("vtx", true, a.vtx)
	case "bind":
		id := strings.ToLower(strings.TrimSpace(arg))
		if !vtxID.MatchString(id) || id == "ffffffff" || id == "00000000" {
			return errors.New("the VTX's ID has 8 characters, 0 to 9 and A to F. The VTX test shows it")
		}
		a.keepID(id)
		if err := a.radioFree(); err != nil {
			return err
		}
		return a.start("bind", true, a.bind(id))
	case "check":
		if c := a.get(); c.Job.Running || c.PCGone {
			return nil
		}
		a.set(func(s *State) { s.Paused = false })
		a.findAdb()
		a.set(func(s *State) { s.Player = a.findPlayer() != "" })
		go a.look()
	case "tinkerglass": // the browser and adb cannot hold the goggles at the same time
		s := a.get()
		if s.Job.Running {
			return errors.New("wait until the running step has ended")
		}
		a.set(func(s *State) { s.Paused = true; s.Conn = Conn{State: "none", Others: []string{}, Busy: []string{}} })
		a.poll.Lock()
		if s.Adb != "" {
			_, _ = a.cmd(10*time.Second, s.Adb, "kill-server")
		}
		a.poll.Unlock()
		return openThing(links["tinkerglass"])
	case "link":
		if u, ok := links[arg]; ok {
			return openThing(u)
		}
		return errors.New("unknown link")
	case "logs":
		if c := a.get(); c.Job.Running {
			return errors.New("wait until the running step has ended")
		}
		a.poll.Lock()
		err := a.saveLogs(true)
		a.poll.Unlock()
		if err != nil {
			return err
		}
		a.set(func(s *State) { s.Logs = true })
		return openThing(a.rec)
	case "folder":
		if err := os.MkdirAll(a.rec, 0o755); err != nil {
			return err
		}
		return openThing(a.rec)
	case "play":
		s, p := a.get(), a.findPlayer()
		video := ""
		if arg == "bind" && s.Bind != nil {
			video = s.Bind.Video
		} else if arg == "" && s.Capture != nil {
			video = s.Capture.Video
		}
		if video == "" {
			return errors.New("no video yet")
		}
		if p == "" {
			return errors.New("VLC is not installed")
		}
		return exec.Command(p, video).Start()
	default:
		return errors.New("unknown action")
	}
	return nil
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
		w.Header().Set("Link", `<data:,>; rel="icon"`)
		_, _ = w.Write(page)
	})
	m.HandleFunc("GET /api/state", guard(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(a.get())
	}))
	m.HandleFunc("GET /api/report", guard(func(w http.ResponseWriter, r *http.Request) { _, _ = io.WriteString(w, a.report()) }))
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
	if u := os.Getenv("KOOKA_ADB_URL"); u != "" { // tests, or a mirror
		adbURL = u
	}
	a := &App{dir: filepath.Join(base, "Kookaburra"), rec: filepath.Join(home, "Kookaburra recordings"), seen: time.Now().Add(time.Minute)}
	b := make([]byte, 16)
	_, _ = rand.Read(b)
	a.token = hex.EncodeToString(b)
	a.s = State{Version: version, Conn: Conn{State: "none", Others: []string{}, Busy: []string{}}, Idle: -1, Job: Job{Log: []string{}}, Folder: a.rec, Recs: len(a.recordings()) > 0, CanFetch: runtime.GOOS == "windows" || os.Getenv("KOOKA_ADB_URL") != ""}
	if err := a.unpack(); err != nil {
		a.s.FilesErr = err.Error()
	} else {
		a.s.Files = true
	}
	if b, err := os.ReadFile(filepath.Join(a.dir, "vtx-id")); err == nil && vtxID.MatchString(strings.ToLower(strings.TrimSpace(string(b)))) {
		a.s.VtxID = strings.TrimSpace(string(b))
	}
	list, _ := os.ReadFile(filepath.Join(a.dir, "vtx-list"))
	for _, v := range append(strings.Fields(string(list)), strings.ToLower(a.s.VtxID)) {
		if vtxID.MatchString(v) && !slices.Contains(a.s.Vtxs, v) {
			a.s.Vtxs = append(a.s.Vtxs, v)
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
	mark := filepath.Join(a.dir, "instance") // the helper started last is the one that counts
	_ = os.WriteFile(mark, []byte(a.token[:8]), 0o600)
	if os.Getenv("KOOKA_NO_WINDOW") != "" {
		_ = os.WriteFile(filepath.Join(a.dir, "url.txt"), []byte(url), 0o600)
	} else {
		openWindow(url)
	}
	a.findAdb()
	a.set(func(s *State) { s.Player = a.findPlayer() != "" })
	for { // looks at the goggles every 3 s, and ends when the window has been closed for a while
		a.look()
		time.Sleep(3 * time.Second)
		a.mu.Lock()
		gone, busy := time.Since(a.seen) > 10*time.Minute, a.s.Job.Running // a minimized window may sleep for minutes
		a.mu.Unlock()
		if b, err := os.ReadFile(mark); err == nil && string(b) != a.token[:8] && !busy {
			return // a newer one runs: leave adb to it
		}
		if gone && !busy {
			break
		}
	}
	if s := a.get(); a.ownAdb && s.Adb != "" {
		_, _ = a.cmd(10*time.Second, s.Adb, "kill-server")
	}
}
