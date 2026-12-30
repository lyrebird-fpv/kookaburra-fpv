// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	"strings"
	"testing"
)

const goodLog = "x\r\ntemperatures: amplifiers 45 and 46 C, chip 48.1 C; the normal program had 46 and 45 C, chip 48.2 C: fits\r\nheat: limit lowered to 42 C, amplifiers 45 and 46 C: the calls ended after 146 ms, good\r\nheat: the usual limit of 70 C again: the calls went on after 45 ms, good\r\nheat: no more measuring: the calls ended for good after 911 ms, good\r\n"

func TestJudge(t *testing.T) {
	g := readHeat(goodLog)
	if !g.whole || !g.fits || g.hot != 146 || g.on != 45 || g.blind != 911 {
		t.Fatal(g)
	}
	if l, n := judge([]heatRun{g, g, g}); n != 3 || !strings.Contains(l[len(l)-1], "all 3 runs") {
		t.Fatal(l)
	}
	for _, cut := range []string{"heat: limit", "heat: the usual", "heat: no more", "temperatures:"} {
		var k []string
		for _, x := range strings.Split(goodLog, "\n") {
			if !strings.HasPrefix(x, cut) {
				k = append(k, x)
			}
		}
		b := readHeat(strings.Join(k, "\n"))
		if l, n := judge([]heatRun{g, g, b}); b.whole || n != 2 || !strings.Contains(l[len(l)-1], "2 of 3") {
			t.Fatal(cut, l)
		}
	}
	if b := readHeat(strings.Replace(goodLog, ": fits", ": does not fit", 1)); b.fits {
		t.Fatal(b)
	} else if _, n := judge([]heatRun{b}); n != 0 {
		t.Fatal("counted as good")
	}
	if l, n := judge(nil); n != 0 || len(l) != 1 {
		t.Fatal(l)
	}
}
