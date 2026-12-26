#!/usr/bin/env python3
import os
import pty
import re
import select
import signal
import subprocess
import sys
import tempfile
import termios
import time

SHELL = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "shell.out")
PROMPT = r"<[^<>\r\n]*@[^<>\r\n]*:[^<>\r\n]*> "
CTRL_C, CTRL_Z, CTRL_D = b"\x03", b"\x1a", b"\x04"


class Shell:
    def __init__(self, cwd):
        self.buf = ""
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.chdir(cwd)
            attrs = termios.tcgetattr(0)
            attrs[3] &= ~termios.ECHO
            termios.tcsetattr(0, termios.TCSANOW, attrs)
            os.execv(SHELL, [SHELL])
        self.expect(PROMPT)

    def read(self, timeout):
        if select.select([self.fd], [], [], timeout)[0]:
            try:
                data = os.read(self.fd, 4096)
            except OSError:
                return False
            self.buf += data.decode(errors="replace").replace("\r", "")
            return bool(data)
        return True

    def expect(self, pattern, timeout=5.0):
        end = time.time() + timeout
        alive = True
        while True:
            match = re.search(pattern, self.buf)
            if match:
                seen = self.buf[:match.end()]
                self.buf = self.buf[match.end():]
                return seen, match
            if not alive or time.time() > end:
                raise AssertionError("expected %r, got %r" % (pattern, self.buf))
            alive = self.read(0.1)

    def run(self, line):
        os.write(self.fd, (line + "\n").encode())
        return self.expect(PROMPT)[0]

    def start(self, line, settle=0.4):
        os.write(self.fd, (line + "\n").encode())
        time.sleep(settle)

    def key(self, key):
        os.write(self.fd, key)
        return self.expect(PROMPT)[0]


def check(name, condition, detail=""):
    if not condition:
        raise AssertionError("%s: %r" % (name, detail))
    print("PASS", name)


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False


def zombies_of(parent):
    found = []
    for entry in os.listdir("/proc"):
        if not entry.isdigit():
            continue
        try:
            with open("/proc/%s/stat" % entry) as stat:
                fields = stat.read().rsplit(")", 1)[1].split()
        except OSError:
            continue
        if fields[0] == "Z" and int(fields[1]) == parent:
            found.append(int(entry))
    return found


def test_terminal(cwd):
    sh = Shell(cwd)

    out = sh.run("echo one ; echo two")
    check("; runs left to right", "one\ntwo\n" in out, out)
    check("trailing ; rejected", "Invalid Syntax!" in sh.run("echo x ;"))

    out = sh.run("sleep 0.5 &")
    check("& prints job id and pid", re.search(r"\[1\] \d+\n", out), out)
    time.sleep(1)
    out += sh.run("")
    check("normal exit reported",
          re.search(r"sleep with pid \d+ exited normally", out), out)
    out = sh.run("false &")
    time.sleep(0.5)
    out += sh.run("")
    check("abnormal exit reported",
          re.search(r"false with pid \d+ exited abnormally", out), out)
    out = sh.run("cat &")
    time.sleep(0.5)
    out += sh.run("")
    check("background stdin is /dev/null",
          re.search(r"cat with pid \d+ exited normally", out), out)

    out = sh.run("tail -f /dev/null & sleep 30 &")
    tail, sleeper = re.findall(r"\[(\d+)\] (\d+)", out)
    out = sh.run("activities")
    check("activities sorted by name",
          out.index("sleep - Running") < out.index("tail - Running"), out)

    out = sh.run("ping %s 19" % sleeper[1])
    check("ping sends a signal",
          "Sent signal 19 to process with pid " + sleeper[1] in out, out)
    time.sleep(0.3)
    out = sh.run("activities")
    check("stopped state shown", "sleep - Stopped" in out, out)
    out = sh.run("bg " + sleeper[0])
    check("bg resumes", "[%s] sleep &" % sleeper[0] in out, out)
    check("bg twice", "Job already running" in sh.run("bg " + sleeper[0]))
    check("ping missing pid",
          "No such process found" in sh.run("ping 999999999 9"))
    out = sh.run("ping %s 41" % sleeper[1])
    out += sh.run("ping %s 9" % tail[1])
    time.sleep(0.5)
    out += sh.run("")
    check("signal number taken mod 32",
          "sleep with pid %s exited abnormally" % sleeper[1] in out, out)

    sh.buf = ""
    sh.key(CTRL_C)
    check("Ctrl-C at prompt: shell survives", "ok" in sh.run("echo ok"))
    sh.start("sleep 30")
    sh.key(CTRL_C)
    out = sh.run("activities")
    check("Ctrl-C kills foreground job", "sleep" not in out, out)

    sh.start("sleep 30")
    out = sh.key(CTRL_Z)
    match = re.search(r"\[(\d+)\] Stopped sleep", out)
    check("Ctrl-Z stops foreground job", match, out)
    job = match.group(1)
    check("stopped job listed", "sleep - Stopped" in sh.run("activities"))
    check("bg after Ctrl-Z", "[%s] sleep &" % job in sh.run("bg"))
    sh.start("fg " + job)
    out = sh.key(CTRL_Z)
    check("fg, stop again, same job id",
          "sleep\n" in out and "[%s] Stopped sleep" % job in out, out)
    sh.start("fg")
    sh.key(CTRL_C)
    out = sh.run("activities")
    check("fg then Ctrl-C removes job", "sleep" not in out, out)
    check("fg unknown job", "No such job" in sh.run("fg 99"))
    check("bg with no jobs", "No such job" in sh.run("bg"))

    sh.start("cat")
    os.write(sh.fd, b"typed\n")
    sh.expect("typed\n")
    sh.key(CTRL_D)
    check("foreground job can read the terminal", True)

    sh.start("sleep 30 | cat")
    out = sh.key(CTRL_Z)
    check("Ctrl-Z stops a whole pipeline", "Stopped sleep" in out, out)

    out = sh.run("ls /proc/self/fd")
    check("children get no extra descriptors",
          re.findall(r"(?<!\S)\d+(?!\S)", out) == ["0", "1", "2", "3"],
          out)
    check("no zombies", not zombies_of(sh.pid), zombies_of(sh.pid))

    pid = int(re.search(r"\[\d+\] (\d+)", sh.run("sleep 30 &")).group(1))
    os.write(sh.fd, CTRL_D)
    sh.expect("logout\n")
    status = os.waitpid(sh.pid, 0)[1]
    check("Ctrl-D prints logout and exits 0", status == 0, status)
    check("Ctrl-D kills jobs", not alive(pid), pid)


def test_forwarding(cwd):
    proc = subprocess.Popen([SHELL], cwd=cwd, stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        for command, sig in (("sleep 30", signal.SIGTSTP),
                             ("sleep 31", signal.SIGINT)):
            proc.stdin.write((command + "\n").encode())
            proc.stdin.flush()
            time.sleep(0.4)
            proc.send_signal(sig)
            time.sleep(0.4)
        out = proc.communicate(b"activities\n", timeout=5)[0].decode()
    finally:
        if proc.poll() is None:
            proc.kill()
    check("handler forwards SIGTSTP", "Stopped sleep" in out, out)
    check("handler forwards SIGINT and shell survives",
          out.count("- Stopped") == 1 and "logout" in out, out)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        test_terminal(tmp)
        test_forwarding(tmp)
    print("All tests passed.")
