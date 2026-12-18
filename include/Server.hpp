#ifndef SERVER_HPP
#define SERVER_HPP

#include <map>
#include <set>
#include <vector>
#include <string>
#include <sstream>
#include <csignal>

typedef std::string String;
typedef std::vector<String> Args;
typedef std::set<int> Members;

struct Client
{
    String input;
    String output;
    String nick;
    String user;

    bool authenticated;
    bool registered;
    bool negotiating;
    bool closing;

    Client()
    {
        authenticated = false;
        registered = false;
        negotiating = false;
        closing = false;
    }

    String prefix() const
    {
        return ":" + nick + "!" + user + "@irc.local ";
    }
};

struct Channel
{
    String name;
    String key;
    String topic;

    Members members;
    Members operators;
    Members invited;

    bool inviteOnly;
    bool topicLock;

    int limit;

    Channel()
    {
        inviteOnly = false;
        topicLock = true;
        limit = 0;
    }
};

typedef std::map<int, Client> Clients;
typedef std::map<String, Channel> Channels;

extern volatile sig_atomic_t running;

String fold(String s);
String number(int n);
int positive(const String &value);

class Server
{
private:
    int listener;
    String password;

    Clients clients;
    Channels channels;

    void acceptClient();
    void receive(int fd);
    void flush(int fd);
    void drop(int fd);

    void line(int fd, const String &input);

    void reply(int fd, const String &code, const String &body);
    void queue(int fd, const String &message);

    void broadcast(const Members &members, int except,
                   const String &message);

    Members peers(int fd) const;

    int lookup(const String &nick) const;

    void names(int fd, const Channel &ch);
    void leave(Channel &ch, int fd);

    void channelCommand(int fd, const String &cmd, const Args &a);
    void mode(int fd, Channel &ch, const Args &a);

public:
    Server(int port, const String &pass);
    ~Server();

    void run();
};

#endif