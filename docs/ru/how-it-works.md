# Как работает Taskmaster

Taskmaster — supervisor процессов, вдохновлённый Supervisor. Он читает YAML-файл, запускает перечисленные программы как дочерние процессы, следит, живы ли они, и применяет политики перезапуска и остановки. Управлять им можно через локальный shell или, в режиме демона, через `taskmasterctl` и UNIX-сокет.

Документ описывает, как устроена реализация: supervisor, control shell, reload, демон и клиент.

## 1. Что делает проект

На верхнем уровне Taskmaster:

1. Загружает и проверяет конфигурационный файл.
2. Запускает дочерние процессы для программ с `autostart: true`.
3. Отслеживает, жив процесс или мёртв, через reap по `SIGCHLD`.
4. Переводит процесс из `STARTING` в `RUNNING` только после `starttime`.
5. Перезапускает, ждёт или сдаётся по `autorestart`, `exitcodes` и `startretries`.
6. Останавливает процесс сигналом `stopsignal`, затем `SIGKILL` после `stoptime`.
7. Перечитывает конфиг по `SIGHUP` или команде `reload`, не перезапуская неизменённые программы.
8. Пишет события жизненного цикла в локальный лог.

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

## 2. Бинарники

`make` собирает три программы.

| Бинарник | Роль | Управление |
| --- | --- | --- |
| `taskmaster` | Foreground supervisor | Встроенный readline shell на stdin |
| `taskmasterd` | Supervisor-демон | UNIX domain socket |
| `taskmasterctl` | Клиент демона | One-shot команды или интерактивный readline shell |

`taskmaster` и `taskmasterd` загружают один и тот же конфиг, создают `Logger` и `Supervisor`, затем входят в разные циклы событий. `taskmasterctl` читает конфиг только чтобы узнать `sockfile`, после чего говорит с уже запущенным демоном.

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

### 2.1 Foreground-режим: `taskmaster`

```bash
./taskmaster configs/demo.yaml
```

Последовательность запуска:

1. `loadConfig()` разбирает YAML.
2. `Logger` открывает `logfile` в режиме append.
3. `Supervisor::run()` ставит обработчики сигналов, игнорирует `SIGINT`, запускает autostart-программы и открывает shell.
4. Цикл каждые 200 мс опрашивает signal pipe и stdin.
5. При остановке он гасит всех детей и выходит.

Процесс остаётся на переднем плане. `Ctrl-C` его не останавливает, потому что после `prepare()` сигнал `SIGINT` игнорируется. Остановка: `shutdown`, `quit`, `exit` или `SIGTERM`.

### 2.2 Режим демона: `taskmasterd`

```bash
./taskmasterd configs/demo.yaml
./taskmasterd -n configs/demo.yaml
```

Последовательность запуска:

1. Конфиг загружается, лог открывается и `pidfile` блокируется ещё до daemonize, чтобы ошибки старта были видны в терминале. Второй `taskmasterd` с тем же `pidfile` или `sockfile` не запустится.
2. Если нет флага `-n`: double-fork, `setsid()`, stdin/stdout/stderr перенаправляются в `/dev/null`.
3. Pid демона пишется в `pidfile` (по умолчанию `/tmp/taskmaster.pid`).
4. Создаётся UNIX stream socket по пути `sockfile` (по умолчанию `/tmp/taskmaster.sock`, права `0660`).
5. `Supervisor::prepare()` запускает autostart-программы.
6. Цикл демона опрашивает signal pipe, listen-сокет и подключённых клиентов.

`-n` пропускает daemonize и оставляет `taskmasterd` на переднем плане. Сокет, pidfile и `taskmasterctl` работают так же.

Клиент отправляет одну команду на строку. Демон отвечает выводом команды и строкой-терминатором `<<END>>`.

### 2.3 Клиент: `taskmasterctl`

