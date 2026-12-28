# How Taskmaster works

Taskmaster is a job-control supervisor inspired by Supervisor. It reads a YAML file, starts the programs listed there as child processes, watches whether they stay alive, and applies restart or stop policies. A human controls it through a local shell or, in daemon mode, through `taskmasterctl` over a UNIX socket.

This document describes how the implementation works: the supervisor, control shell, reload, daemon, and client.

## 1. What the project does

At a high level Taskmaster:

1. Loads and validates a configuration file.
2. Spawns child processes for programs with `autostart: true`.
3. Tracks each process as alive or dead by reaping `SIGCHLD`.
4. Moves a process from `STARTING` to `RUNNING` only after `starttime`.
5. Restarts, backs off, or gives up according to `autorestart`, `exitcodes`, and `startretries`.
6. Stops a process with `stopsignal`, then `SIGKILL` after `stoptime`.
7. Reloads the config on `SIGHUP` or `reload` without restarting unchanged programs.
8. Writes lifecycle events to a local log file.

```mermaid
flowchart LR
  User[User] --> TaskmasterBin["taskmaster"]
  User --> ClientBin["taskmasterctl"]
  ClientBin --> Socket[UnixSocket]
  Socket --> DaemonBin["taskmasterd"]
  TaskmasterBin --> Shell[ControlShell]
  Shell --> CommandAPI[executeCommand]
  Socket --> CommandAPI
  CommandAPI --> Core[Supervisor]
  Core --> Children[ChildProcesses]
  Core --> LogFile[taskmaster.log]
  ConfigFile[YAMLConfig] --> Core
```

## 2. Binaries

`make` builds three programs.

| Binary | Role | Control surface |
| --- | --- | --- |
| `taskmaster` | Foreground supervisor | Built-in readline shell on stdin |
| `taskmasterd` | Daemon supervisor | UNIX domain socket |
| `taskmasterctl` | Client for the daemon | One-shot commands or interactive readline shell |

`taskmaster` and `taskmasterd` load the same config, create a `Logger` and a `Supervisor`, then enter different event loops. `taskmasterctl` reads the config only to find `sockfile`, then talks to a running daemon.

```mermaid
flowchart TB
  Make[make] --> Taskmaster["./taskmaster config.yaml"]
  Make --> Taskmasterd["./taskmasterd config.yaml"]
  Make --> Taskmasterctl["./taskmasterctl config.yaml"]
  Taskmaster --> Load[loadConfig]
  Taskmasterd --> Load
  Load --> Logger[Logger]
  Logger --> Supervisor[Supervisor]
  Supervisor --> ForegroundLoop[run with Shell]
  Supervisor --> DaemonLoop[Daemon poll loop]
  Taskmasterctl --> ClientSock[connect sockfile]
  ClientSock --> DaemonLoop
```

### 2.1 Foreground mode: `taskmaster`

```bash
./taskmaster configs/demo.yaml
```

Startup sequence:

1. `loadConfig()` parses YAML.
2. `Logger` opens `logfile` in append mode.
3. `Supervisor::run()` installs signal handlers, ignores `SIGINT`, starts autostart programs, and opens the shell.
4. The loop polls the signal pipe and stdin every 200 ms.
5. On shutdown it stops every child, then exits.

The process stays in the foreground. `Ctrl-C` does not stop it, because `SIGINT` is ignored after `prepare()`. Stop it with `shutdown`, `quit`, `exit`, or `SIGTERM`.

### 2.2 Daemon mode: `taskmasterd`

```bash
./taskmasterd configs/demo.yaml
./taskmasterd -n configs/demo.yaml
```

Startup sequence:

1. Load config, open the log, and lock `pidfile` while still attached to the terminal, so startup errors remain visible. A second `taskmasterd` using the same `pidfile` or `sockfile` refuses to start.
2. Unless `-n` is given, double-fork, `setsid()`, and redirect stdin/stdout/stderr to `/dev/null`.
3. Write the daemon pid to `pidfile` (default `/tmp/taskmaster.pid`).
4. Bind a UNIX stream socket at `sockfile` (default `/tmp/taskmaster.sock`, mode `0660`).
5. `Supervisor::prepare()` starts autostart programs.
6. The daemon loop polls the signal pipe, the listen socket, and connected clients.

