#include "commands.h"

#include <strings.h>

#include "protocol.h"

static void reply(Buffer &out, uint32_t status, const std::string &data = "") {
    size_t start = begin_response(out, status);
    out.append((const uint8_t *)data.data(), data.size());
    end_response(out, start);
}

static void do_get(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    auto it = db.data.find(cmd[1]);
    if (it == db.data.end()) {
        reply(out, RES_NX);
        return;
    }
    reply(out, RES_OK, it->second);  // copied once, straight into out
}

static void do_set(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    db.data[cmd[1]] = std::move(cmd[2]);
    reply(out, RES_OK);
}

static void do_del(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    db.data.erase(cmd[1]);
    reply(out, RES_OK);
}

struct CommandSpec {
    const char *name;
    size_t argc;  // including the command name
    void (*run)(Database &, std::vector<std::string> &, Buffer &);
};

static const CommandSpec kCommands[] = {
    {"get", 2, do_get},
    {"set", 3, do_set},
    {"del", 2, do_del},
};

void run_command(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    if (cmd.empty()) {
        reply(out, RES_ERR, "empty command");
        return;
    }
    for (const CommandSpec &spec : kCommands) {
        if (strcasecmp(cmd[0].c_str(), spec.name) != 0) {
            continue;
        }
        if (cmd.size() != spec.argc) {
            reply(out, RES_ERR,
                  std::string("wrong number of arguments for '") + spec.name + "'");
            return;
        }
        spec.run(db, cmd, out);
        return;
    }
    reply(out, RES_ERR, "unknown command '" + cmd[0] + "'");
}
