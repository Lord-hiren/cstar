# Background programs

`cstar start` keeps a program running without a terminal: it survives closing
the terminal, is started again after a crash, and its output is collected in a
log. This page shows the commands with a small web server; the exact rules are
in [SPEC §10.1](../../SPEC.md#101-background-programs).

## A server from start to finish

`api.cst` answers on the port it is given:

<!-- no-run -->
```python
hello(req):
    return {"path": req.path}

port = int(args()[0])
app = http_app()
app.route("GET", "/", hello)
app.listen("127.0.0.1", port)
print("listening on port " + str(port))
run_loop()
```

Start it. Everything after the file goes to the program:

<!-- no-run -->
```text
$ cstar start api.cst 8080
started 'api'
$ cstar list
NAME  STATUS   PID    UPTIME  RESTARTS  SOURCE
api   running  41872  4s      0         /home/me/shop/api.cst
$ cstar logs api
[cstar] 2026-12-24 10:15:02 started, process 41872
listening on port 8080
```

The program is compiled first, so a mistake in it shows in the terminal and
nothing is started. The terminal can now be closed.

After editing `api.cst`:

<!-- no-run -->
```text
$ cstar restart api
restarted 'api'
```

`restart` compiles the new version before it stops the old one. If the new
version does not compile, the old one keeps running. It uses the folder and
arguments of the first `start`, whatever folder you are in.

<!-- no-run -->
```text
$ cstar stop api
stopped 'api'
$ cstar start api
started 'api'
$ cstar delete api
deleted 'api'
```

`stop` keeps the app in the list, so `start api` can run it again. `delete`
stops it and removes its log and settings; your source file is not touched.

## Commands

| Command | What it does |
|---|---|
| `cstar start [--name <name>] [<file.cst> [args...]]` | compile and run in the background; without a file, `./index.cst` |
| `cstar start <name>` | start an app that is not running, with its folder and arguments |
| `cstar stop <name>` | end the program |
| `cstar restart <name>` | compile again and replace the running program |
| `cstar delete <name>` | stop, then remove the app's data |
| `cstar list` | all apps |
| `cstar logs <name> [-n <lines>] [-f]` | the last 20 (or `-n`) lines; `-f` keeps following until Ctrl+C |

An app is named after its file (`api.cst` → `api`). Use `--name`, before the
file, to run one file twice: `cstar start --name api2 api.cst 8081`.

## After a crash

| How the program ended | What happens | Status |
|---|---|---|
| exit code 0 | it is done and is not started again | `finished` |
| another exit code, an uncaught error, or a signal | it is started again after 0.1 s, then 0.2 s, 0.4 s, … | `waiting`, then `running` |
| the 8th time in a row within 10 s of its start | it is not started again | `failed` |
| `cstar stop` | it stays stopped | `stopped` |

A run of 10 seconds or more starts the delays from 0.1 s again. The log says
why each run ended, in lines that begin with `[cstar]`.

## Output and logs

Standard output and standard error go to one log, in the order written, and
each `print` is there at once. When the log reaches 10 MiB it becomes the
previous log and a new one begins, so an app keeps about 20 MiB at most.

A program that you run yourself with its output going to a file or pipe
writes in blocks instead, which is faster. Set `CSTAR_UNBUFFERED=1` to get
every `print` at once there too.

## Limits

- **Apps do not start when the computer starts.** After a reboot they are
  listed as `stopped`; run `cstar start <name>`.
- **The environment comes from your shell.** The program sees the variables of
  the shell in which you type `start` or `restart`. They are not saved, because
  they often hold passwords, so set them again before a `restart` from a new
  terminal.
- **A program cannot react to `stop`.** On Linux it gets `SIGTERM`, which ends
  a cstar program at once; one that ignores the signal in C code is ended after
  5 seconds. On Windows it is ended at once.
- **Some systems end a user's processes at logout** (systemd with
  `KillUserProcesses=yes`). `loginctl enable-linger` keeps them running.
- **Windows:** run `cstar stop` for every app before upgrading cstar, because
  the setup program does not replace a `cstar.exe` that is running.
- There is one process per app. There is no load balancing between copies, no
  memory limit and no restart when a file changes.

The data is in `~/.local/state/cstar/` (`$XDG_STATE_HOME/cstar/` when that is
set), on Windows in `%LOCALAPPDATA%\cstar\state\`. Only you can read it.
