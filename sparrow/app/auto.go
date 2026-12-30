// SPDX-License-Identifier: GPL-2.0-only
// The test of the overheat cut-off by itself, several times in a row: every run is kept. Nothing of it transmits.
package main

import (
	"archive/zip"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"
)

const autoRuns = 3

// What one check says about the protection against heat
type heatRun struct {
	ours, normal   string
	hot, on, blind float64 // ms: until the calls ended when too hot, went on, and ended when nobody measured
	fits, whole    bool
}

var tempRe = regexp.MustCompile(`(?m)^temperatures: amplifiers (-?\d+) and (-?\d+) C, chip (-?[\d.]+) C; the normal program had (-?\d+) and (-?\d+) C, chip (-?[\d.]+) C: (fits|does not fit)$`)
var hotRe = regexp.MustCompile(`(?m)^heat: limit lowered to .*: the calls ended after (\d+) ms, good$`)
var onRe = regexp.MustCompile(`(?m)^heat: the usual limit .*: the calls went on after (\d+) ms, good$`)
var blindRe = regexp.MustCompile(`(?m)^heat: no more measuring: the calls ended for good after (\d+) ms, good$`)

func readHeat(t string) (r heatRun) {
	t = strings.ReplaceAll(t, "\r", "")
	if m := tempRe.FindStringSubmatch(t); m != nil {
		r.ours, r.normal, r.fits = fmt.Sprintf("%s and %s °C, chip %s °C", m[1], m[2], m[3]), fmt.Sprintf("%s and %s °C, chip %s °C", m[4], m[5], m[6]), m[7] == "fits"
	}
	n := 0
	for i, re := range []*regexp.Regexp{hotRe, onRe, blindRe} {
		if m := re.FindStringSubmatch(t); m != nil {
			*[]*float64{&r.hot, &r.on, &r.blind}[i], _ = strconv.ParseFloat(m[1], 64)
			n++
		}
	}
	r.whole = n == 3 && r.ours != ""
	return r
}

func judge(r []heatRun) (lines []string, good int) {
	for i, x := range r {
		if x.ours != "" {
			w := "fits"
			if !x.fits {
				w = "does not fit"
			}
			lines = append(lines, fmt.Sprintf("Run %d: amplifiers %s. Normal software: %s: %s", i+1, x.ours, x.normal, w))
		}
		if !x.whole {
			lines = append(lines, fmt.Sprintf("Run %d: the cut-off was not tried to the end", i+1))
			continue
		}
		lines = append(lines, fmt.Sprintf("Run %d: too hot: calls ended after %.1f s. Cooler: went on after %.1f s. No readings: ended for good after %.1f s", i+1, x.hot/1000, x.on/1000, x.blind/1000))
		if x.fits {
			good++
		}
	}
	if good == autoRuns {
		return append(lines, fmt.Sprintf("The overheat cut-off worked in all %d runs", good)), good
	}
	return append(lines, fmt.Sprintf("The overheat cut-off worked in %d of %d runs", good, autoRuns)), good
}

func (a *App) auto(check func() error) func() error {
	return func() error {
		a.set(func(s *State) { s.Auto = []string{} })
		name := "Cut-off test " + time.Now().Format("2006-01-02 150405") + ".zip"
		_ = os.MkdirAll(a.rec, 0o755)
		f, err := os.Create(filepath.Join(a.rec, name))
		if err != nil {
			return err
		}
		defer f.Close()
		z := zip.NewWriter(f)
		defer z.Close()
		var all []heatRun
		var end error
		for i := 1; i <= autoRuns; i++ {
			a.set(func(s *State) { s.Round = fmt.Sprintf("Run %d of %d: ", i, autoRuns) })
			end = check()
			for w := time.Now(); end != nil && !a.halted() && time.Since(w) < 3*time.Minute && (strings.Contains(end.Error(), "BACK first")); { // something else has the radio: wait until it is closed
				a.phase("Waiting: " + end.Error())
				time.Sleep(6 * time.Second)
				if !a.halted() {
					end = check()
				}
			}
			a.saveLogs("check")
			d := filepath.Join(a.dir, "last-check")
			es, _ := os.ReadDir(d)
			for _, e := range es {
				if b, err := os.ReadFile(filepath.Join(d, e.Name())); err == nil {
					if w, err := z.Create(fmt.Sprintf("run%d/%s", i, e.Name())); err == nil {
						_, _ = w.Write(b)
					}
				}
			}
			b, _ := os.ReadFile(filepath.Join(d, "log"))
			r := readHeat(string(b))
			if r.ours != "" || r.whole {
				all = append(all, r)
			}
			v := a.get().Runs["check"]
			if a.halted() || end != nil || v == nil || !v.OK || !r.whole || !r.fits { // no further run after one that was not good
				if end == nil && !a.halted() {
					end = fmt.Errorf("run %d was not good, so no further one was started", i)
				}
				break
			}
		}
		lines, good := judge(all)
		a.set(func(s *State) { s.Auto, s.Round = lines, "" })
		if w, err := z.Create("result.txt"); err == nil {
			_, _ = fmt.Fprintf(w, "Kookaburra Sparrow test %s, %d good runs\n%s\n", version, good, strings.Join(lines, "\n"))
		}
		return end
	}
}
