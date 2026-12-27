// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	_ "embed"
	"os/exec"
)

//go:embed files/kooka-core-linux
var decoderBin []byte

const decoderName, adbName = "kooka-core", "adb"

func hide(*exec.Cmd)           {}
func adbPlaces() []string      { return nil }
func players() []string        { return nil }
func openThing(s string) error { return exec.Command("xdg-open", s).Start() }
func openWindow(url string)    { _ = openThing(url) }
