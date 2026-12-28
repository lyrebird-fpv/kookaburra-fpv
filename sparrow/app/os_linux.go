// SPDX-License-Identifier: GPL-2.0-only
package main

import "os/exec"

const adbName = "adb"

func hide(*exec.Cmd)           {}
func adbPlaces() []string      { return nil }
func openThing(s string) error { return exec.Command("xdg-open", s).Start() }
func openWindow(url string)    { _ = openThing(url) }