`-n` skips daemonize and keeps `taskmasterd` in the foreground. The socket, pidfile, and `taskmasterctl` still work the same way.

A client sends one command per line. The daemon answers with the command output and a terminator line `<<END>>`.

### 2.3 Client: `taskmasterctl`

```bash
./taskmasterd configs/demo.yaml
./taskmasterctl configs/demo.yaml status
./taskmasterctl configs/demo.yaml
```

If the first argument is not a command name, it is treated as a config path. The client loads that file and connects to its `sockfile`. Without a config path, it uses `/tmp/taskmaster.sock`.

If more arguments follow, they are joined into one command and sent once. Otherwise the client opens an interactive `taskmasterctl>` shell with readline, history, and command completion. `Ctrl-D` closes the client and leaves the daemon running.

The client retries the connection for up to two seconds, so it can start immediately after `taskmasterd`.

## 3. Source layout

```
includes/          public headers
src/main.cpp       foreground entry point
src/main_daemon.cpp daemon entry point
src/main_ctl.cpp   client entry point
src/config/        YAML loader and validation
src/core/          spawn, supervisor, pty, privileges, command API
src/log/           logger, syslog, webhook
src/shell/         readline control shell, raw console
src/ipc/           daemon, client, pidfile, UNIX socket
configs/           example configuration files
docs/              architecture documentation
```

Shared core objects are linked into `taskmaster` and `taskmasterd`. The shell is linked only into `taskmaster`. The daemon code is linked only into `taskmasterd`. The client links `Config`, `Console`, and its own socket code.

```mermaid
flowchart TB
  subgraph foreground [taskmaster]
    Main[main.cpp]
    ShellCpp[Shell.cpp]
    ShellLoop[SupervisorShell.cpp]
  end
  subgraph daemon [taskmasterd]
    MainD[main_daemon.cpp]
    DaemonCpp[Daemon.cpp]
  end
  subgraph client [taskmasterctl]
    MainC[main_ctl.cpp]
    ClientCpp[Client.cpp]
  end
  subgraph shared [shared core]
    ConfigCpp[Config.cpp]
    ProcessCpp[Process.cpp]
    PrivCpp[Privileges.cpp]
    SupervisorCpp[Supervisor.cpp]
    CommandCpp[Command.cpp]
    LoggerCpp[Logger.cpp]
  end
  Main --> ShellLoop
  ShellLoop --> ShellCpp
  ShellCpp --> CommandCpp
  MainD --> DaemonCpp
  DaemonCpp --> CommandCpp
  MainC --> ClientCpp
  MainC --> ConfigCpp
  ClientCpp --> DaemonSock[UnixSocket]
  DaemonSock --> DaemonCpp
  CommandCpp --> SupervisorCpp
  SupervisorCpp --> ProcessCpp
  SupervisorCpp --> PrivCpp
  ProcessCpp --> PrivCpp
  SupervisorCpp --> ConfigCpp
  SupervisorCpp --> LoggerCpp
```

## 4. Configuration

The config format is YAML. A file must contain a non-empty `programs` map. Global keys are optional.

### 4.1 Global keys

| Key | Default | Meaning |
| --- | --- | --- |
| `logfile` | `taskmaster.log` | Supervisor event log |
| `loglevel` | `info` | `debug`, `info`, `warn`, or `error` |
| `syslog` | `false` | Also send log events to syslog |
| `webhook` | unset | `http://` URL for failure alerts |
| `sockfile` | `/tmp/taskmaster.sock` | UNIX socket used by `taskmasterd` |
| `pidfile` | `/tmp/taskmaster.pid` | Daemon pid file |
| `user` | unset | User the supervisor switches to on launch |

### 4.2 Program keys

