// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990-WSL-Setup.exe: installs the HyOS990 WSL distribution on Windows and starts the builder's
// first setup in a new window (docs/windows-wsl2.md). By At30c, GPL-3.0-or-later.
//
// Steps:
//  1. WSL 2 present (wsl.exe --status); if not, offers to install it (elevated
//     wsl --install --no-distribution) and asks for a reboot.
//  2. The image: -image, else a HyOS990-*.wsl next to the executable (with its .sha256 when there
//     is one), else the release URL built in (-url), checked against the built-in SHA-256.
//  3. wsl --import <name> <dir> <image> --version 2 (an existing distribution is kept unless
//     -reinstall, which asks before deleting it).
//  4. %UserProfile%\.wslconfig: created with memory and swap for the builder when missing (asked).
//  5. A new window (Windows Terminal when present, else a console) runs hyos990-setup in the
//     distribution: packages, ~/Git/HyOS990, ./build.sh deps, VS Code.
//
// No user name or password is asked anywhere: the image has the hyos user without a password.

//go:build windows

package main

import (
	"bufio"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"flag"
	"fmt"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"sort"
	"strings"
	"syscall"
	"time"
	"unicode/utf16"
	"unsafe"
)

// Set at build time by scripts/wsl_image.sh (-ldflags -X).
var (
	version     = "dev"
	imageURL    = ""
	imageSHA256 = ""
)

var stdin = bufio.NewReader(os.Stdin)

func main() {
	name := flag.String("name", "HyOS990", "distribution name")
	dir := flag.String("dir", filepath.Join(os.Getenv("LOCALAPPDATA"), "HyOS990", "WSL"), "where the distribution disk is kept")
	image := flag.String("image", "", "HyOS990 .wsl image (default: next to this program, else the release URL)")
	url := flag.String("url", imageURL, "image download URL")
	sum := flag.String("sha256", imageSHA256, "expected SHA-256 of the image")
	reinstall := flag.Bool("reinstall", false, "delete an existing distribution with this name first (its files are lost)")
	noLaunch := flag.Bool("no-launch", false, "do not open the setup window")
	noDeps := flag.Bool("no-deps", false, "the setup skips ./build.sh deps")
	yes := flag.Bool("yes", false, "answer yes to every question (not to -reinstall)")
	flag.Parse()

	fmt.Printf("HyOS990 WSL setup %s\n\n", version)
	err := run(*name, *dir, *image, *url, strings.ToLower(*sum), *reinstall, *noLaunch, *noDeps, *yes)
	if err != nil {
		fmt.Fprintf(os.Stderr, "\nError: %v\n", err)
	}
	pause()
	if err != nil {
		os.Exit(1)
	}
}

