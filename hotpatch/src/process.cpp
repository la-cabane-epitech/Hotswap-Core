#include "hotswap/process.hpp"

#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>

namespace hotswap {

RunResult run_command(const std::vector<std::string> &argv, const std::string &cwd) {
    RunResult result;
    if (argv.empty())
        return result;

    // Everything is prepared before fork(): the child of a multithreaded
    // process may only call async-signal-safe functions (no malloc).
    std::vector<char *> cargv;
    cargv.reserve(argv.size() + 1);
    for (const auto &a : argv)
        cargv.push_back(const_cast<char *>(a.c_str()));
    cargv.push_back(nullptr);
    const char *dir = cwd.empty() ? nullptr : cwd.c_str();

    int fds[2];
    if (pipe(fds) != 0) {
        result.output = "pipe() a échoué";
        return result;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        result.output = "fork() a échoué";
        return result;
    }
    if (pid == 0) {
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        if (dir && chdir(dir) != 0)
            _exit(126);
        execvp(cargv[0], cargv.data());
        _exit(127);
    }

    close(fds[1]);
    char buf[4096];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) != 0) {
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        result.output.append(buf, static_cast<size_t>(n));
    }
    close(fds[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return result;
    }
    if (WIFEXITED(status))
        result.exit_code = WEXITSTATUS(status);
    if (result.exit_code == 127)
        result.output += "commande introuvable : " + argv[0] + "\n";
    return result;
}

} // namespace hotswap
