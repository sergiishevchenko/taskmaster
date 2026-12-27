# taskmaster

Job-control supervisor inspired by Supervisor. It starts programs from a YAML config, keeps them alive, and exposes a control shell.

Full architecture notes: [docs/en/how-it-works.md](docs/en/how-it-works.md) and [docs/ru/how-it-works.md](docs/ru/how-it-works.md).

## Build

```bash
make
```

Dependencies: a C++17 compiler, `yaml-cpp`, and `readline`.

## Run

```bash
./taskmaster configs/demo.yaml
```

The process stays in the foreground and opens the `taskmaster>` shell.

Daemon and client:

```bash
./taskmasterd configs/demo.yaml
./taskmasterctl configs/demo.yaml status
./taskmasterctl configs/demo.yaml
```

`taskmasterctl` can also run without a config path and then uses `/tmp/taskmaster.sock`. `Ctrl-D` leaves the daemon running.

## Shell

- `status [name|all]`
- `start <name|all>`
- `stop <name|all>`
- `restart <name|all>`
- `reload`
- `shutdown` / `quit` / `exit`
- `help [command]`

`SIGHUP` reloads the configuration without restarting unchanged programs. `SIGTERM` stops taskmaster.

## Config

Each program can set `cmd`, `numprocs`, `autostart`, `autorestart`, `exitcodes`, `starttime`, `startretries`, `stopsignal`, `stoptime`, `stdout`, `stderr`, `env`, `workingdir`, and `umask`.

`numprocs > 1` creates instances named `program:00`, `program:01`, and so on.

## Example configs

- `configs/demo.yaml` — basic monitoring
- `configs/failstart.yaml` — failed starts, `BACKOFF`, then `FATAL`
- `configs/numprocs.yaml` — four instances
- `configs/manual.yaml` — `autostart: false`
- `configs/flood.yaml` — large stdout redirected to a file
- `configs/reload-a.yaml` and `configs/reload-b.yaml` — reload without changing the `keep` pid

For reload, copy `reload-a.yaml` to a working file, start taskmaster, replace the file with `reload-b.yaml`, then `kill -HUP <pid>`. The `keep` process must keep the same pid.
