#include "Server.hpp"

void Server::leave(Channel &ch, int fd)
{
    ch.members.erase(fd);
    ch.invited.erase(fd);
    if (ch.operators.erase(fd) && ch.operators.empty() && !ch.members.empty())
    {
        int next = *ch.members.begin();
        ch.operators.insert(next);
        broadcast(ch.members, -1, ":irc.local MODE " + ch.name
            + " +o " + clients[next].nick);
    }
}

void Server::names(int fd, const Channel &ch)
{
    String header = "= " + ch.name + " :";
    String list;

    for (Members::const_iterator it = ch.members.begin();
         it != ch.members.end(); ++it)
    {
        String name = clients.find(*it)->second.nick;

        if (ch.operators.count(*it))
            name = "@" + name;

        if (list.size() + name.size() > 330) {
            reply(fd, "353", header + list);
            list.clear();
        }

        if (!list.empty())
            list += " ";
        list += name;
    }

    reply(fd, "353", header + list);
    reply(fd, "366", ch.name + " :End of NAMES");
}

void Server::channelCommand(int fd, const String &cmd, const Args &a)
{
    size_t index = 1;

    if (cmd == "invite")
        index = 2;

    if (a.size() <= index)
        return reply(fd, "461", a[0] + " :Missing parameters");

    String name = a[index];
    String id = fold(name);

    if (cmd == "join")
    {
        if (name.size() < 2 || name.size() > 50 || name[0] != '#'
            || name.find_first_of(" ,:\a") != String::npos)
            return reply(fd, "476", name + " :Bad channel name");

        Channel &ch = channels[id];

        if (ch.members.count(fd))
            return;

        if (ch.inviteOnly && !ch.invited.count(fd))
            return reply(fd, "473", name + " :Invite only");

        if (!ch.key.empty() && (a.size() < 3 || a[2] != ch.key))
            return reply(fd, "475", name + " :Bad channel key");

        if (ch.limit && ch.members.size() >= static_cast<size_t>(ch.limit))
            return reply(fd, "471", name + " :Channel full");

        if (ch.members.empty())
        {
            ch.name = name;
            ch.operators.insert(fd);
        }

        ch.members.insert(fd);
        ch.invited.erase(fd);

        broadcast(ch.members, -1,
            clients[fd].prefix() + "JOIN :" + ch.name);

        if (!ch.topic.empty())
            reply(fd, "332", ch.name + " :" + ch.topic);

        return names(fd, ch);
    }

    if (!channels.count(id))
        return reply(fd, "403", name + " :No such channel");

    Channel &ch = channels[id];

    if (!ch.members.count(fd))
        return reply(fd, "442", name + " :You are not on that channel");

    String prefix = clients[fd].prefix();

    if (cmd == "names")
        return names(fd, ch);

    if (cmd == "who")
    {
        for (Members::iterator it = ch.members.begin();
             it != ch.members.end(); ++it)
        {
            Client &c = clients[*it];

            reply(fd, "352", name + " " + c.user
                + " irc.local irc.local " + c.nick
                + (ch.operators.count(*it) ? " H@" : " H")
                + " :0 " + c.nick);
        }

        return reply(fd, "315", name + " :End of WHO");
    }

    if (cmd == "mode")
        return mode(fd, ch, a);

    if (cmd == "part")
    {
        broadcast(ch.members, -1,
            prefix + "PART " + name
            + (a.size() > 2 ? " :" + a[2] : ""));

        leave(ch, fd);
    }
    else if (cmd == "topic")
    {
        if (a.size() == 2)
        {
            return reply(fd, ch.topic.empty() ? "331" : "332",
                name + " :" + (ch.topic.empty() ? "No topic" : ch.topic));
        }

        if (ch.topicLock && !ch.operators.count(fd))
            return reply(fd, "482",
                name + " :Operator privileges required");

        ch.topic = a[2];

        broadcast(ch.members, -1,
            prefix + "TOPIC " + name + " :" + ch.topic);
    }
    else
    {
        if (!ch.operators.count(fd))
            return reply(fd, "482",
                name + " :Operator privileges required");

        if (a.size() < 3)
            return reply(fd, "461", a[0] + " :Missing parameters");

        int target = lookup(a[cmd == "invite" ? 1 : 2]);

        if (target < 0 || !clients[target].registered)
        {
            return reply(fd, "401",
                a[cmd == "invite" ? 1 : 2] + " :No such nick");
        }

        String nick = clients[target].nick;

        if (cmd == "invite")
        {
            if (ch.members.count(target))
                return reply(fd, "443",
                    nick + " " + name + " :Already on channel");

            ch.invited.insert(target);

            reply(fd, "341", nick + " " + name);

            queue(target, prefix + "INVITE " + nick + " :" + name);
        }
        else
        {
            if (!ch.members.count(target))
                return reply(fd, "441",
                    nick + " " + name + " :Not on channel");

            broadcast(ch.members, -1,
                prefix + "KICK " + name + " " + nick
                + " :" + (a.size() > 3 ? a[3] : nick));

            leave(ch, target);
        }
    }

    if (ch.members.empty())
        channels.erase(id);
}