func run(name, dir, image, url, sum string, reinstall, noLaunch, noDeps, yes bool) error {
	wsl, err := exec.LookPath("wsl.exe")
	if err != nil {
		wsl = filepath.Join(os.Getenv("SystemRoot"), "System32", "wsl.exe")
	}
	// 1. WSL itself.
	if _, err := wslOutput(wsl, "--status"); err != nil {
		fmt.Println("WSL is not installed (or not enabled) on this Windows.")
		if !ask("Install WSL now? Windows asks for administrator rights and then a reboot.", yes) {
			return errors.New("WSL is required")
		}
		ps := `Start-Process -Verb RunAs -Wait -FilePath wsl.exe -ArgumentList '--install','--no-distribution'`
		if err := exec.Command("powershell.exe", "-NoProfile", "-Command", ps).Run(); err != nil {
			return fmt.Errorf("WSL install failed: %v", err)
		}
		fmt.Println("\nWSL installed. Reboot Windows, then run this program again.")
		return nil
	}
	if out, err := wslOutput(wsl, "--version"); err == nil {
		fmt.Println(firstLine(out))
	} else {
		fmt.Println("This is the old built-in WSL; run  wsl --update  if the import fails.")
	}

	// 3a. An existing distribution.
	exists, err := distroExists(wsl, name)
	if err != nil {
		return err
	}
	if exists && reinstall {
		fmt.Printf("\n-reinstall: the distribution %s and EVERY file inside it (repository, out/, keys) will be deleted.\n", name)
		if !ask("Type y to delete it.", false) {
			return errors.New("kept the existing distribution")
		}
		if err := wslRun(wsl, "--unregister", name); err != nil {
			return fmt.Errorf("could not delete %s: %v", name, err)
		}
		exists = false
	}
	if exists {
		fmt.Printf("\nThe distribution %s is already installed; nothing is changed (use -reinstall to replace it).\n", name)
	} else {
		// 2. The image.
		path, err := findImage(image, url, sum)
		if err != nil {
			return err
		}
		// 3b. Import.
		if err := os.MkdirAll(dir, 0o755); err != nil {
			return err
		}
		fmt.Printf("\nImporting %s into %s ...\n", name, dir)
		if err := wslRun(wsl, "--import", name, dir, path, "--version", "2"); err != nil {
			return fmt.Errorf("wsl --import failed: %v", err)
		}
		fmt.Printf("%s installed (user hyos, no password).\n", name)
	}

	// 4. .wslconfig.
	wslconfig(wsl, yes)

	// 5. The setup window.
	if noLaunch {
		fmt.Printf("\nOpen it later with:  wsl -d %s   then run  hyos990-setup\n", name)
		return nil
	}
	setup := []string{"hyos990-setup"}
	if noDeps {
		setup = append(setup, "--no-deps")
	}
	args := append([]string{"-d", name, "--cd", "~", "--"}, setup...)
	var cmd *exec.Cmd
	if wt, err := exec.LookPath("wt.exe"); err == nil {
		cmd = exec.Command(wt, append([]string{"-w", "new", "new-tab", "--title", name, wsl}, args...)...)
	} else {
		// start takes its first quoted argument as the window title; exec would not quote a name
		// without spaces, so the command line is written as it is.
		cmd = exec.Command("cmd.exe")
		cmd.SysProcAttr = &syscall.SysProcAttr{CmdLine: fmt.Sprintf(`cmd.exe /c start "%s" "%s" %s`,
			name, wsl, strings.Join(args, " "))}
	}
	if err := cmd.Start(); err != nil {
		return fmt.Errorf("could not open the setup window: %v", err)
	}
	fmt.Println("\nThe setup continues in the new window (packages, repository, ./build.sh deps).")
	fmt.Printf("VS Code: install the WSL extension; the setup opens ~/Git/HyOS990 at the end, or use\n")
	fmt.Printf("\"WSL: Connect to WSL using Distro...\" -> %s.\n", name)
	return nil
}

// findImage returns a checked image path.
func findImage(image, url, sum string) (string, error) {
	if image == "" {
		exe, _ := os.Executable()
		matches, _ := filepath.Glob(filepath.Join(filepath.Dir(exe), "HyOS990-*.wsl"))
		sort.Strings(matches)
		if len(matches) > 0 {
			image = matches[len(matches)-1]
			if b, err := os.ReadFile(image + ".sha256"); err == nil {
				if f := strings.Fields(string(b)); len(f) > 0 {
					sum = strings.ToLower(f[0])
				}
			} else if !strings.Contains(url, filepath.Base(image)) {
				sum = "" // the built-in sum belongs to the release image only
			}
		}
	}
	if image == "" {
		if url == "" {
			return "", errors.New("no image: put HyOS990-<version>.wsl next to this program or pass -image")
		}
		image = filepath.Join(os.TempDir(), filepath.Base(url))
		if err := download(url, image); err != nil {
			return "", err
		}
	}
	fmt.Printf("\nImage: %s\n", image)
	if sum == "" {
		fmt.Println("No SHA-256 to check this image against (no .sha256 next to it).")
		return image, nil
	}
	got, err := fileSHA256(image)
	if err != nil {
		return "", err
	}
	if got != sum {
		return "", fmt.Errorf("SHA-256 mismatch: %s, expected %s", got, sum)
	}
	fmt.Println("SHA-256 checked.")
	return image, nil
}

func download(url, dest string) error {
	fmt.Printf("Downloading %s\n", url)
	resp, err := http.Get(url)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("download: HTTP %s", resp.Status)
	}
	tmp := dest + ".part"
	f, err := os.Create(tmp)
	if err != nil {
		return err
	}
	var done int64
	last := time.Now()
	buf := make([]byte, 1<<20)
	for {
		n, rerr := resp.Body.Read(buf)
		if n > 0 {
			if _, werr := f.Write(buf[:n]); werr != nil {
				f.Close()
				return werr
			}
			done += int64(n)
			if time.Since(last) > time.Second {
				if resp.ContentLength > 0 {
					fmt.Printf("\r  %d / %d MB", done>>20, resp.ContentLength>>20)
				} else {
					fmt.Printf("\r  %d MB", done>>20)
				}
				last = time.Now()
			}
		}
		if rerr == io.EOF {
			break
		}
		if rerr != nil {
			f.Close()
			return rerr
		}
	}
	fmt.Println()
	if err := f.Close(); err != nil {
		return err
	}
	return os.Rename(tmp, dest)
}

