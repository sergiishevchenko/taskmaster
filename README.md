# taskmaster

Job-control supervisor inspired by Supervisor. It is meant to run on Linux. It reads a YAML config, starts the listed programs as child processes, watches whether they stay alive, and applies restart or stop policies.

`make` builds three programs:

| Binary | Role |
| --- | --- |
| `taskmaster` | Foreground supervisor with a built-in control shell |
| `taskmasterd` | Daemon supervisor that listens on a UNIX socket |
| `taskmasterctl` | Client for a running `taskmasterd` |

## Requirements

Linux, plus:

- C++17 compiler
- `yaml-cpp`
- `readline`

On Debian or Ubuntu:

```bash
sudo apt-get install build-essential libyaml-cpp-dev libreadline-dev
```

## Build

```bash
make
```

Other targets: `make clean`, `make fclean`, `make re`.

## Foreground mode

```bash
./taskmaster configs/demo.yaml
```

The process stays in the foreground and opens the `taskmaster>` shell. Programs with `autostart: true` start immediately.

`Ctrl-C` does not stop the supervisor. Stop it with `shutdown`, `quit`, `exit`, or `SIGTERM`. EOF on stdin also shuts the foreground supervisor down.

If stdin is not a terminal, commands can be piped:

```bash
printf 'status\nshutdown\n' | ./taskmaster configs/demo.yaml
```

## Daemon and client

```bash
./taskmasterd configs/demo.yaml
./taskmasterd -n configs/demo.yaml
./taskmasterctl configs/demo.yaml status
./taskmasterctl configs/demo.yaml
```

`taskmasterd` daemonizes, writes its pid to `pidfile`, and listens on `sockfile`. Startup errors are printed before daemonize, then stdin/stdout/stderr go to `/dev/null`. Events continue to go to `logfile`. A second `taskmasterd` using the same `pidfile` or `sockfile` refuses to start.

`taskmasterd -n` keeps the daemon in the foreground for debugging. It still writes the pidfile, opens the socket, and accepts `taskmasterctl`.

`taskmasterctl` loads the config only to find `sockfile`. Without a config path it uses `/tmp/taskmaster.sock`. Extra arguments are sent as one command. With no command it opens the `taskmasterctl>` shell. `Ctrl-D` closes the client and leaves the daemon running.

```bash
./taskmasterctl status
./taskmasterctl configs/demo.yaml start sleeper
./taskmasterctl configs/demo.yaml stop all
```

Stop the daemon with `taskmasterctl shutdown` or `SIGTERM`.

The daemon speaks a line protocol on the UNIX socket. A request is one command line. The reply is the command output followed by a `<<END>>` line. Several clients can be connected at once.

## Commands

The same commands work in `taskmaster`, `taskmasterctl`, and over the daemon socket.

| Command | Behavior |
| --- | --- |
| `status [name...]` | Show every instance, or those matching a program or instance name |
| `start <name\|all>` | Start stopped, exited, or fatal instances |
| `stop <name\|all>` | Stop matching instances and wait until they are gone |
| `restart <name\|all>` | Stop, then start |
| `attach <name>` / `fg <name>` | Connect the console to a process started with `pty: true` |
| `reload` | Reload the config file used at launch |
| `shutdown` / `quit` / `exit` | Stop the supervisor and every child |
| `help [command]` | List commands or describe one command |

A target can be `all`, a program name such as `worker`, or an instance name such as `worker:00`.

The interactive shells support readline editing, history, and completion. The first word completes command names. Later words in `taskmaster` also complete `all`, program names, and instance names.

## Signals

| Signal | Effect |
| --- | --- |
| `SIGHUP` | Reload the configuration without restarting unchanged programs |
| `SIGTERM` | Stop the supervisor and every child |
| `SIGUSR2` | Reopen the log file, for example after rotating it |
| `SIGINT` | Ignored by the supervisor after startup |

Reload can also be requested with the `reload` command.

## Configuration

The config is YAML. It must contain a non-empty `programs` map. Global keys are optional.

### Global keys

| Key | Default | Meaning |
| --- | --- | --- |
| `logfile` | `taskmaster.log` | Supervisor event log |
| `loglevel` | `info` | `debug`, `info`, `warn`, or `error` |
| `syslog` | `false` | Also send log events to syslog |
| `webhook` | unset | `http://` URL that receives failure alerts |
| `sockfile` | `/tmp/taskmaster.sock` | UNIX socket used by `taskmasterd` |
| `pidfile` | `/tmp/taskmaster.pid` | Daemon pid file |
| `user` | unset | User the supervisor switches to on launch |

### Program keys

| Key | Default | Meaning |
| --- | --- | --- |
| `cmd` | required | Command line, split into argv without a shell |
| `numprocs` | `1` | Number of copies to keep |
| `autostart` | `true` | Start when the supervisor starts |
| `autorestart` | `unexpected` | `always`, `never`, or `unexpected` |
| `exitcodes` | `0` | Exit codes treated as expected |
| `starttime` | `1` | Seconds a process must stay alive for a successful start |
| `startretries` | `3` | Failed start attempts before `FATAL` |
| `stopsignal` | `TERM` | Signal used for a graceful stop |
| `stoptime` | `10` | Seconds to wait before `SIGKILL` |
| `stdout` / `stderr` | discard | File path, or `discard` / `/dev/null` / empty |
| `env` | empty | Extra environment variables |
| `workingdir` | empty | Directory to enter before exec |
| `user` | unset | User the program runs as |
| `umask` | unset | Octal umask, preferably quoted as `"022"` |
| `pty` | `false` | Run the program on a pseudo-terminal so it can be attached |

