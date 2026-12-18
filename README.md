*This project has been created as part of the 42 curriculum.*

# ft_irc

## Description

ft_irc is a single-process IPv4 IRC server written in C++98. Clients authenticate with a shared password, choose a nickname and username, and exchange private or channel messages. The first user to join a new channel becomes its operator. Empty channels disappear when the last member leaves.

## Instructions

Build and run on macOS or Linux with a C++ compiler and Make.

```sh
make
./ircserv 6667 demo
```

The arguments are a TCP port (1–65535) and a nonempty password. Stop the server with Ctrl-C. Use `make clean` to remove object files, `make fclean` to also remove the executable, and `make re` for a clean build.

The reference client is **sic**. Start two client sessions in separate terminals.

```sh
sic -h 127.0.0.1 -p 6667 -n alice -k demo
sic -h 127.0.0.1 -p 6667 -n bob -k demo
```

For a protocol-level walkthrough with netcat, connect with `nc 127.0.0.1 6667` and enter one command per line. Use a different nickname and username in each session.

```text
PASS demo
NICK alice
USER alice 0 * :Alice
JOIN #lobby
PRIVMSG #lobby :Hello everyone
PRIVMSG bob :Hello Bob
```

Operators can invite or kick users and change channel modes. The channel starts with topic protection enabled.

| Command | Effect |
| --- | --- |
| `MODE #lobby +i` | Require an invitation to join |
| `INVITE bob #lobby` | Allow Bob through the invitation check once |
| `MODE #lobby +t` | Restrict topic changes to operators |
| `TOPIC #lobby :Weekly meetup` | Set the topic |
| `MODE #lobby +k secret` | Require the key in `JOIN #lobby secret` |
| `MODE #lobby +o bob` | Grant operator privileges to Bob |
| `MODE #lobby +l 5` | Limit the channel to five members |
| `KICK #lobby bob :Goodbye` | Remove Bob from the channel |

Replace `+` with `-` to remove a mode. Removing operator privileges takes a nickname. Use `MODE #lobby` to query channel settings and `TOPIC #lobby` to read the topic.

## Implementation

Server.cpp owns sockets and the single poll loop. POLLIN on the listener permits accept. POLLIN on a client permits one receive, and POLLOUT permits one send from that client's queue. The input buffer preserves incomplete lines across reads. The output queue preserves the unsent suffix after a short send. A slow reader whose queue exceeds the configured bound is disconnected. Commands.cpp handles parsing, registration and messages. Channels.cpp handles membership, permissions and channel modes.

## Resources

- [RFC 1459](https://www.rfc-editor.org/rfc/rfc1459) describes the original IRC protocol.
- [RFC 2812](https://www.rfc-editor.org/rfc/rfc2812) documents client commands and numeric replies.
- [sic](https://tools.suckless.org/sic/) provides the reference IRC client.
- Local manual pages: `man 2 poll`, `man 2 recv`, `man 2 send` and `man 2 fcntl`.

AI assistance was used to interpret the subject, implement the socket loop and IRC commands, prepare build rules and documentation, and develop protocol checks.