func fileSHA256(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

// wslconfig creates %UserProfile%\.wslconfig when missing: about 80% of the RAM (at least 4 GB)
// and 16 GB of swap, which the heavy stages (kernel, images, OTA payload) need.
func wslconfig(wsl string, yes bool) {
	path := filepath.Join(os.Getenv("USERPROFILE"), ".wslconfig")
	if _, err := os.Stat(path); err == nil {
		fmt.Printf("\n%s already exists; left as it is (the builder wants memory=8GB and swap=16GB or more).\n", path)
		return
	}
	gb := totalRAMGB() * 8 / 10
	if gb < 4 {
		gb = 4
	}
	text := fmt.Sprintf("[wsl2]\r\nmemory=%dGB\r\nswap=16GB\r\n", gb)
	fmt.Printf("\n%s does not exist. Proposed (applies to every WSL distribution):\n%s", path, strings.ReplaceAll(text, "\r", ""))
	if !ask("Create it? WSL restarts (wsl --shutdown), closing any open WSL window.", yes) {
		return
	}
	if err := os.WriteFile(path, []byte(text), 0o644); err != nil {
		fmt.Printf("Could not write %s: %v\n", path, err)
		return
	}
	_ = wslRun(wsl, "--shutdown")
}

type memoryStatusEx struct {
	length               uint32
	memoryLoad           uint32
	totalPhys            uint64
	availPhys            uint64
	totalPageFile        uint64
	availPageFile        uint64
	totalVirtual         uint64
	availVirtual         uint64
	availExtendedVirtual uint64
}

func totalRAMGB() int {
	var m memoryStatusEx
	m.length = uint32(unsafe.Sizeof(m))
	proc := syscall.NewLazyDLL("kernel32.dll").NewProc("GlobalMemoryStatusEx")
	if r, _, _ := proc.Call(uintptr(unsafe.Pointer(&m))); r == 0 {
		return 8
	}
	return int(m.totalPhys >> 30)
}

func distroExists(wsl, name string) (bool, error) {
	out, err := wslOutput(wsl, "--list", "--quiet")
	if err != nil {
		// No distribution at all makes some WSL versions fail here.
		return false, nil
	}
	for _, line := range strings.Split(out, "\n") {
		if strings.EqualFold(strings.TrimSpace(line), name) {
			return true, nil
		}
	}
	return false, nil
}

// wslOutput runs wsl.exe and decodes its output (UTF-16LE on older versions, UTF-8 with WSL_UTF8=1).
func wslOutput(wsl string, args ...string) (string, error) {
	cmd := exec.Command(wsl, args...)
	cmd.Env = append(os.Environ(), "WSL_UTF8=1")
	b, err := cmd.Output()
	return decode(b), err
}

func wslRun(wsl string, args ...string) error {
	cmd := exec.Command(wsl, args...)
	cmd.Env = append(os.Environ(), "WSL_UTF8=1")
	cmd.Stdout, cmd.Stderr, cmd.Stdin = os.Stdout, os.Stderr, os.Stdin
	return cmd.Run()
}

func decode(b []byte) string {
	if len(b) >= 2 && len(b)%2 == 0 && b[1] == 0 {
		u := make([]uint16, len(b)/2)
		for i := range u {
			u[i] = uint16(b[2*i]) | uint16(b[2*i+1])<<8
		}
		return strings.ReplaceAll(string(utf16.Decode(u)), "\r", "")
	}
	return strings.ReplaceAll(string(b), "\r", "")
}

func firstLine(s string) string {
	return strings.TrimSpace(strings.SplitN(s, "\n", 2)[0])
}

func ask(question string, yes bool) bool {
	if yes {
		fmt.Println(question + " [y/N] y")
		return true
	}
	fmt.Print(question + " [y/N] ")
	line, _ := stdin.ReadString('\n')
	return strings.EqualFold(strings.TrimSpace(line), "y")
}

func pause() {
	fmt.Print("\nPress Enter to close.")
	_, _ = stdin.ReadString('\n')
}
