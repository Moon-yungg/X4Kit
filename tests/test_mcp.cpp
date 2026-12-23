// the MCP server's protocol and its short forms of entity values, on a link that only notes what it was asked (docs/MCP.md)
#include <optional>
#include <set>

#include "check.h"
#include "mcp.h"
#include "x4/error.h"

using nlohmann::json;

namespace {

struct Asked {
    std::string method;
    json params;
};

struct FakeLink final : x4host::McpLink {
    std::vector<Asked>& asked;
    bool window;
    FakeLink(std::vector<Asked>& a, bool w) : asked(a), window(w) {}
    bool in_editor() const override { return window; }
    json call(const std::string& method, const json& params) override {
        asked.push_back({method, params});
        if (method == "editor.state") return {{"unsaved", {"entity:ware:cells"}}};
        if (method == "files.merged") return {{"text", "<a>\n<b/>\n<c/>\n<c/>\n</a>\n"}};
        if (method == "entity.list") return json::array({{{"id", "cells"}, {"name", "Energy Cells"}, {"modified", true}}, {{"id", "ice"}, {"name", "Ice"}}});
        if (method == "map.get") return {{"clusters", json::array({{{"name", "A"}}, {{"name", "B"}}})}, {"blob", std::string(9000, 'x')}};
        if (method == "script.list") {
            json out = json::array();
            for (int i = 0; i < 100; ++i) out.push_back({{"id", std::to_string(i)}, {"name", std::string(2000, 'a') + " b"}});
            return out;
        }
        if (method == "ui.saveMenu") return {{"error", {{"text", "Row %1 does nothing"}, {"args", {4}}}}};
        return json::array();
    }
};

struct Server {
    std::vector<Asked> asked;
    x4host::McpServer server;
    explicit Server(bool window = false) : server([this, window](const std::string&) { return std::make_unique<FakeLink>(asked, window); }) {}
    json tool(const std::string& name, json args = json::object()) {
        return server.handle({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", name}, {"arguments", std::move(args)}}}})->at("result");
    }
    static std::string text(const json& r) { return r.at("content")[0].at("text"); }
};

}  // namespace

TEST(mcp_protocol) {
    Server s;
    auto hello = json::parse(s.server.handle_line(R"({"jsonrpc":"2.0","id":"a","method":"initialize","params":{"protocolVersion":"2025-03-26"}})"));
    CHECK_EQ(hello["id"].get<std::string>(), std::string("a"));
    CHECK_EQ(hello["result"]["protocolVersion"].get<std::string>(), std::string("2025-03-26"));
    auto other = json::parse(s.server.handle_line(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"1999-01-01"}})"));
    CHECK_EQ(other["result"]["protocolVersion"].get<std::string>(), std::string("2025-11-25"));
    CHECK(s.server.handle_line(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());
    CHECK_EQ(json::parse(s.server.handle_line("{nonsense"))["error"]["code"].get<int>(), -32700);
    CHECK_EQ(json::parse(s.server.handle_line("[1]"))["error"]["code"].get<int>(), -32600);
    CHECK_EQ(json::parse(s.server.handle_line(R"({"id":2,"method":"x"})"))["error"]["code"].get<int>(), -32601);
    CHECK(json::parse(s.server.handle_line(R"({"id":2,"method":"tools/call","params":{}})"))["result"]["isError"].get<bool>());
    CHECK(s.asked.empty());
}

TEST(mcp_tools_are_described_once_and_whole) {
    std::set<std::string> names;
    for (auto& t : x4host::mcp_tools()) {
        CHECK(names.insert(t["name"]).second);
        CHECK(!t["description"].get<std::string>().empty());
        for (auto& n : t["inputSchema"].value("required", json::array())) CHECK(t["inputSchema"]["properties"].contains(n.get<std::string>()));
    }
    std::set<std::string> methods;
    for (auto& m : x4host::mcp_methods()) CHECK(methods.insert(m.name).second);
}

TEST(mcp_values_in_short_form) {
    const json rows = {{"rows", {{{"ware", {{"text", "ice"}}}, {"amount", {{"text", "5"}}}}}}};
    CHECK(x4host::plain_value(rows) == json::parse(R"([{"ware":"ice","amount":"5"}])"));
    CHECK(x4host::entity_value(json::parse(R"([{"ware":"ice","amount":5}])")) == rows);
    CHECK(x4host::plain_value({{"text", "{1,2}"}, {"display", "Ice"}}) == json({{"text", "{1,2}"}, {"display", "Ice"}}));
    CHECK(x4host::entity_value(true) == json({{"text", "true"}}));
    CHECK(x4host::entity_value(nullptr) == json({{"text", ""}}));
    CHECK_THROWS(x4host::entity_value(json::parse("[1]")));
    CHECK_THROWS(x4host::entity_value(json::parse(R"([{"a":[{"a":[{"a":[{"a":[{"a":[{"a":1}]}]}]}]}]}])")));
}

TEST(mcp_tools_ask_for_what_they_say) {
    Server s;
    s.tool("entity_save", {{"kind", "ware"}, {"id", "cells"}, {"changes", {{"price_average", 20}}}});
    CHECK_EQ(s.asked.back().method, std::string("entity.save"));
    CHECK(s.asked.back().params["changes"] == json::parse(R"({"price_average":{"text":"20"}})"));
    s.tool("entity_save", {{"kind", "ware"}, {"id", "cells"}, {"changes", {{"price_average", 20}}}, {"preview", true}});
    CHECK_EQ(s.asked.back().method, std::string("entity.preview"));

    auto list = json::parse(Server::text(s.tool("entity_list", {{"kind", "ware"}, {"mine", true}})));
    CHECK_EQ(list["total"].get<int>(), 1);
    list = json::parse(Server::text(s.tool("entity_list", {{"kind", "ware"}, {"limit", 1}})));
    CHECK_EQ(list["next"].get<int>(), 1);

    s.tool("file_write", {{"path", "x.xml"}, {"old", "<b/>"}, {"new", "<d/>"}});
    CHECK_EQ(s.asked.back().params["text"].get<std::string>(), std::string("<a>\n<d/>\n<c/>\n<c/>\n</a>\n"));
    const auto before = s.asked.size();
    CHECK(s.tool("file_write", {{"path", "x.xml"}, {"old", "<c/>"}, {"new", ""}})["isError"].get<bool>());  // there twice
    CHECK(s.tool("file_write", {{"path", "x.xml"}, {"old", "<z/>"}, {"new", ""}})["isError"].get<bool>());
    CHECK(s.tool("file_write", {{"path", "x.xml"}, {"old", "<b/>"}, {"new", ""}, {"text", "y"}})["isError"].get<bool>());
    CHECK_EQ(s.asked.size(), before + 2);  // (they only read)

    CHECK(Server::text(s.tool("x4_query", {{"method", "map.get"}})).size() < 1000);  // the long data is left out
    CHECK_EQ(json::parse(Server::text(s.tool("x4_query", {{"method", "map.get"}, {"part", "clusters"}, {"find", "b"}})))["total"].get<int>(), 1);
}

TEST(mcp_long_lists_stay_whole) {
    Server s;
    const auto a = json::parse(Server::text(s.tool("script_list", {{"limit", 100}})));
    const auto next = a["next"].get<int>();
    CHECK(next > 10 && next < 100);
    const auto b = json::parse(Server::text(s.tool("script_list", {{"from", next}})));
    CHECK_EQ(b["rows"][0]["id"].get<std::string>(), std::to_string(next));
}

TEST(mcp_says_refusals_as_sentences) {
    Server s;
    const auto r = s.tool("x4_call", {{"method", "ui.saveMenu"}});
    CHECK(r["isError"].get<bool>());
    CHECK_EQ(Server::text(r), std::string("Row 4 does nothing"));
}

TEST(mcp_refuses_what_is_the_users) {
    Server s(true);
    CHECK(s.tool("mod_open", {{"folder", "C:/x"}})["isError"].get<bool>());  // unsaved changes in the window
    CHECK_EQ(s.asked.back().method, std::string("editor.state"));
    CHECK(s.tool("x4_call", {{"method", "project.close"}})["isError"].get<bool>());
    CHECK_EQ(s.asked.back().method, std::string("editor.state"));
    const auto before = s.asked.size();
    CHECK(s.tool("x4_query", {{"method", "entity.save"}})["isError"].get<bool>());  // it writes
    CHECK(s.tool("x4_call", {{"method", "dialog.pickFile"}})["isError"].get<bool>());
    CHECK(s.tool("x4_call", {{"method", "capture.allow"}})["isError"].get<bool>());
    CHECK(s.tool("entity_get", {{"kind", "ware"}, {"id", "x"}, {"nonsense", 1}})["isError"].get<bool>());
    CHECK_EQ(s.asked.size(), before);
}
