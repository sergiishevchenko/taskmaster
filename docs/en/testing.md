# Testing Taskmaster

Manual checks for the main features. Each check uses a config from `configs/`.

Build the project first:

```bash
make
```

Most checks run `taskmasterd` and control it with `taskmasterctl`. Run them as a regular user unless a check says `sudo`. Stop the daemon after each check:

```bash
./taskmasterctl shutdown
```

Events are written to `taskmaster.log` in the current directory.

## 1. Start and status

```bash
./taskmasterd configs/demo.yaml
sleep 2
./taskmasterctl status
```

Expected: `sleeper` is `RUNNING` with a pid and uptime. `hello` is `EXITED`, and `/tmp/taskmaster-hello.out` contains `hello-from-taskmaster`.

## 2. Restart after a crash

With `configs/demo.yaml` running, kill the `sleeper` process:

```bash
kill -9 <pid>
sleep 2
./taskmasterctl status sleeper
```

Expected: `sleeper` is `RUNNING` again with a new pid. The log shows `unexpected death sleeper` and `restarting sleeper`.

## 3. Stop, start, and restart

```bash
./taskmasterctl stop sleeper
./taskmasterctl status sleeper
./taskmasterctl start sleeper
./taskmasterctl restart sleeper
./taskmasterctl status sleeper
```

Expected: `STOPPED` after `stop`, running again after `start`, and a new pid after `restart`.

## 4. Failed start

```bash
./taskmasterd configs/failstart.yaml
sleep 6
./taskmasterctl status
```

Expected: `flaky` is `FATAL`. The log shows `BACKOFF` and `retrying flaky` before `entered FATAL flaky`.

## 5. Multiple instances

```bash
./taskmasterd configs/numprocs.yaml
./taskmasterctl status
./taskmasterctl stop worker:01
./taskmasterctl status worker
```

Expected: four instances named `worker:00` to `worker:03`. Only `worker:01` is `STOPPED`.

## 6. Manual start

```bash
./taskmasterd configs/manual.yaml
./taskmasterctl status
./taskmasterctl start idle
./taskmasterctl status
```

Expected: `idle` starts as `STOPPED` and becomes `RUNNING` after `start idle`.

## 7. Large output

```bash
./taskmasterd configs/flood.yaml
sleep 1
./taskmasterctl status
./taskmasterctl shutdown
ls -lh /tmp/taskmaster-flood.out
rm -f /tmp/taskmaster-flood.out
```

Expected: the daemon still answers, and the output file grows. Do not leave this config running, because the file grows quickly.

## 8. Reload

```bash
cp configs/reload-a.yaml /tmp/reload.yaml
./taskmasterd /tmp/reload.yaml
sleep 2
./taskmasterctl /tmp/reload.yaml status
cp configs/reload-b.yaml /tmp/reload.yaml
kill -HUP "$(cat /tmp/taskmaster.pid)"
sleep 2
./taskmasterctl /tmp/reload.yaml status
```

Expected: `keep` has the same pid, `change` has a new pid, and `added` is running.

Then break the file and reload again:

```bash
echo "programs: [" > /tmp/reload.yaml
./taskmasterctl /tmp/reload.yaml reload
./taskmasterctl /tmp/reload.yaml status
```

Expected: `reload failed`, and every process keeps running.

## 9. Environment, working directory, and umask

Save this as `/tmp/env.yaml`:

```yaml
logfile: taskmaster.log
programs:
  probe:
    cmd: "/bin/sh -c 'echo $GREETING; pwd; umask'"
    autorestart: never
    starttime: 0
    workingdir: /tmp
    umask: "027"
    stdout: /tmp/probe.out
    env:
      GREETING: hello
```

```bash
rm -f /tmp/probe.out
./taskmasterd /tmp/env.yaml
sleep 1
cat /tmp/probe.out
```

Expected: `hello`, `/tmp`, and `0027`.

## 10. Forced kill

Save this as `/tmp/stubborn.yaml`:

```yaml
logfile: taskmaster.log
programs:
  stubborn:
    cmd: "/bin/sh -c 'trap \"\" TERM; while true; do sleep 1; done'"
    starttime: 0
    stoptime: 2
```

```bash
./taskmasterd /tmp/stubborn.yaml
sleep 1
./taskmasterctl stop stubborn
grep SIGKILL taskmaster.log
```

Expected: `stop` returns after about 2 seconds, and the log shows `killing stubborn ... with SIGKILL`.

## 11. Foreground shell

```bash
./taskmaster configs/demo.yaml
```

Expected: the `taskmaster>` prompt appears. `Tab` completes commands and process names, the arrow keys browse history, and `Ctrl-C` does not stop the supervisor. `shutdown` exits.

## 12. Client shell

```bash
./taskmasterd -n configs/demo.yaml
```

In another terminal:

```bash
./taskmasterctl
```

Expected: the `taskmasterctl>` prompt appears. `Ctrl-D` closes the client and leaves the daemon running.

## 13. Attach and detach

```bash
./taskmasterd configs/attach.yaml
./taskmasterctl attach console
```

Type `echo hello`, then press `Ctrl-]`.

Expected: the shell inside `console` answers, and `Ctrl-]` prints `[detached]`. `status` still shows `console` as `RUNNING`. Attaching again replays the earlier output.

```bash
./taskmasterctl attach echo
./taskmasterctl attach echo:01
```

Expected: the first command lists `echo:00` and `echo:01`. The second attaches to `echo:01`.

## 14. Logging and alerts

Start a receiver for the webhook in another terminal:

```bash
python3 -c '
from http.server import BaseHTTPRequestHandler, HTTPServer
class H(BaseHTTPRequestHandler):
    def do_POST(self):
        print(self.rfile.read(int(self.headers["Content-Length"])).decode(), flush=True)
        self.send_response(200)
        self.end_headers()
HTTPServer(("127.0.0.1", 8080), H).serve_forever()'
```

```bash
./taskmasterd configs/reporting.yaml
./taskmasterctl start flaky
sleep 3
```

Expected: `taskmaster.log` contains `DEBUG` lines, and the receiver prints a `fatal` event for `flaky`. Kill `worker` with `kill -9` to receive an `unexpected_death` event.

Syslog:

```bash
journalctl -t taskmaster
```

Log reopen:

```bash
mv taskmaster.log taskmaster.log.1
kill -USR2 "$(cat /tmp/taskmaster.pid)"
sleep 1
cat taskmaster.log
```

Expected: a new `taskmaster.log` starts with `log file reopened`.

## 15. Privilege drop

```bash
sudo ./taskmasterd configs/demo.yaml
```

Expected: the daemon refuses to start because no `user` is set.

```bash
sudo ./taskmasterd configs/user-global.yaml
sleep 1
cat /tmp/taskmaster-whoami.out
ps -o user,pid,cmd -p "$(cat /tmp/taskmaster-user.pid)"
sudo ./taskmasterctl configs/user-global.yaml shutdown
```

Expected: both the daemon and its processes run as `nobody`.

```bash
sudo ./taskmasterd configs/user-programs.yaml
sleep 1
ps -e -o user,pid,cmd | grep -E 'taskmasterd|sleep 60'
sudo ./taskmasterctl configs/user-programs.yaml shutdown
```

Expected: the daemon runs as `root`, `first` as `nobody`, and both `second` instances as `daemon`.

## 16. Invalid config

```bash
echo "programs: {}" > /tmp/bad.yaml
./taskmaster /tmp/bad.yaml
```

Expected: an error message and a non-zero exit code.
