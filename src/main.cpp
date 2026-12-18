#include "Server.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

volatile sig_atomic_t running = 1;

static void stop(int)
{
    running = 0;
}

int positive(const String &value)
{
    int n = 0;

    for (size_t i = 0; i < value.size(); ++i)
    {
        int d = value[i] - '0';

        if (d < 0 || d > 9
            || n > (std::numeric_limits<int>::max() - d) / 10)
            return 0;

        n = n * 10 + d;
    }

    return n;
}

int main(int argc, char **argv)
{
    int port = 0;

    if (argc == 3)
        port = positive(argv[1]);

    if (!port || port > 65535 || !argv[2][0])
    {
        std::cerr << "Usage: ./ircserv <port 1-65535> <password>\n";
        return 1;
    }

    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    std::signal(SIGPIPE, SIG_IGN);

    try
    {
        String password(argv[2]);
        if (password.size() > 504 || password.find_first_of("\r\n") != String::npos)
            throw std::runtime_error("Invalid password");
        Server server(port, password);
        server.run();
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }

    return 0;
}