`cmd` is not run through `/bin/sh`. Quotes are honored, so a command that needs shell syntax must name the shell explicitly.

`autorestart` also accepts `true` as `always` and `false` as `never`.

`stopsignal` accepts a signal number or a standard signal name with or without the `SIG` prefix, such as `TERM`, `SIGTERM`, `HUP`, or `ALRM`.

If `numprocs` is 1, the instance name is the program name. If `numprocs` is greater than 1, instances are named `program:00`, `program:01`, and so on.

Unknown keys are treated as errors. An invalid config at launch aborts startup. An invalid config on reload is rejected as a whole: running processes stay as they are.

### Reload behavior

- A program missing from the new file is stopped and removed.
- If spawn fields changed (`cmd`, `numprocs`, `env`, `workingdir`, `user`, `umask`, `pty`, `stdout`, `stderr`), that program is restarted.
- If only monitor fields changed (`autostart`, `autorestart`, `exitcodes`, `starttime`, `startretries`, `stopsignal`, `stoptime`), live processes keep their pids.
- A new program is added and started when `autostart` is true.

## Privilege drop

When the supervisor is started as root, it can run with fewer privileges.

- A global `user` switches the supervisor itself to that user after the log, pidfile, and socket are created. The socket and pidfile are handed over to that user.
- A per-program `user` switches that program's process before it enters `workingdir` and opens its output files.
- Started as root, the config must set a global `user` or a `user` for every program.
- A program can run as a different user only while the supervisor itself stays root. Use per-program users without a global `user` for that.
- The global `user` cannot change on reload.

```bash
sudo ./taskmasterd configs/user-global.yaml
sudo ./taskmasterctl configs/user-global.yaml status
sudo ./taskmasterctl configs/user-global.yaml shutdown
```

Without root, configs that do not set `user` work as usual.

## Attach and detach

A program with `pty: true` runs on a pseudo-terminal. `attach <name>` or `fg <name>` connects your console to it, and `Ctrl-]` detaches and leaves the process running in the background.

```bash
./taskmasterd configs/attach.yaml
./taskmasterctl configs/attach.yaml attach console
./taskmasterctl configs/attach.yaml attach echo:01
```

Attaching replays the recent output of the process. If `stdout` is a file, the terminal output is also written there. Programs with several instances need an instance name such as `echo:01`. One console can be attached at a time.

## Process states

| State | Meaning |
| --- | --- |
| `STOPPED` | Never started, or stopped by request |
| `STARTING` | Spawned, waiting for `starttime` |
| `RUNNING` | Stayed alive for `starttime` |
| `BACKOFF` | Start failed, waiting to retry |
| `STOPPING` | Stop requested, waiting for exit or `SIGKILL` |
| `EXITED` | Died after a successful start and is not being restarted |
| `FATAL` | Could not be started after `startretries` |

A process that dies during `STARTING` is retried with a growing delay. After a successful `RUNNING` period, restart depends on `autorestart` and `exitcodes`. A manual `stop` does not trigger autorestart. If a process lived less than one second, its automatic restart waits one second in `BACKOFF`.

`stop` sends `stopsignal` to the process group, waits `stoptime`, then sends `SIGKILL`. When a process exits, any descendants left in its process group are killed with `SIGKILL`.

## Logging

Lifecycle events are appended to `logfile`. Each line has a local timestamp, a level, and a message:

```
2026-12-27 11:11:47 INFO started sleeper pid=74295
2026-12-27 11:11:47 ERROR unexpected death flaky before starttime
```

`loglevel` filters events. `debug` adds received commands and signals. `SIGUSR2` reopens the log file.

`syslog: true` copies every logged event to syslog under the `taskmaster` name.

`webhook` receives an HTTP `POST` with a JSON body when a running process dies unexpectedly or when a process enters `FATAL`:

```json
{"event":"unexpected_death","process":"worker","status":137}
```

## Example

```yaml
logfile: taskmaster.log
sockfile: /tmp/taskmaster.sock
pidfile: /tmp/taskmaster.pid
programs:
  sleeper:
    cmd: "/bin/sleep 60"
    numprocs: 1
    umask: "022"
    workingdir: /tmp
    autostart: true
    autorestart: unexpected
    exitcodes: [0, 2]
    startretries: 3
    starttime: 1
    stopsignal: TERM
    stoptime: 10
    stdout: discard
    stderr: discard
    env:
      STARTED_BY: taskmaster
```

## Example configs

- `configs/demo.yaml` — autostart, discard/redirect, short-lived process
- `configs/failstart.yaml` — failed starts, `BACKOFF`, then `FATAL`
- `configs/numprocs.yaml` — four instances of one program
- `configs/manual.yaml` — `autostart: false`, then `start idle`
- `configs/flood.yaml` — large stdout redirected to a file
- `configs/reload-a.yaml` and `configs/reload-b.yaml` — reload that keeps the `keep` pid
- `configs/user-global.yaml` — supervisor drops to `nobody` when started as root
- `configs/user-programs.yaml` — each program runs as its own user when started as root
- `configs/attach.yaml` — attach to a shell and to named instances
- `configs/reporting.yaml` — debug logs, syslog, and webhook alerts on port 8080
- `configs/full.yaml` — daemon, privilege drop, attach, and reporting together when started as root

Reload check:

1. Copy `configs/reload-a.yaml` to a working file.
2. Start the supervisor on that working file.
3. Replace the working file with `configs/reload-b.yaml`.
4. Send `SIGHUP` or run `reload`.
5. Confirm that `keep` still has the same pid, `change` was restarted, and `added` appeared.

## Testing

Manual checks for each feature are described in [docs/en/testing.md](docs/en/testing.md).