| Key | Default | Meaning |
| --- | --- | --- |
| `cmd` | required | Command line, split into argv without a shell |
| `numprocs` | `1` | How many copies to keep |
| `autostart` | `true` | Start when Taskmaster starts |
| `autorestart` | `unexpected` | `always`, `never`, or `unexpected` |
| `exitcodes` | `0` | Exit codes treated as expected |
| `starttime` | `1` | Seconds alive before the start is successful |
| `startretries` | `3` | Failed start attempts before `FATAL` |
| `stopsignal` | `TERM` | Signal used for a graceful stop |
| `stoptime` | `10` | Seconds to wait before `SIGKILL` |
| `stdout` / `stderr` | discard | File path, or `discard` / `/dev/null` / empty |
| `env` | empty | Extra environment variables |
| `workingdir` | empty | Directory to `chdir` into before exec |
| `user` | unset | User the child process switches to |
| `umask` | unset | Octal umask, preferably quoted as `"022"` |
| `pty` | `false` | Run the program on a pseudo-terminal |

`cmd` is **not** run through `/bin/sh`. The loader splits the string on spaces, honoring single and double quotes. That is why a command that needs shell syntax must name the shell explicitly.

`autorestart` also accepts `true` as `always` and `false` as `never`.

`stopsignal` accepts a signal number or a standard signal name with or without the `SIG` prefix, such as `TERM`, `SIGTERM`, `HUP`, or `ALRM`.

If `numprocs` is 1, the instance name is the program name. If `numprocs` is greater than 1, instances are named `program:00`, `program:01`, and so on.

Unknown keys are treated as errors. An invalid config at launch aborts startup. An invalid config on reload is rejected as a whole: running processes stay as they are.

Example:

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

## 5. Process spawn

Each supervised instance is a direct child of Taskmaster. The parent always knows the pid, so `waitpid()` can report death accurately.

```mermaid
sequenceDiagram
  participant Sup as Supervisor
  participant Child as Child
  participant OS as Kernel
  Sup->>OS: fork
  OS-->>Child: pid 0
  Child->>Child: setpgid 0 0
  Child->>Child: restore default signals
  Child->>Child: switch to program user
  Child->>Child: chdir workingdir
  Child->>Child: umask
  Child->>Child: setenv
  Child->>Child: redirect stdout and stderr
  Child->>Child: close fds 3 to 255
  Child->>OS: execvp argv
  OS-->>Sup: child pid
  Sup->>OS: setpgid child child
```

Child setup, in order:

1. Become leader of a new process group. Stop and kill signals are later sent to the whole group (`kill(-pid, signo)`), so descendants started by the child are included.
2. Restore default handlers for `SIGCHLD`, `SIGINT`, `SIGTERM`, `SIGHUP`, `SIGQUIT`, `SIGPIPE`, `SIGUSR1`, `SIGUSR2`.
3. Switch to the program `user` when set, then apply `workingdir`, `umask`, and `env`.
4. Connect stdin to `/dev/null`. Redirect stdout and stderr to a file opened with append, or to `/dev/null` when discarded. Direct redirection keeps a flood of output from filling a pipe and blocking the child.
5. Close inherited descriptors from 3 to 255.
6. `execvp()`. If exec fails, the child exits with status 127, which the supervisor treats as a failed start if it happens before `starttime`.

The parent also calls `setpgid(pid, pid)` to close the race between fork and the child's own `setpgid`.

### 5.1 Privilege drop

`src/core/Privileges.cpp` switches a process to another user with `initgroups()`, `setgid()`, and `setuid()`, in that order. It then checks that root cannot be regained and updates `HOME`, `USER`, and `LOGNAME`.

- A global `user` is applied in `Supervisor::prepare()`, after the log, pidfile, and socket exist and before any child starts. `taskmasterd` gives the socket and pidfile to that user.
- A per-program `user` is applied in the child before `chdir` and output redirection, so those steps use the child's permissions.
- When started as root, the config needs a global `user` or a `user` on every program.
- A program user can differ from the supervisor's user only while the supervisor runs as root.
- These rules are checked at launch and again on reload.

