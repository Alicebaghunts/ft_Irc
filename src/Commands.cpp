#include "Server.hpp"
#include <cctype>

String fold(String s)
{
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] >= 'A' && s[i] <= 'Z')
            s[i] += 'a' - 'A';
    }

    return s;
}

String number(int n)
{
    std::ostringstream out;
    out << n;
    return out.str();
}

int Server::lookup(const String &nick) const
{
    for (Clients::const_iterator i = clients.begin();
         i != clients.end(); ++i)
    {
        if (!nick.empty() && fold(i->second.nick) == fold(nick))
            return i->first;
    }

    return -1;
}

void Server::reply(int fd, const String &code, const String &body)
{
    const String &nick = clients[fd].nick;

    queue(fd, ":irc.local " + code + " "
        + (nick.empty() ? "*" : nick) + " " + body);
}

static Args parse(const String &line)
{
    Args words;
    size_t pos = 0;

    while ((pos = line.find_first_not_of(' ', pos)) != String::npos)
    {
        if (line[pos] == ':')
        {
            if (!words.empty())
            {
                words.push_back(line.substr(pos + 1));
                break;
            }

            pos = line.find(' ', pos);
            continue;
        }

        size_t end = line.find(' ', pos);

        words.push_back(line.substr(pos, end - pos));
        pos = end;
    }

    return words;
}

static bool validNick(const String &s)
{
    const String letters =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ[]\\`_^{|}";

    return !s.empty() && s.size() <= 30
        && letters.find(s[0]) != String::npos
        && s.find_first_not_of(letters + "-0123456789") == String::npos;
}

void Server::line(int fd, const String &input)
{
    Args a = parse(input);

    if (a.empty())
        return;

    String cmd = fold(a[0]);
    Client &c = clients[fd];

    if (cmd == "quit")
    {
        c.closing = true;
        return;
    }

    if (cmd == "ping" && (a.size() < 2 || a[1].empty()))
        return reply(fd, "409", ":No origin specified");

    if (cmd == "ping")
    {
        queue(fd, ":irc.local PONG irc.local :" + a[1]);
        return;
    }

    if (cmd == "cap" && a.size() > 1)
    {
        String sub = fold(a[1]);

        if (sub == "ls" || sub == "list")
        {
            if (!c.registered && sub == "ls")
                c.negotiating = true;

            queue(fd, ":irc.local CAP "
                + (c.nick.empty() ? "*" : c.nick)
                + (sub == "ls" ? " LS :" : " LIST :"));
        }
        else if (sub == "req" && a.size() > 2)
        {
            queue(fd, ":irc.local CAP "
                + (c.nick.empty() ? "*" : c.nick)
                + " NAK :" + a[2]);
        }
        else if (sub == "end")
        {
            c.negotiating = false;
        }
    }
    else if (cmd == "pass")
    {
        if (c.registered)
            reply(fd, "462", ":Already registered");
        else if (a.size() < 2)
            reply(fd, "461", "PASS :Missing password");
        else
        {
            c.authenticated = (a[1] == password);
            if (!c.authenticated)
            {
                c.nick.clear();
                c.user.clear();
            }
        }

        if (a.size() >= 2 && !c.authenticated)
            reply(fd, "464", ":Password incorrect");
    }
    else if (!c.authenticated && (cmd == "nick" || cmd == "user"))
        return reply(fd, "451", ":Send PASS first");
    else if (cmd == "nick")
    {
        if (a.size() < 2)
            return reply(fd, "431", ":No nickname given");

        if (!validNick(a[1]))
            return reply(fd, "432", a[1] + " :Erroneous nickname");

        int other = lookup(a[1]);

        if (other >= 0 && other != fd)
            return reply(fd, "433", a[1] + " :Nickname in use");

        if (c.registered)
        {
            Members audience = peers(fd);
            audience.insert(fd);

            broadcast(audience, -1, c.prefix() + "NICK :" + a[1]);
        }

        c.nick = a[1];
    }
    else if (cmd == "user")
    {
        if (c.registered)
            return reply(fd, "462", ":Already registered");

        if (a.size() < 5 || a[1].empty() || a[4].empty()
            || a[1].find_first_of(" !@:") != String::npos)
        {
            return reply(fd, "461", "USER :Invalid parameters");
        }

        c.user = a[1].substr(0, 32);
    }
    else if (!c.registered)
    {
        return reply(fd, "451", ":Register first");
    }
    else if (cmd == "privmsg" || cmd == "notice")
    {
        bool silent = (cmd == "notice");

        if (a.size() < 3 || a[2].empty())
        {
            if (!silent)
            {
                reply(fd, a.size() < 2 ? "411" : "412",
                    ":Missing recipient or text");
            }
            return;
        }

        String msg = c.prefix()
            + (silent ? "NOTICE " : "PRIVMSG ")
            + a[1] + " :" + a[2];

        Channels::iterator ch = channels.find(fold(a[1]));
        int target = lookup(a[1]);

        if (ch != channels.end())
        {
            if (ch->second.members.count(fd))
                broadcast(ch->second.members, fd, msg);
            else if (!silent)
                reply(fd, "404", a[1] + " :Cannot send to channel");
        }
        else if (target >= 0 && clients[target].registered)
        {
            queue(target, msg);
        }
        else if (!silent)
        {
            reply(fd, "401", a[1] + " :No such nick/channel");
        }
    }
    else if (cmd == "mode" && a.size() >= 2
        && fold(a[1]) == fold(c.nick))
    {
        reply(fd, "221", "+");
    }
    else if (cmd == "join" || cmd == "part" || cmd == "topic"
        || cmd == "mode" || cmd == "invite" || cmd == "kick"
        || cmd == "names" || cmd == "who")
    {
        channelCommand(fd, cmd, a);
    }
    else if (cmd != "pong")
    {
        reply(fd, "421", a[0] + " :Unknown command");
    }

    if (!c.registered && c.authenticated && !c.nick.empty()
        && !c.user.empty() && !c.negotiating)
    {
        c.registered = true;

        reply(fd, "001", ":Welcome to ft_irc, " + c.nick);
        reply(fd, "002", ":Your host is irc.local");
        reply(fd, "003", ":This server was created for ft_irc");
        reply(fd, "004", "irc.local ft_irc-1.0 - itkol");

        reply(fd, "005",
            "CHANTYPES=# CASEMAPPING=ascii PREFIX=(o)@ "
            "CHANMODES=,k,l,it NICKLEN=30 :are supported");

        reply(fd, "375", ":- irc.local Message of the Day -");
        reply(fd, "372", ":- Welcome to ft_irc");
        reply(fd, "376", ":End of MOTD");
    }
}