```bash
./taskmasterd configs/demo.yaml
./taskmasterctl configs/demo.yaml status
./taskmasterctl configs/demo.yaml
```

Если первый аргумент не имя команды, он считается путём к конфигу. Клиент загружает этот файл и подключается к его `sockfile`. Без пути к конфигу используется `/tmp/taskmaster.sock`.

Если дальше есть аргументы, они склеиваются в одну команду и отправляются один раз. Иначе клиент открывает интерактивный shell `taskmasterctl>` с readline, history и completion команд. `Ctrl-D` закрывает клиент и оставляет демон работать.

Клиент повторяет попытки соединения до двух секунд, поэтому его можно запускать сразу после `taskmasterd`.

## 3. Структура исходников

```
includes/          публичные заголовки
src/main.cpp       точка входа foreground
src/main_daemon.cpp точка входа демона
src/main_ctl.cpp   точка входа клиента
src/config/        загрузка и проверка YAML
src/core/          spawn, supervisor, pty, привилегии, command API
src/log/           логгер, syslog, webhook
src/shell/         readline control shell, raw-консоль
src/ipc/           демон, клиент, pidfile, UNIX socket
configs/           примеры конфигурации
docs/              документация по архитектуре
```

Общее ядро линкуется в `taskmaster` и `taskmasterd`. Shell линкуется только в `taskmaster`. Код демона линкуется только в `taskmasterd`. Клиент линкует `Config`, `Console` и свой код сокета.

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

## 4. Конфигурация

Формат конфига — YAML. В файле обязана быть непустая карта `programs`. Глобальные ключи необязательны.

### 4.1 Глобальные ключи

| Ключ | По умолчанию | Смысл |
| --- | --- | --- |
| `logfile` | `taskmaster.log` | Лог событий supervisor |
| `loglevel` | `info` | `debug`, `info`, `warn` или `error` |
| `syslog` | `false` | Дублировать события лога в syslog |
| `webhook` | не задан | URL `http://` для уведомлений о сбоях |
| `sockfile` | `/tmp/taskmaster.sock` | UNIX-сокет для `taskmasterd` |
| `pidfile` | `/tmp/taskmaster.pid` | Файл с pid демона |
| `user` | не задан | Пользователь, на которого переключается supervisor при запуске |

### 4.2 Ключи программы

| Ключ | По умолчанию | Смысл |
| --- | --- | --- |
| `cmd` | обязателен | Командная строка, режется в argv без shell |
| `numprocs` | `1` | Сколько копий держать |
| `autostart` | `true` | Запускать при старте Taskmaster |
| `autorestart` | `unexpected` | `always`, `never` или `unexpected` |
| `exitcodes` | `0` | Коды выхода, которые считаются ожидаемыми |
| `starttime` | `1` | Сколько секунд процесс должен прожить, чтобы старт считался успешным |
| `startretries` | `3` | Сколько неудачных стартов допускается до `FATAL` |
| `stopsignal` | `TERM` | Сигнал мягкой остановки |
| `stoptime` | `10` | Сколько секунд ждать до `SIGKILL` |
| `stdout` / `stderr` | discard | Путь к файлу либо `discard` / `/dev/null` / пустое значение |
| `env` | пусто | Дополнительные переменные окружения |
| `workingdir` | пусто | Каталог для `chdir` перед exec |
| `user` | не задан | Пользователь, на которого переключается дочерний процесс |
| `umask` | не задан | Восьмеричный umask, лучше в кавычках: `"022"` |
| `pty` | `false` | Запускать программу в псевдотерминале |

`cmd` **не** запускается через `/bin/sh`. Загрузчик режет строку по пробелам, учитывая одинарные и двойные кавычки. Поэтому команде с синтаксисом shell нужно явно указать shell.

`autorestart` также принимает `true` как `always` и `false` как `never`.

`stopsignal` принимает номер сигнала или стандартное имя с префиксом `SIG` либо без него, например `TERM`, `SIGTERM`, `HUP` или `ALRM`.