```mermaid
flowchart TD
  Launch[Started as root] --> Global{global user set?}
  Global -->|yes| Drop[supervisor switches to global user]
  Drop --> Same[children run as that user]
  Global -->|no| Each{every program has user?}
  Each -->|no| Refuse[refuse to start]
  Each -->|yes| Root[supervisor stays root]
  Root --> Child[each child switches to its own user]
```

### 5.2 Pseudo-terminal processes

With `pty: true`, the parent opens a pseudo-terminal pair before `fork`. The child calls `setsid()`, takes the slave side as its controlling terminal, and uses it for stdin, stdout, and stderr. The supervisor keeps the master side, polls it in the event loop, writes the output to the `stdout` file when one is set, and keeps the last 64 KiB as scrollback. `stderr` shares the same terminal in this mode.

```mermaid
flowchart LR
  Console[UserConsole] -->|input| Sup[Supervisor]
  Sup -->|write| Master[PtyMaster]
  Master --> Slave[PtySlave]
  Slave --> Child[ChildProcess]
  Child --> Slave
  Master -->|read| Sup
  Sup --> Out[stdout file]
  Sup --> Back[scrollback]
  Sup -->|output while attached| Console
```

## 6. Process states

Every instance is always in one of these states:

| State | Meaning |
| --- | --- |
| `STOPPED` | Never started, or stopped by request |
| `STARTING` | Spawned, waiting for `starttime` |
| `RUNNING` | Stayed alive for `starttime` |
| `BACKOFF` | Start failed; waiting to retry |
| `STOPPING` | Stop requested; waiting for exit or `SIGKILL` |
| `EXITED` | Died after a successful start, and is not being restarted |
| `FATAL` | Could not be started after `startretries` |

```mermaid
stateDiagram-v2
  [*] --> STOPPED
  STOPPED --> STARTING: start or autostart
  STARTING --> RUNNING: alive for starttime
  STARTING --> BACKOFF: died before starttime
  BACKOFF --> STARTING: retries left
  BACKOFF --> FATAL: retries exhausted
  RUNNING --> EXITED: process died
  EXITED --> STARTING: autorestart
  EXITED --> BACKOFF: exited within one second
  RUNNING --> STOPPING: stop request
  STARTING --> STOPPING: stop request
  STOPPING --> STOPPED: process exited
  FATAL --> STARTING: manual start
  BACKOFF --> STOPPED: stop request
```

`status` prints the instance name, state, and, when the process is alive, pid and uptime.

## 7. Start, backoff, and restart

### 7.1 Successful start

After `fork`/`exec`, the instance is `STARTING`. If it is still alive when `starttime` seconds have passed, it becomes `RUNNING` and the retry counter is cleared.

If `starttime` is `0`, the instance becomes `RUNNING` immediately after a successful spawn.

### 7.2 Failed start

If the process dies while still `STARTING`, even with an expected exit code, the start failed. The instance enters `BACKOFF`:

- the retry counter increases by 1
- the next attempt is delayed by that many seconds (`1`, then `2`, then `3`, ...)

On each supervisor tick, a `BACKOFF` instance is retried when the delay has elapsed. If the retry counter is already greater than `startretries`, the instance becomes `FATAL` and stays there until a manual `start`.

With the default `startretries: 3`, Taskmaster allows the original start plus retries, and gives up once the counter exceeds 3.

A `fork` failure follows the same backoff path.

### 7.3 Death after `RUNNING`

When a `RUNNING` process exits, the instance becomes `EXITED`. Autorestart then depends on policy:

| `autorestart` | Action |
| --- | --- |
| `never` | Stay `EXITED` |
| `always` | Start again immediately |
| `unexpected` | Start again only if the exit code is not in `exitcodes` |

A death caused by a signal is stored as `128 + signal`. That value is usually not in `exitcodes`, so `unexpected` restarts it.

A manual stop sets `stop_requested`. That exit becomes `STOPPED` and does not autorestart.

