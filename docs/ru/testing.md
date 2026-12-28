# Тестирование Taskmaster

Ручные проверки основных возможностей. Каждая проверка использует конфиг из `configs/`.

Сначала соберите проект:

```bash
make
```

В большинстве проверок запускается `taskmasterd`, а управление идёт через `taskmasterctl`. Запускайте их от обычного пользователя, если не указан `sudo`. После каждой проверки останавливайте демон:

```bash
./taskmasterctl shutdown
```

События пишутся в `taskmaster.log` в текущем каталоге.

## 1. Запуск и статус

```bash
./taskmasterd configs/demo.yaml
sleep 2
./taskmasterctl status
```

Ожидается: `sleeper` в состоянии `RUNNING`, с pid и uptime. `hello` в состоянии `EXITED`, а в `/tmp/taskmaster-hello.out` есть `hello-from-taskmaster`.

## 2. Перезапуск после падения

Пока работает `configs/demo.yaml`, убейте процесс `sleeper`:

```bash
kill -9 <pid>
sleep 2
./taskmasterctl status sleeper
```

Ожидается: `sleeper` снова `RUNNING` с новым pid. В логе есть `unexpected death sleeper` и `restarting sleeper`.

## 3. Остановка, запуск и перезапуск

```bash
./taskmasterctl stop sleeper
./taskmasterctl status sleeper
./taskmasterctl start sleeper
./taskmasterctl restart sleeper
./taskmasterctl status sleeper
```

Ожидается: после `stop` состояние `STOPPED`, после `start` процесс снова работает, после `restart` у него новый pid.

## 4. Неудачный старт

```bash
./taskmasterd configs/failstart.yaml
sleep 6
./taskmasterctl status
```

Ожидается: `flaky` в состоянии `FATAL`. В логе перед `entered FATAL flaky` есть `BACKOFF` и `retrying flaky`.

## 5. Несколько инстансов

```bash
./taskmasterd configs/numprocs.yaml
./taskmasterctl status
./taskmasterctl stop worker:01
./taskmasterctl status worker
```

Ожидается: четыре инстанса от `worker:00` до `worker:03`. Остановлен только `worker:01`.

## 6. Ручной запуск

```bash
./taskmasterd configs/manual.yaml
./taskmasterctl status
./taskmasterctl start idle
./taskmasterctl status
```

Ожидается: `idle` сначала `STOPPED`, а после `start idle` становится `RUNNING`.

## 7. Большой вывод

```bash
./taskmasterd configs/flood.yaml
sleep 1
./taskmasterctl status
./taskmasterctl shutdown
ls -lh /tmp/taskmaster-flood.out
rm -f /tmp/taskmaster-flood.out
```

Ожидается: демон продолжает отвечать, а файл вывода растёт. Не оставляйте этот конфиг запущенным: файл растёт очень быстро.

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

Ожидается: у `keep` тот же pid, у `change` новый pid, и появился `added`.

Затем испортите файл и перечитайте его снова:

```bash
echo "programs: [" > /tmp/reload.yaml
./taskmasterctl /tmp/reload.yaml reload
./taskmasterctl /tmp/reload.yaml status
```

Ожидается: `reload failed`, все процессы продолжают работать.

## 9. Окружение, рабочий каталог и umask

Сохраните это в `/tmp/env.yaml`:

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

Ожидается: `hello`, `/tmp` и `0027`.

## 10. Принудительное завершение

Сохраните это в `/tmp/stubborn.yaml`:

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

Ожидается: `stop` завершается примерно через 2 секунды, а в логе есть `killing stubborn ... with SIGKILL`.

## 11. Foreground shell

```bash
./taskmaster configs/demo.yaml
```

Ожидается: появляется приглашение `taskmaster>`. `Tab` дополняет команды и имена процессов, стрелки листают историю, `Ctrl-C` не останавливает supervisor. `shutdown` завершает работу.

## 12. Shell клиента

```bash
./taskmasterd -n configs/demo.yaml
```

В другом терминале:

```bash
./taskmasterctl
```

Ожидается: появляется приглашение `taskmasterctl>`. `Ctrl-D` закрывает клиент, демон продолжает работать.

## 13. Attach и detach

```bash
./taskmasterd configs/attach.yaml
./taskmasterctl attach console
```

Введите `echo hello`, затем нажмите `Ctrl-]`.

Ожидается: shell внутри `console` отвечает, а после `Ctrl-]` выводится `[detached]`. В `status` процесс `console` по-прежнему `RUNNING`. При повторном подключении виден прежний вывод.

```bash
./taskmasterctl attach echo
./taskmasterctl attach echo:01
```

Ожидается: первая команда перечисляет `echo:00` и `echo:01`. Вторая подключается к `echo:01`.

## 14. Логи и уведомления

Запустите приёмник webhook в другом терминале:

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

Ожидается: в `taskmaster.log` есть строки `DEBUG`, а приёмник печатает событие `fatal` для `flaky`. Убейте `worker` через `kill -9`, чтобы получить событие `unexpected_death`.

Syslog:

```bash
journalctl -t taskmaster
```

Переоткрытие лога:

```bash
mv taskmaster.log taskmaster.log.1
kill -USR2 "$(cat /tmp/taskmaster.pid)"
sleep 1
cat taskmaster.log
```

Ожидается: новый `taskmaster.log` начинается с `log file reopened`.

## 15. Сброс привилегий

```bash
sudo ./taskmasterd configs/demo.yaml
```

Ожидается: демон отказывается запускаться, потому что не задан `user`.

```bash
sudo ./taskmasterd configs/user-global.yaml
sleep 1
cat /tmp/taskmaster-whoami.out
ps -o user,pid,cmd -p "$(cat /tmp/taskmaster-user.pid)"
sudo ./taskmasterctl configs/user-global.yaml shutdown
```

Ожидается: и демон, и его процессы работают от `nobody`.

```bash
sudo ./taskmasterd configs/user-programs.yaml
sleep 1
ps -e -o user,pid,cmd | grep -E 'taskmasterd|sleep 60'
sudo ./taskmasterctl configs/user-programs.yaml shutdown
```

Ожидается: демон работает от `root`, `first` от `nobody`, оба инстанса `second` от `daemon`.

## 16. Невалидный конфиг

```bash
echo "programs: {}" > /tmp/bad.yaml
./taskmaster /tmp/bad.yaml
```

Ожидается: сообщение об ошибке и ненулевой код выхода.
