#include "hotswap/platform/process.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>

namespace hotswap {

RunResult RunCommand(const std::vector<std::string>& argv,
                     const std::string& cwd) {
  RunResult result;
  if (argv.empty()) return result;

  // Everything is prepared before fork(): the child of a multithreaded
  // process may only call async-signal-safe functions (no malloc).
  std::vector<char*> cargv;
  cargv.reserve(argv.size() + 1);
  for (const auto& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
  cargv.push_back(nullptr);
  const char* dir = cwd.empty() ? nullptr : cwd.c_str();

  // The agent runs inside the target, which may ignore SIGCHLD or reap every
  // child from its own handler: waitpid() on our child then fails with
  // ECHILD. So an intermediate child, with SIGCHLD back to default, waits for
  // the command and sends its status through `status_fds`.
  int fds[2];
  if (pipe(fds) != 0) {
    result.output = "pipe() a échoué";
    return result;
  }
  int status_fds[2];
  // pipe2() is Linux-only; close-on-exec keeps the command from holding it.
  if (pipe(status_fds) != 0 || fcntl(status_fds[1], F_SETFD, FD_CLOEXEC) != 0) {
    close(fds[0]);
    close(fds[1]);
    result.output = "pipe() a échoué";
    return result;
  }

  pid_t pid = fork();
  if (pid < 0) {
    close(fds[0]);
    close(fds[1]);
    close(status_fds[0]);
    close(status_fds[1]);
    result.output = "fork() a échoué";
    return result;
  }
  if (pid == 0) {
    struct sigaction dfl = {};
    dfl.sa_handler = SIG_DFL;
    sigaction(SIGCHLD, &dfl, nullptr);
    close(fds[0]);
    close(status_fds[0]);
    pid_t cmd = fork();
    if (cmd == 0) {
      dup2(fds[1], STDOUT_FILENO);
      dup2(fds[1], STDERR_FILENO);
      close(fds[1]);
      if (dir && chdir(dir) != 0) _exit(126);
      execvp(cargv[0], cargv.data());
      _exit(127);
    }
    close(fds[1]);
    if (cmd < 0) _exit(1);
    int cmd_status = 0;
    while (waitpid(cmd, &cmd_status, 0) < 0) {
      if (errno != EINTR) _exit(1);
    }
    ssize_t w;
    do {
      w = write(status_fds[1], &cmd_status, sizeof(cmd_status));
    } while (w < 0 && errno == EINTR);
    _exit(0);
  }

  close(fds[1]);
  close(status_fds[1]);
  char buf[4096];
  ssize_t n;
  while ((n = read(fds[0], buf, sizeof(buf))) != 0) {
    if (n < 0) {
      if (errno == EINTR) continue;
      break;
    }
    result.output.append(buf, static_cast<size_t>(n));
  }
  close(fds[0]);

  int status = 0;
  do {
    n = read(status_fds[0], &status, sizeof(status));
  } while (n < 0 && errno == EINTR);
  close(status_fds[0]);
  // Reap the intermediate child; ECHILD just means the target already did.
  while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
  }
  if (n != static_cast<ssize_t>(sizeof(status))) {
    result.output += "impossible de lire le statut de : " + argv[0] + "\n";
    return result;
  }
  if (WIFEXITED(status)) result.exit_code = WEXITSTATUS(status);
  if (result.exit_code == 127)
    result.output += "commande introuvable : " + argv[0] + "\n";
  return result;
}

}  // namespace hotswap
