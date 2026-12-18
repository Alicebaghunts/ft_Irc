#include "Server.hpp"
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <stdexcept>
#include <cerrno>

Server::Server(int port, const String &pass)
    : listener(socket(AF_INET, SOCK_STREAM, 0)), password(pass)
{
    sockaddr_in addr = sockaddr_in();

    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    int yes = 1;

    if (listener < 0
        || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR,
                      &yes, sizeof(yes)) < 0
        || fcntl(listener, F_SETFL, O_NONBLOCK) < 0
        || bind(listener, reinterpret_cast<sockaddr *>(&addr),
                sizeof(addr)) < 0
        || listen(listener, 128) < 0)
    {
        if (listener >= 0)
            close(listener);

        throw std::runtime_error("Cannot open listening socket");
    }
}

Server::~Server()
{
    for (Clients::iterator it = clients.begin();
         it != clients.end(); ++it)
    {
        close(it->first);
    }

    close(listener);
}

void Server::acceptClient()
{
    int fd = accept(listener, NULL, NULL);

    if (fd < 0)
        return;

    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
    {
        close(fd);
        return;
    }

    try
    {
        clients.insert(std::make_pair(fd, Client()));
    }
    catch (...)
    {
        close(fd);
        throw;
    }
}

void Server::queue(int fd, const String &message)
{
    Client &client = clients[fd];

    if (client.output.size() > 262144)
        client.closing = true;

    if (!client.closing)
        client.output += message.substr(0, 510) + "\r\n";
}

void Server::broadcast(const Members &members, int except,
                       const String &message)
{
    for (Members::const_iterator i = members.begin();
         i != members.end(); ++i)
    {
        if (*i != except)
            queue(*i, message);
    }
}

Members Server::peers(int fd) const
{
    Members result;

    for (Channels::const_iterator i = channels.begin();
         i != channels.end(); ++i)
    {
        if (i->second.members.count(fd))
        {
            result.insert(
                i->second.members.begin(),
                i->second.members.end()
            );
        }
    }

    return result;
}

void Server::drop(int fd)
{
    if (clients[fd].registered)
    {
        broadcast(peers(fd), fd,
            clients[fd].prefix() + "QUIT :Disconnected");
    }

    for (Channels::iterator i = channels.begin();
         i != channels.end();)
    {
        Channel &ch = i->second;

        leave(ch, fd);

        if (ch.members.empty())
            channels.erase(i++);
        else
            ++i;
    }

    close(fd);
    clients.erase(fd);
}

void Server::receive(int fd)
{
    char buf[4096];

    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    Client &c = clients[fd];

    if (n <= 0)
    {
        c.closing = true;
        return;
    }

    c.input.append(buf, n);

    size_t end;

    while (!c.closing && (end = c.input.find('\n')) != String::npos)
    {
        String cmd = c.input.substr(0, end);

        c.input.erase(0, end + 1);

        if (!cmd.empty() && cmd[cmd.size() - 1] == '\r')
            cmd.erase(cmd.size() - 1);

        if (cmd.size() > 510
            || cmd.find_first_of("\r\0", 0, 2) != String::npos)
        {
            c.closing = true;
        }
        else
        {
            line(fd, cmd);
        }
    }

    if (c.input.size() > 511)
        c.closing = true;
}

void Server::flush(int fd)
{
    Client &c = clients[fd];

    ssize_t n = send(fd, c.output.data(), c.output.size(), 0);

    if (n <= 0)
        c.closing = true;
    else
        c.output.erase(0, n);
}

void Server::run()
{
    while (running)
    {
        std::vector<pollfd> events;

        pollfd entry = {listener, POLLIN, 0};
        events.push_back(entry);

        for (Clients::iterator i = clients.begin();
             i != clients.end(); ++i)
        {
            entry.fd = i->first;
            entry.events = POLLIN;

            if (!i->second.output.empty())
                entry.events |= POLLOUT;

            events.push_back(entry);
        }

        if (poll(&events[0], events.size(), -1) < 0)
        {
            if (errno == EINTR)
                continue;

            throw std::runtime_error("poll failed");
        }

        if (events[0].revents & POLLIN)
            acceptClient();

        for (size_t j = 1; j < events.size(); ++j)
        {
            int fd = events[j].fd;
            short flags = events[j].revents;

            if (flags & POLLIN)
                receive(fd);

            if (!clients[fd].closing && (flags & POLLOUT))
                flush(fd);

            if (clients[fd].closing
                || (flags & (POLLERR | POLLHUP | POLLNVAL)))
            {
                drop(fd);
            }
        }
    }
}