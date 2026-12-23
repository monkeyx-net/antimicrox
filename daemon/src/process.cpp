/* antimicrox Gamepad to KB+M event mapper
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "process.h"
#include "log.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace amx {

namespace {

/** The kernel cuts longer process names */
const std::size_t MAX_PROCESS_NAME = 15;
const int CLOSE_CHECK_INTERVAL = 50;

std::string readFile(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool isRunning(pid_t pid, const std::string &name)
{
    const std::string directory = "/proc/" + std::to_string(pid);

    // Format: "pid (name) state ...", the name can contain any character
    const std::string stat = readFile(directory + "/stat");
    const std::size_t begin = stat.find('(');
    const std::size_t end = stat.rfind(')');
    if (begin == std::string::npos || end == std::string::npos || end + 2 >= stat.size())
        return false;
    const char state = stat[end + 2];
    if (state == 'Z' || state == 'X')
        return false; // already finished, but its parent did not notice it yet

    if (stat.substr(begin + 1, end - begin - 1) == name.substr(0, MAX_PROCESS_NAME))
    {
        if (name.size() <= MAX_PROCESS_NAME)
            return true;
        // The name was cut, make sure that it is not a different program with a similar name.
        // It is the second argument for scripts.
        const std::string commandLine = readFile(directory + "/cmdline");
        const std::size_t separator = commandLine.find('\0');
        const std::string first = commandLine.substr(0, separator);
        const std::string second = separator == std::string::npos ? "" : commandLine.substr(separator + 1).c_str();
        return std::filesystem::path(first).filename() == name || std::filesystem::path(second).filename() == name;
    }

    std::error_code error;
    return std::filesystem::read_symlink(directory + "/exe", error).filename() == name;
}

std::vector<pid_t> findProcesses(const std::string &name)
{
    std::vector<pid_t> result;
    std::error_code error;
    for (std::filesystem::directory_iterator it("/proc", error), end; !error && it != end; it.increment(error))
    {
        const pid_t pid = static_cast<pid_t>(std::atoi(it->path().filename().c_str()));
        if (pid > 1 && pid != ::getpid() && isRunning(pid, name))
            result.push_back(pid);
    }
    return result;
}

} // namespace

std::vector<std::string> splitArguments(const std::string &arguments)
{
    std::vector<std::string> result;
    std::string current;
    bool started = false;
    char quote = '\0';
    for (const char character : arguments)
    {
        if (quote != '\0')
        {
            if (character == quote)
                quote = '\0';
            else
                current += character;
        } else if (character == '"' || character == '\'')
        {
            quote = character;
            started = true;
        } else if (character == ' ' || character == '\t' || character == '\n')
        {
            if (started)
                result.push_back(current);
            current.clear();
            started = false;
        } else
        {
            current += character;
            started = true;
        }
    }
    if (started)
        result.push_back(current);
    return result;
}

void runDetached(const std::string &path, const std::string &arguments)
{
    std::error_code error;
    const std::filesystem::path program = std::filesystem::absolute(path, error);

    // Scripts do not have to be executable
    std::vector<std::string> command;
    if (::access(program.c_str(), X_OK) != 0)
        command.push_back(program.extension() == ".py" ? "python3" : "sh");
    command.push_back(program.string());
    for (std::string &argument : splitArguments(arguments))
        command.push_back(std::move(argument));

    // Everything has to be prepared before fork(), SDL uses threads
    std::vector<char *> argv;
    for (std::string &part : command)
        argv.push_back(&part[0]);
    argv.push_back(nullptr);
    const std::string directory = program.parent_path().string();

    logMessage(LogLevel::Info, "Starting " + program.string());
    const pid_t child = ::fork();
    if (child < 0)
    {
        logMessage(LogLevel::Error, "Could not start process: " + std::string(std::strerror(errno)));
        return;
    }
    if (child == 0)
    {
        // The second fork makes init responsible for the program
        ::setsid();
        if (::fork() != 0)
            ::_exit(0);
        for (const int number : {SIGINT, SIGTERM, SIGHUP})
            ::signal(number, SIG_DFL);
        if (::chdir(directory.c_str()) == 0)
            ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR)
    {
    }
}

bool closeProgram(const std::string &name, int timeout)
{
    const std::vector<pid_t> processes = name.empty() ? std::vector<pid_t>() : findProcesses(name);
    if (processes.empty())
    {
        logMessage(LogLevel::Warning, "Program \"" + name + "\" is not running");
        return false;
    }

    logMessage(LogLevel::Info, "Closing " + name);
    std::vector<pid_t> remaining;
    bool success = true;
    for (const pid_t pid : processes)
    {
        if (::kill(pid, SIGTERM) == 0)
        {
            remaining.push_back(pid);
        } else if (errno != ESRCH)
        {
            logMessage(LogLevel::Error, "Could not close " + name + ": " + std::strerror(errno));
            success = false;
        }
    }

    const auto removeFinished = [&]() {
        remaining.erase(std::remove_if(remaining.begin(), remaining.end(), [&](pid_t pid) { return !isRunning(pid, name); }),
                        remaining.end());
    };
    removeFinished();
    for (int waited = 0; !remaining.empty() && waited < timeout; waited += CLOSE_CHECK_INTERVAL)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(CLOSE_CHECK_INTERVAL));
        removeFinished();
    }

    for (const pid_t pid : remaining)
    {
        logMessage(LogLevel::Warning, name + " does not react and gets killed");
        if (::kill(pid, SIGKILL) != 0 && errno != ESRCH)
            success = false;
    }
    return success;
}

} // namespace amx
