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

#include <cerrno>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>

namespace amx {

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

} // namespace amx