void Server::mode(int fd, Channel &ch, const Args &a)
{
    if (a.size() == 2)
    {
        String flags = "+";
        String params;

        if (ch.inviteOnly)
            flags += "i";

        if (ch.topicLock)
            flags += "t";

        if (!ch.key.empty())
        {
            flags += "k";
            params += " " + ch.key;
        }

        if (ch.limit)
        {
            flags += "l";
            params += " " + number(ch.limit);
        }

        return reply(fd, "324", ch.name + " " + flags + params);
    }

    if (a[2] == "b" || a[2] == "+b")
        return reply(fd, "368", ch.name + " :End of ban list");

    if (!ch.operators.count(fd))
        return reply(fd, "482",
            ch.name + " :Operator privileges required");

    if (a[2].size() < 2 || (a[2][0] != '+' && a[2][0] != '-'))
        return reply(fd, "461", "MODE :Expected a signed mode");

    // Validate the complete command before applying any change.
    Channel pending = ch;
    Args changes;
    bool add = true;
    size_t arg = 3;

    for (size_t i = 0; i < a[2].size(); ++i)
    {
        char flag = a[2][i];

        if (flag == '+' || flag == '-')
        {
            if (i + 1 == a[2].size() || a[2][i + 1] == '+' || a[2][i + 1] == '-')
                return reply(fd, "461", "MODE :Missing mode");
            add = (flag == '+');
            continue;
        }

        String param;

        if (flag == 'o' || (add && (flag == 'k' || flag == 'l')))
        {
            if (arg >= a.size() || a[arg].empty())
                return reply(fd, "461", "MODE :Missing parameter");

            param = a[arg++];
        }

        if (flag == 'i')
        {
            pending.inviteOnly = add;
        }
        else if (flag == 't')
        {
            pending.topicLock = add;
        }
        else if (flag == 'k')
        {
            if (!add)
            {
                // Accept bare -k when all remaining arguments belong to later flags.
                size_t needed = 0;
                bool plus = false;
                for (size_t j = i + 1; j < a[2].size(); ++j)
                {
                    char next = a[2][j];
                    if (next == '+' || next == '-')
                        plus = next == '+';
                    else if (next == 'o' || (plus && (next == 'l' || next == 'k')))
                        ++needed;
                }
                if (a.size() - arg > needed && a[arg++] != pending.key)
                    return reply(fd, "475", ch.name + " :Bad channel key");
            }

            if (param.find(' ') != String::npos)
                return reply(fd, "696", pending.name + " k * :Invalid key");

            pending.key = param;
        }
        else if (flag == 'l')
        {
            int limit = positive(param);

            if (add && !limit)
                return reply(fd, "696", pending.name + " l * :Invalid limit");

            pending.limit = limit;
        }
        else if (flag == 'o')
        {
            int target = lookup(param);

            if (!pending.members.count(target))
                return reply(fd, "441",
                    param + " " + pending.name + " :Not on channel");

            if (add)
                pending.operators.insert(target);
            else
                pending.operators.erase(target);
        }
        else
        {
            return reply(fd, "472", String(1, flag) + " :Unknown mode");
        }

        changes.push_back(
            clients[fd].prefix() + "MODE " + pending.name
            + (add ? " +" : " -") + flag
            + (param.empty() ? "" : " " + param));
    }
    if (arg != a.size())
        return reply(fd, "461", "MODE :Unexpected parameter");

    ch.key.swap(pending.key);
    ch.operators.swap(pending.operators);
    ch.limit = pending.limit;
    ch.topicLock = pending.topicLock;
    ch.inviteOnly = pending.inviteOnly;
    for (size_t i = 0; i < changes.size(); ++i)
        broadcast(ch.members, -1, changes[i]);
}