Если `numprocs` равен 1, имя инстанса совпадает с именем программы. Если `numprocs` больше 1, инстансы называются `program:00`, `program:01` и так далее.

Неизвестные ключи считаются ошибкой. Невалидный конфиг при запуске останавливает старт. Невалидный конфиг при reload отвергается целиком: уже запущенные процессы остаются как есть.

Пример:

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

## 5. Запуск процесса

Каждый supervised-инстанс — прямой потомок Taskmaster. Родитель всегда знает pid, поэтому `waitpid()` точно сообщает о смерти.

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

Настройка ребёнка по порядку:

1. Стать лидером новой process group. Сигналы остановки и убийства потом отправляются всей группе (`kill(-pid, signo)`), поэтому потомки ребёнка тоже получают сигнал.
2. Вернуть обработчики по умолчанию для `SIGCHLD`, `SIGINT`, `SIGTERM`, `SIGHUP`, `SIGQUIT`, `SIGPIPE`, `SIGUSR1`, `SIGUSR2`.
3. Переключиться на `user` программы, если он задан, затем применить `workingdir`, `umask` и `env`.
4. Подключить stdin к `/dev/null`. Перенаправить stdout и stderr в файл с append либо в `/dev/null`, если вывод отбрасывается. Прямой redirect не даёт большому потоку вывода заполнить pipe и заблокировать ребёнка.
5. Закрыть унаследованные дескрипторы с 3 по 255.
6. Вызвать `execvp()`. Если exec не удался, ребёнок выходит со статусом 127; если это случилось до `starttime`, supervisor считает старт неудачным.

Родитель тоже вызывает `setpgid(pid, pid)`, чтобы закрыть гонку между fork и `setpgid` в ребёнке.

### 5.1 Сброс привилегий

`src/core/Privileges.cpp` переключает процесс на другого пользователя вызовами `initgroups()`, `setgid()` и `setuid()` именно в этом порядке. Затем проверяет, что права root нельзя вернуть, и обновляет `HOME`, `USER` и `LOGNAME`.

- Глобальный `user` применяется в `Supervisor::prepare()`, когда лог, pidfile и сокет уже созданы, но дети ещё не запущены. `taskmasterd` передаёт сокет и pidfile этому пользователю.
- `user` программы применяется в ребёнке до `chdir` и перенаправления вывода, поэтому эти шаги выполняются с правами ребёнка.
- При запуске от root в конфиге нужен глобальный `user` или `user` у каждой программы.
- Пользователь программы может отличаться от пользователя supervisor, только пока supervisor работает от root.
- Эти правила проверяются при запуске и при каждом reload.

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

### 5.2 Процессы в псевдотерминале

При `pty: true` родитель открывает пару псевдотерминала до `fork`. Ребёнок вызывает `setsid()`, делает slave-сторону своим управляющим терминалом и подключает к ней stdin, stdout и stderr. Supervisor держит master-сторону, опрашивает её в цикле событий, пишет вывод в файл `stdout`, если он задан, и хранит последние 64 КиБ как scrollback. В этом режиме `stderr` идёт в тот же терминал.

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

## 6. Состояния процесса

Каждый инстанс всегда находится в одном из состояний:

| Состояние | Смысл |
| --- | --- |
| `STOPPED` | Ещё не запускался или остановлен по запросу |
| `STARTING` | Запущен, ждёт истечения `starttime` |
| `RUNNING` | Прожил `starttime` |
| `BACKOFF` | Старт не удался, ждёт повторной попытки |
| `STOPPING` | Запрошена остановка, ждёт выхода или `SIGKILL` |
| `EXITED` | Умер после успешного старта и не перезапускается |
| `FATAL` | Не удалось запустить после `startretries` |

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

`status` печатает имя инстанса, состояние и, если процесс жив, pid и uptime.