Autorestart after a successful `RUNNING` period is independent of `startretries`. `startretries` only limits failed starts. If a process lived less than one second, its automatic restart waits one second in `BACKOFF`.

When a process exits, any descendants left in its process group are killed with `SIGKILL`.

```mermaid
flowchart TD
  Die[Child died] --> StopReq{stop requested or shutting down?}
  StopReq -->|yes| Stopped[STOPPED]
  StopReq -->|no| Starting{was STARTING?}
  Starting -->|yes| Backoff[BACKOFF]
  Backoff --> RetryCheck{retries greater than startretries?}
  RetryCheck -->|yes| Fatal[FATAL]
  RetryCheck -->|no| Wait[wait retries seconds]
  Wait --> StartingAgain[STARTING]
  Starting -->|no| Exited[EXITED]
  Exited --> Policy{autorestart}
  Policy -->|never| Stay[stay EXITED]
  Policy -->|always| Restart[STARTING]
  Policy -->|unexpected| Expected{exit code in exitcodes?}
  Expected -->|yes| Stay
  Expected -->|no| Restart
```

## 8. Stop and kill

`stop`, reload removal, and supervisor shutdown all use the same stop path.

1. Mark `stop_requested`.
2. If the process is already dead, set `STOPPED`.
3. Otherwise set `STOPPING`, record `kill_at = now + stoptime`, and send `stopsignal` to the process group.
4. If `stoptime` is `0`, also send `SIGKILL` immediately.
5. On later ticks, if the process is still alive after `stoptime`, send `SIGKILL` to the group and retry that kill every second until reap succeeds.

The shell `stop` command waits until the selected pids are gone before returning. Shutdown does the same for every child.

```mermaid
sequenceDiagram
  participant User as UserOrReload
  participant Sup as Supervisor
  participant Group as ProcessGroup
  User->>Sup: stop name
  Sup->>Group: stopsignal
  alt exits in time
    Group-->>Sup: SIGCHLD
    Sup->>Sup: STOPPED
  else still alive after stoptime
    Sup->>Group: SIGKILL
    Group-->>Sup: SIGCHLD
    Sup->>Sup: STOPPED
  end
```

## 9. Event loop and signals

Signal handlers do not run supervisor logic. They write the signal number into a non-blocking self-pipe. The main loop `poll()`s that pipe and then handles the signal in normal context.

Handled signals:

| Signal | Effect |
| --- | --- |
| `SIGCHLD` | Reap children and apply exit policy |
| `SIGHUP` | Reload the configuration file |
| `SIGTERM` | Request shutdown |
| `SIGUSR2` | Reopen the log file |
| `SIGINT` | Ignored after startup, so `Ctrl-C` does not kill the supervisor |

Each loop iteration also runs `tick()`:

1. `drainPtys()` reads pending pseudo-terminal output, then `reapChildren()` with `waitpid(-1, WNOHANG)`
2. promote `STARTING` to `RUNNING` when `starttime` has elapsed
3. retry or fail `BACKOFF` instances
4. send `SIGKILL` to overdue `STOPPING` instances
5. drop instances marked for removal after reload
6. spawn programs that were waiting for those removals

The poll timeout is 200 ms, so start, backoff, and stop timers stay accurate without a dedicated timer thread.

```mermaid
flowchart TD
  Poll[poll 200ms] --> Signals{signal pipe ready?}
  Signals -->|yes| Drain[drainSignals]
  Poll --> Input{stdin or socket ready?}
  Input -->|yes| Command[executeCommand]
  Drain --> Tick[tick]
  Command --> Tick
  Tick --> Reap[reapChildren]
  Reap --> StartWin[updateStartStates]
  StartWin --> Backoff[updateBackoff]
  Backoff --> Stopping[updateStopping]
  Stopping --> Cleanup[cleanupRemoved]
  Cleanup --> Pending[applyPendingAdds]
  Pending --> Poll
```

The foreground loop also watches stdin for shell input. The daemon loop watches the listen socket and every connected client.

