# C Shell

An interactive Unix shell written in C using POSIX APIs
## Features

- Prompt `<user@host:cwd>`, with the start directory shown as `~`
- Hand-written lexer and recursive-descent parser
- Built-ins: `hop`, `reveal`, `log`, `activities`, `ping`, `fg`, `bg`
- Redirection (`<`, `>`, `>>`) and pipelines of any length
- Sequential (`;`) and background (`&`) execution
- Job control: process groups, `Ctrl-C`, `Ctrl-Z`, `Ctrl-D`

## Project structure

```
cshell/
├── Makefile
├── README.md
├── src/
│   ├── main.c          read, parse, execute loop
│   ├── shell.h         shared structs
│   ├── prompt.c/.h     prompt and current directory
│   ├── lexer.c/.h      tokenizer
│   ├── parser.c/.h     recursive-descent parser
│   ├── builtins.c/.h   built-in commands and history
│   ├── exec.c/.h       redirection, pipelines, foreground waits
│   ├── jobs.c/.h       job table and reaping
│   └── signals.c/.h    signal handlers and terminal control
└── tests/
    └── test_shell.py   end-to-end tests over a pseudo-terminal
```

## Requirements

Linux or WSL with `gcc` and `make`. Python 3 is needed for the tests only,
and Valgrind for the memory check only.

```sh
sudo apt update && sudo apt install build-essential python3 valgrind
```

## Build and run

```sh
unzip cshell.zip && cd cshell
make all          
./shell.out       
make test         
make clean
```

On Windows, open the Ubuntu (WSL) terminal and copy the zip into your Linux
home directory first, for example
`cp /mnt/c/Users/<you>/Downloads/cshell.zip ~`.

## Commands

Command | Meaning 
`hop [dir ...]` | Change directory (`~`, `.`, `..`, `-`, paths) 
`reveal [-al] [dir]` | List a directory 
`log`, `log purge`, `log execute <n>` | Command history (15 entries) 
`activities` | List running and stopped jobs 
`ping <pid> <signal>` | Send signal `signal % 32` to a process 
`fg [job]` | Bring a job to the foreground 
`bg [job]` | Resume a stopped job in the background 
## Memory and descriptor check

```sh
valgrind --leak-check=full --track-fds=yes ./shell.out
```

Run a few commands and exit with Ctrl-D. Expect no invalid accesses and no
definite leaks. Descriptors 0, 1, 2 and any inherited from your terminal or
IDE are listed as open.

## Design notes

- **Terminal control.** The foreground job is given the terminal with
  `tcsetpgrp()`, so programs such as `cat` or `vim` can read from it. Keyboard
  signals then reach the job directly. The shell's `SIGINT`/`SIGTSTP` handlers
  forward signals when there is no terminal or when the shell is signalled.
- **Job names and PIDs.** A job is named after its first command, and its PID
  is that of the first process (the process group ID). `ping` on that PID
  signals only that process.
- **Pipeline exit status** is that of the last command.
- **`;` lists** carry on with the next command after Ctrl-C or Ctrl-Z.
- **Subshells.** A built-in inside a pipeline or background job cannot use
  `fg` or `bg`.
- **`ping` errors** other than a missing process (such as no permission) are
  reported as errors, not as sent.
- **Error messages** are written to stdout.