## 7. Старт, backoff и restart

### 7.1 Успешный старт

После `fork`/`exec` инстанс находится в `STARTING`. Если он всё ещё жив, когда прошло `starttime` секунд, он становится `RUNNING`, а счётчик повторов сбрасывается.

Если `starttime` равен `0`, инстанс становится `RUNNING` сразу после успешного spawn.

### 7.2 Неудачный старт

Если процесс умер, пока ещё был в `STARTING`, даже с ожидаемым кодом выхода, старт считается неудачным. Инстанс переходит в `BACKOFF`:

- счётчик повторов увеличивается на 1
- следующая попытка откладывается на столько же секунд (`1`, затем `2`, затем `3`, ...)

На каждом тике supervisor инстанс в `BACKOFF` повторяет старт, когда задержка истекла. Если счётчик уже больше `startretries`, инстанс становится `FATAL` и остаётся там до ручного `start`.

При значении по умолчанию `startretries: 3` Taskmaster допускает исходный старт плюс повторы и сдаётся, когда счётчик превышает 3.

Ошибка `fork` идёт по тому же пути backoff.

### 7.3 Смерть после `RUNNING`

Когда процесс в `RUNNING` завершается, инстанс становится `EXITED`. Дальше действует политика autorestart:

| `autorestart` | Действие |
| --- | --- |
| `never` | Остаться в `EXITED` |
| `always` | Сразу запустить снова |
| `unexpected` | Запустить снова, только если код выхода не входит в `exitcodes` |

Смерть от сигнала записывается как `128 + signal`. Обычно этого значения нет в `exitcodes`, поэтому `unexpected` перезапускает такой процесс.

Ручная остановка ставит `stop_requested`. Такой выход становится `STOPPED` и не вызывает autorestart.

Autorestart после успешного `RUNNING` не зависит от `startretries`. `startretries` ограничивает только неудачные старты. Если процесс прожил меньше секунды, автоматический перезапуск ждёт одну секунду в `BACKOFF`.

Когда процесс завершается, оставшиеся в его process group потомки убиваются сигналом `SIGKILL`.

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

## 8. Остановка и kill

`stop`, удаление при reload и shutdown supervisor используют один и тот же путь остановки.

1. Поставить `stop_requested`.
2. Если процесс уже мёртв, перевести в `STOPPED`.
3. Иначе перевести в `STOPPING`, запомнить `kill_at = now + stoptime` и отправить `stopsignal` в process group.
4. Если `stoptime` равен `0`, сразу отправить ещё и `SIGKILL`.
5. На следующих тиках, если процесс всё ещё жив после `stoptime`, отправить `SIGKILL` в группу и повторять этот kill раз в секунду, пока reap не удастся.

Команда shell `stop` ждёт, пока выбранные pid исчезнут, и только потом возвращается. Shutdown делает то же самое для всех детей.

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

## 9. Цикл событий и сигналы

Обработчики сигналов не выполняют логику supervisor. Они пишут номер сигнала в неблокирующий self-pipe. Главный цикл делает `poll()` по этой трубе и уже в обычном контексте обрабатывает сигнал.

Обрабатываемые сигналы:

| Сигнал | Эффект |
| --- | --- |
| `SIGCHLD` | Reap детей и применить политику выхода |
| `SIGHUP` | Перечитать конфигурационный файл |
| `SIGTERM` | Запросить shutdown |
| `SIGUSR2` | Переоткрыть файл лога |
| `SIGINT` | После старта игнорируется, чтобы `Ctrl-C` не убивал supervisor |

На каждой итерации цикла также вызывается `tick()`:

1. `drainPtys()` читает накопившийся вывод псевдотерминалов, затем `reapChildren()` через `waitpid(-1, WNOHANG)`
2. перевод `STARTING` в `RUNNING`, когда истёк `starttime`
3. повтор или `FATAL` для инстансов в `BACKOFF`
4. `SIGKILL` просроченным инстансам в `STOPPING`
5. удаление инстансов, помеченных к снятию после reload
6. запуск программ, которые ждали этого удаления