## 10. Configuration reload

Reload happens on `SIGHUP` or the `reload` command. The same config path given at launch is read again.

Reload rules:

1. Parse and validate the new file, including the privilege rules. A changed global `user` is rejected. On error, keep the current runtime state.
2. For each existing program:
   - missing from the new config: stop its instances and remove them
   - spawn fields changed: stop, then start the new definition if the program was active or `autostart` is true
   - only monitor fields changed: copy the new policy onto live instances and keep their pids
3. For each new program: register its instances and start them if `autostart` is true
4. Unchanged programs keep their current pids

Spawn fields, which force a restart of that program:

- `cmd`
- `numprocs`
- `env`
- `workingdir`
- `user`
- `umask`
- `pty`
- `stdout` / `stderr`

Monitor fields, which do not kill a live process:

- `autostart`
- `autorestart`
- `exitcodes`
- `starttime`
- `startretries`
- `stopsignal`
- `stoptime`

If a program must be replaced, old instances are stopped first. New instances are spawned only after the old ones have been reaped. That avoids two generations of the same program running at once.

```mermaid
flowchart TD
  Reload[SIGHUP or reload] --> Parse{new config valid?}
  Parse -->|no| Keep[keep current processes]
  Parse -->|yes| Each[for each old program]
  Each --> Missing{still present?}
  Missing -->|no| Remove[stop and remove]
  Missing -->|yes| SpawnDiff{spawn fields changed?}
  SpawnDiff -->|yes| Replace[stop old then start new]
  SpawnDiff -->|no| Update[update policy keep pid]
  Each --> Added[start newly added programs]
```

## 11. Control commands

Local shell input, `taskmasterctl` input, and raw socket input all go through `executeCommand()`. The command language is the same in every mode.

| Command | Behavior |
| --- | --- |
| `status [name...]` | Show all instances, or those matching a program or instance name |
| `start <name\|all>` | Start stopped, exited, or fatal instances; reset the retry counter |
| `stop <name\|all>` | Gracefully stop matching instances and wait until they are gone |
| `restart <name\|all>` | `stop` followed by `start` |
| `attach <name>` / `fg <name>` | Connect the console to one running pty process |
| `reload` | Reload the config file |
| `shutdown` / `quit` / `exit` | Stop Taskmaster and every child |
| `help [command]` | List commands or describe one command |

A target matches:

- `all`
- an instance name such as `worker:00`
- a program name such as `worker`, which selects every instance of that program

The foreground shell adds readline editing, history, and completion. The first word completes command names. Later words complete `all`, program names, and instance names.

If stdin is not a terminal, the shell reads plain lines. That makes it possible to pipe commands:

```bash
printf 'status\nshutdown\n' | ./taskmaster configs/demo.yaml
```

EOF on stdin shuts the foreground supervisor down.

### 11.1 Attach and detach

`attach` puts the user's terminal in raw mode, replays the scrollback, and then forwards bytes in both directions. `Ctrl-]` detaches, restores the terminal, and returns to the shell prompt. The process keeps running. If the process exits while attached, the session ends on its own.

Only one console can be attached at a time. A name that matches several instances is rejected with the list of instance names.

Over the socket, `taskmasterd` answers a successful `attach` with the line `<<ATTACH>>` and then streams raw bytes. `taskmasterctl` ends the session by closing its side of the connection and reconnects for the next command.

```mermaid
sequenceDiagram
  participant User as User
  participant Ctl as taskmasterctl
  participant D as taskmasterd
  participant P as PtyProcess
  User->>Ctl: attach console
  Ctl->>D: attach console
  D-->>Ctl: ATTACH marker and scrollback
  User->>Ctl: keystrokes
  Ctl->>D: raw bytes
  D->>P: write to pty
  P-->>D: output
  D-->>Ctl: raw bytes
  User->>Ctl: Ctrl-]
  Ctl->>D: close connection
  D->>D: detach
```

## 12. Daemon IPC protocol

