// SPDX-License-Identifier: GPL-2.0-only
// Stands in for adb in tests: goggles, or what FAKE_MODE (or the file it names) says: none, phone, unauthorized, noofdm.
package main

import (
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

func cp(a, b string) {
	r, e := os.Open(a)
	if e != nil {
		fmt.Println("adb: error:", e)
		os.Exit(1)
	}
	w, _ := os.Create(b)
	_, _ = io.Copy(w, r)
	w.Close()
	_ = os.Chmod(b, 0o755)
}
func main() {
	mode, d := os.Getenv("FAKE_MODE"), os.Getenv("FAKE_DIR")
	if b, e := os.ReadFile(filepath.Join(d, "mode")); e == nil {
		mode = strings.TrimSpace(string(b))
	}
	a := os.Args[1:]
	if len(a) > 1 && a[0] == "-s" {
		a = a[2:]
	}
	switch a[0] {
	case "version":
		fmt.Println("Android Debug Bridge version 1.0.41\nVersion 99.0.0-fake")
	case "devices":
		fmt.Println("List of devices attached")
		if mode == "unauthorized" {
			fmt.Println("0123\tunauthorized")
		} else if mode != "none" {
			fmt.Println("PHONE1\tdevice")
			if mode != "phone" {
				fmt.Println("G3FAKE\tdevice")
			}
		}
	case "get-state":
		if i, e := os.Stat(filepath.Join(d, "usbtest")); e == nil && time.Since(i.ModTime()) > 2*time.Second && time.Since(i.ModTime()) < 6*time.Second {
			os.Exit(1)
		}
		fmt.Println("device")
	case "push":
		cp(a[1], filepath.Join(d, filepath.Base(strings.ReplaceAll(a[2], "\\", "/"))))
	case "pull":
		if once := filepath.Join(d, "dropped"); mode == "drop" {
			if _, e := os.Stat(once); e != nil { // the first copy breaks off half way
				_ = os.WriteFile(once, nil, 0o644)
				_ = os.WriteFile(a[2], []byte("half"), 0o644)
				fmt.Println("[ 50%] /data/local/tmp/kooka.iqp")
				os.Exit(1)
			}
		}
		cp(filepath.Join(d, filepath.Base(strings.ReplaceAll(a[1], "\\", "/"))), a[2])
	case "shell":
		s := a[1]
		switch {
		case strings.Contains(s, "getprop"):
			if os.Args[2] == "PHONE1" {
				fmt.Print("b=\r\nt=\r\ne=Enforcing\r\n")
				return
			}
			fmt.Println("b=10.00.67.17\nt=/vendor/tinkerglass\ne=Permissive")
			if mode != "noofdm" {
				fmt.Println("o=1")
			}
			fmt.Println("u=0")
			if _, e := os.Stat(filepath.Join(d, "kooka-app")); e == nil {
				fmt.Println("w=1")
			}
			if mode == "analog" {
				fmt.Println("m=mods/analog/bin/analog_view\nm=mods/network/bin/netd")
			}
			if m, _ := filepath.Glob(filepath.Join(d, "kooka*")); len(m) > 0 {
				fmt.Println("l=1")
			}
		case os.Getenv("FAKE_SH") != "": // the real scripts, by a real shell
			c := exec.Command(os.Getenv("FAKE_SH"), "-c", strings.ReplaceAll(s, "/data/local/tmp", d))
			c.Stdout, c.Stderr = os.Stdout, os.Stderr
			if c.Run() != nil {
				os.Exit(1)
			}
		case strings.Contains(s, "MemAvailable"):
			if mode == "lowmem" {
				fmt.Println("MemAvailable:      40000 kB")
			} else {
				fmt.Println("MemAvailable:     220000 kB")
			}
		case strings.Contains(s, " idle"):
			fmt.Println("idle 31 %")
		case strings.Contains(s, "kooka-add.sh"):
			if mode == "addfail" {
				_ = os.WriteFile(filepath.Join(d, "kooka-add-result"), []byte("failed: PC Display is not among the running mods: add it on the tinkerglass page first\n"), 0o644)
				fmt.Println("failed: PC Display is not among the running mods: add it on the tinkerglass page first")
				os.Exit(1)
			}
			fmt.Println("copying the running version\ntesting the graphics chip\nfull screen: on (4100 us a picture)\nthe goggles' menu starts again")
			time.Sleep(3 * time.Second)
			_ = os.WriteFile(filepath.Join(d, "kooka-app"), nil, 0o644)
			fmt.Println("kookaburra: added, 9952345 bytes, v0.5.0-dev-1-2")
		case strings.Contains(s, "kooka-add-result 2"):
			b, _ := os.ReadFile(filepath.Join(d, "kooka-add-result"))
			fmt.Print(string(b), "asked\n")
		case strings.Contains(s, "kooka-wifi.sh watch"):
			for _, l := range []string{"watch: starting the radio", "state: press the bind button", "state: connected"} {
				fmt.Println(l)
				time.Sleep(1500 * time.Millisecond)
			}
			for i := 0; i < 40; i++ {
				if _, e := os.Stat(filepath.Join(d, "kooka-stop")); e == nil {
					break
				}
				fmt.Printf("live %5.1f s: locked, level 500, 139 bursts, blocks 100 %%, QPSK, 99 pictures a second\n", float64(i))
				time.Sleep(time.Second)
			}
			fmt.Println("the display     1460 of 1460 pictures\ntime            [...--####]\nRESULT: live 33.3 s bursts 3258 blocks 8220 of 13032 pictures 1460 keys 73 late 0 dropped 0 lost 0 shown 1460 lag 1.9 junk 0\nradio: back to normal")
		case strings.Contains(s, "touch /data/local/tmp/kooka-stop"):
			_ = os.WriteFile(filepath.Join(d, "kooka-stop"), nil, 0o644)
		case strings.Contains(s, "sh /data/local/tmp/kooka-wifi.sh"):
			if mode == "wififail" {
				fmt.Println("failed: the Wi-Fi chip did not take channel 149")
				os.Exit(1)
			}
			if mode == "wifihang" {
				fmt.Println("NOT finished\nrestart needed")
			}
			if strings.Contains(s, "kooka-wifi.sh bind ") {
				cp(os.Getenv("FAKE_BOUND"), filepath.Join(d, "kooka.iqp"))
				fmt.Println("all calls done")
				break
			}
			if strings.Contains(s, "kooka-wifi.sh call") {
				cp(os.Getenv("FAKE_VTX"), filepath.Join(d, "kooka.iqp"))
				fmt.Println("all calls done")
				break
			}
			cp(os.Getenv("FAKE_WIFI"), filepath.Join(d, "kooka.iqp"))
			fmt.Println("signal sent")
		case strings.Contains(s, "kooka-wifi-result 2"):
			fmt.Println("radio: back to normal\nfailed: the Wi-Fi chip did not take channel 149\nasked")
		case strings.Contains(s, "kooka-result 2"):
			fmt.Println("radio: back to normal\nok\nasked")
		case strings.Contains(s, "kooka-usb.sh"):
			_ = os.WriteFile(filepath.Join(d, "usbtest"), nil, 0o644)
			fmt.Println("inside 2ca3:1020 speed 5000 wants 0mA at 2-1\n0 port 3 to-pc configured")
		case strings.Contains(s, "kooka-usb.log"):
			fmt.Println("12 port 9 to-pc\nFOUND 0781:5567 speed 480 wants 200mA at 3-1 SanDisk Cruzer Blade")
		case strings.Contains(s, "kooka-show.sh"):
			fmt.Println("1508 of them\nSHOWN 1500 of 1508 pictures, 99.6 a second, 8 dropped; decoder 6.0 ms, from received to shown 14.2 ms on average, 31.0 at worst\nthe display said:\n123 hwdec: fake")
		case strings.Contains(s, " speed "):
			c := exec.Command(os.Getenv("FAKE_DECODER"), "-t", filepath.Join(d, "tables.bin"), "speed", filepath.Join(d, "kooka-speed.iqp"), "-r", "2", "-O", off(s))
			c.Stdout, c.Stderr = os.Stdout, os.Stderr
			_ = c.Run()
		case strings.Contains(s, "kooka-remove.sh"):
			fs, _ := filepath.Glob(filepath.Join(d, "kooka*"))
			for _, f := range append(fs, filepath.Join(d, "tables.bin")) {
				_ = os.Remove(f)
			}
			fmt.Println("all removed")
		case strings.Contains(s, "kooka-capture.sh "):
			if mode == "capfail" {
				fmt.Println("no full capture; the last lines of the log:\nradio_load failed")
				os.Exit(1)
			}
			cp(os.Getenv("FAKE_IQP"), filepath.Join(d, "kooka.iqp"))
			if mode == "drop" {
				os.Exit(1)
			}
			fmt.Println("radio: back to normal")
		}
	}
}
func off(s string) string {
	if _, r, ok := strings.Cut(s, "-O "); ok {
		return strings.Fields(r)[0]
	}
	return "0"
}