Таймаут poll равен 200 мс, поэтому таймеры старта, backoff и остановки остаются точными без отдельного timer thread.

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

Foreground-цикл также смотрит stdin ради shell. Цикл демона смотрит listen-сокет и каждого подключённого клиента.

## 10. Перезагрузка конфигурации

Reload происходит по `SIGHUP` или команде `reload`. Снова читается тот же путь конфига, который был передан при запуске.

Правила reload:

1. Разобрать и проверить новый файл, включая правила привилегий. Изменение глобального `user` отвергается. При ошибке текущее состояние runtime сохраняется.
2. Для каждой уже существующей программы:
   - если её нет в новом конфиге: остановить инстансы и удалить их
   - если изменились spawn-поля: остановить, затем запустить новое описание, если программа была активна или `autostart` равен true
   - если изменились только monitor-поля: скопировать новую политику на живые инстансы и сохранить их pid
3. Для каждой новой программы: зарегистрировать инстансы и запустить их, если `autostart` равен true
4. Неизменённые программы сохраняют текущие pid

Spawn-поля, из-за которых программа перезапускается:

- `cmd`
- `numprocs`
- `env`
- `workingdir`
- `user`
- `umask`
- `pty`
- `stdout` / `stderr`

Monitor-поля, которые не убивают живой процесс:

- `autostart`
- `autorestart`
- `exitcodes`
- `starttime`
- `startretries`
- `stopsignal`
- `stoptime`

Если программу нужно заменить, сначала останавливаются старые инстансы. Новые запускаются только после reap старых. Так две поколения одной программы не работают одновременно.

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

## 11. Команды управления

Ввод локального shell, ввод `taskmasterctl` и сырой ввод из сокета проходят через `executeCommand()`. Язык команд во всех режимах один и тот же.

| Команда | Поведение |
| --- | --- |
| `status [name...]` | Показать все инстансы или совпавшие с именем программы либо инстанса |
| `start <name\|all>` | Запустить остановленные, exited или fatal инстансы; сбросить счётчик повторов |
| `stop <name\|all>` | Мягко остановить совпавшие инстансы и дождаться их исчезновения |
| `restart <name\|all>` | `stop`, затем `start` |
| `attach <name>` / `fg <name>` | Подключить консоль к одному работающему pty-процессу |
| `reload` | Перечитать конфиг |
| `shutdown` / `quit` / `exit` | Остановить Taskmaster и всех детей |
| `help [command]` | Список команд или описание одной команды |

Цель совпадает с:

- `all`
- именем инстанса, например `worker:00`
- именем программы, например `worker`, что выбирает все инстансы этой программы

Foreground shell добавляет readline: редактирование строки, history и completion. Первое слово дополняет имена команд. Следующие слова дополняют `all`, имена программ и имена инстансов.

Если stdin не терминал, shell читает обычные строки. Поэтому команды можно подать через pipe:

```bash
printf 'status\nshutdown\n' | ./taskmaster configs/demo.yaml
```

EOF на stdin останавливает foreground supervisor.

### 11.1 Attach и detach

`attach` переводит терминал пользователя в raw-режим, показывает scrollback и дальше передаёт байты в обе стороны. `Ctrl-]` отключает консоль, восстанавливает терминал и возвращает приглашение shell. Процесс продолжает работать. Если процесс завершается во время подключения, сессия заканчивается сама.

Одновременно может быть подключена только одна консоль. Имя, которому соответствуют несколько инстансов, отвергается со списком имён инстансов.

Через сокет `taskmasterd` отвечает на успешный `attach` строкой `<<ATTACH>>` и дальше передаёт сырые байты. `taskmasterctl` завершает сессию, закрывая свою сторону соединения, и переподключается для следующей команды.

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