`taskmasterd` speaks a simple line protocol on a UNIX stream socket.

Request: one command line, terminated by `\n`.

Response:

```
<command output>
<<END>>
```

The terminator lets a client know the reply is complete even when the output contains several lines.

The daemon accepts multiple clients. Each client has a read buffer, so a command may arrive in several `read()` calls. After `shutdown`, the supervisor loop ends, clients are closed, children are stopped, and the socket and pidfile are unlinked.

```mermaid
sequenceDiagram
  participant Client as taskmasterctl
  participant Daemon as taskmasterd
  participant API as executeCommand
  participant Sup as Supervisor
  Client->>Daemon: status\n
  Daemon->>API: status
  API->>Sup: statusText
  Sup-->>API: table
  API-->>Daemon: table
  Daemon-->>Client: table plus END marker
```

Default runtime files:

- socket: `/tmp/taskmaster.sock`
- pidfile: `/tmp/taskmaster.pid`

Both paths can be overridden in the YAML file.

A typical session:

```bash
./taskmasterd configs/demo.yaml
./taskmasterctl configs/demo.yaml status
./taskmasterctl configs/demo.yaml restart sleeper
./taskmasterctl configs/demo.yaml shutdown
```

## 13. Logging

The logger appends to `logfile`. Each line has a local timestamp, a level, and a message:

```
2026-12-27 11:11:47 INFO started sleeper pid=74295
2026-12-27 11:11:47 ERROR unexpected death flaky before starttime
```

Logged events include config load, start, `RUNNING`, unexpected death, `BACKOFF`, retry, `FATAL`, stop, `SIGKILL`, reload, reload failure, shutdown, and final stop.

The file is flushed after every write so a crash still leaves a usable trail.

`loglevel` selects the minimum level: `debug`, `info`, `warn`, or `error`. `debug` adds received commands and signals. `BACKOFF` and the delayed `SIGKILL` are logged as `WARN`. A reload applies a new `loglevel`.

`SIGUSR2` reopens `logfile`. If the new file cannot be opened, the old one stays in use.

`syslog: true` also sends each event to syslog with the `taskmaster` identifier and the `daemon` facility.

`webhook` sends an HTTP `POST` with a JSON body on an unexpected death after `RUNNING` and on `FATAL`. The request runs in a short-lived child process with a 5 second limit, so a slow receiver does not block the supervisor.

```json
{"event":"fatal","process":"flaky","status":1}
```

```mermaid
flowchart LR
  Event[SupervisorEvent] --> Level{level enabled?}
  Level -->|yes| File[logfile]
  Level -->|yes| Syslog[syslog if enabled]
  Failure[unexpected death or FATAL] --> Hook[HTTP POST to webhook]
```

## 14. Example configs

The `configs/` directory contains ready-made files:

| File | What it demonstrates |
| --- | --- |
| `configs/demo.yaml` | Autostart, discard/redirect, expected short-lived process |
| `configs/failstart.yaml` | Immediate exit, `BACKOFF`, then `FATAL` |
| `configs/numprocs.yaml` | Four instances of one program |
| `configs/manual.yaml` | `autostart: false`, then `start idle` |
| `configs/flood.yaml` | Large stdout redirected to a file |
| `configs/reload-a.yaml` / `reload-b.yaml` | Reload that keeps the `keep` pid |
| `configs/user-global.yaml` | Supervisor drops to `nobody` when started as root |
| `configs/user-programs.yaml` | Each program runs as its own user when started as root |
| `configs/attach.yaml` | Attach to a shell and to named instances |
| `configs/reporting.yaml` | Debug logs, syslog, and webhook alerts |
| `configs/full.yaml` | Daemon, privilege drop, attach, and reporting together |

Reload check:

1. Copy `configs/reload-a.yaml` to a working file.
2. Start Taskmaster on that working file.
3. Replace the working file with `configs/reload-b.yaml`.
4. Send `SIGHUP`.
5. Confirm that `keep` still has the same pid, `change` was restarted, and `added` appeared.