## 12. IPC-протокол демона

`taskmasterd` говорит на простом строковом протоколе через UNIX stream socket.

Запрос: одна строка команды, завершённая `\n`.

Ответ:

```
<вывод команды>
<<END>>
```

Терминатор позволяет клиенту понять, что ответ закончен, даже если вывод занимает несколько строк.

Демон принимает несколько клиентов. У каждого клиента есть буфер чтения, поэтому команда может прийти несколькими вызовами `read()`. После `shutdown` цикл supervisor завершается, клиенты закрываются, дети останавливаются, сокет и pidfile удаляются.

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

Файлы runtime по умолчанию:

- сокет: `/tmp/taskmaster.sock`
- pidfile: `/tmp/taskmaster.pid`

Оба пути можно переопределить в YAML.

Типичная сессия:

```bash
./taskmasterd configs/demo.yaml
./taskmasterctl configs/demo.yaml status
./taskmasterctl configs/demo.yaml restart sleeper
./taskmasterctl configs/demo.yaml shutdown
```

## 13. Логирование

Логгер дописывает события в `logfile`. Каждая строка содержит локальную метку времени, уровень и сообщение:

```
2026-12-27 11:11:47 INFO started sleeper pid=74295
2026-12-27 11:11:47 ERROR unexpected death flaky before starttime
```

В лог попадают загрузка конфига, старт, `RUNNING`, неожиданная смерть, `BACKOFF`, повтор, `FATAL`, остановка, `SIGKILL`, reload, ошибка reload, shutdown и финальный stop.

Файл сбрасывается после каждой записи, поэтому даже при аварии остаётся полезный след.

`loglevel` задаёт минимальный уровень: `debug`, `info`, `warn` или `error`. `debug` добавляет полученные команды и сигналы. `BACKOFF` и отложенный `SIGKILL` пишутся как `WARN`. Новый `loglevel` применяется при reload.

`SIGUSR2` переоткрывает `logfile`. Если новый файл открыть не удалось, остаётся старый.

`syslog: true` дополнительно отправляет каждое событие в syslog с идентификатором `taskmaster` и facility `daemon`.

`webhook` отправляет HTTP `POST` с JSON при неожиданной смерти после `RUNNING` и при `FATAL`. Запрос выполняется в короткоживущем дочернем процессе с лимитом 5 секунд, поэтому медленный получатель не блокирует supervisor.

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

## 14. Примеры конфигов

В каталоге `configs/` лежат готовые файлы:

| Файл | Что показывает |
| --- | --- |
| `configs/demo.yaml` | Autostart, discard/redirect, короткий ожидаемый процесс |
| `configs/failstart.yaml` | Мгновенный выход, `BACKOFF`, затем `FATAL` |
| `configs/numprocs.yaml` | Четыре инстанса одной программы |
| `configs/manual.yaml` | `autostart: false`, затем `start idle` |
| `configs/flood.yaml` | Большой stdout, перенаправленный в файл |
| `configs/reload-a.yaml` / `reload-b.yaml` | Reload, при котором pid `keep` сохраняется |
| `configs/user-global.yaml` | Supervisor переключается на `nobody` при запуске от root |
| `configs/user-programs.yaml` | Каждая программа работает от своего пользователя при запуске от root |
| `configs/attach.yaml` | Подключение к shell и к отдельным инстансам |
| `configs/reporting.yaml` | Отладочные логи, syslog и webhook-уведомления |
| `configs/full.yaml` | Демон, сброс привилегий, attach и уведомления вместе |

Проверка reload:

1. Скопировать `configs/reload-a.yaml` в рабочий файл.
2. Запустить Taskmaster на этом рабочем файле.
3. Заменить рабочий файл содержимым `configs/reload-b.yaml`.
4. Отправить `SIGHUP`.
5. Убедиться, что у `keep` тот же pid, `change` перезапущен, а `added` появился.
