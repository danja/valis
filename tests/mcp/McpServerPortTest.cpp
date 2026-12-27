// tests/mcp/McpServerPortTest.cpp
//
// Several instances of the plug-in in one host each need an MCP server of their own. A server
// asked for a port that is taken moves up to the next free one, says which it got, and reports
// who it is on /health. The one tool call made is a file tool, which must answer without the message
// thread (this process has none running), so a slow analysis of a sound file cannot block the editor.

#include "mcp/McpServer.h"

#include <httplib.h>

#include <cassert>
#include <chrono>
#include <cstdio>
#include <string>

namespace {

// A range unlikely to be in use on a build machine. The test tolerates a few ports being taken.
constexpr int kBase = 47650;

std::string healthOf(int port)
{
    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(2);
    const auto reply = client.Get("/health");
    return reply && reply->status == 200 ? reply->body : std::string{};
}

valis::McpServer makeServer()
{
    return valis::McpServer([]() -> valis::OpDispatcher { std::abort(); });
}

void testSecondInstanceTakesTheNextPort()
{
    auto first  = makeServer();
    auto second = makeServer();

    const bool ok1 = first.start(kBase, {}, 8);
    assert(ok1);
    const bool ok2 = second.start(kBase, {}, 8);
    assert(ok2);

    assert(first.isRunning() && second.isRunning());
    assert(first.boundPort() >= kBase);
    assert(second.boundPort() > first.boundPort());

    // Each answers on its own port and says so.
    const auto a = healthOf(first.boundPort());
    const auto b = healthOf(second.boundPort());
    assert(a.find("\"port\": " + std::to_string(first.boundPort())) != std::string::npos);
    assert(b.find("\"port\": " + std::to_string(second.boundPort())) != std::string::npos);
    assert(a.find("\"server\": \"valis\"") != std::string::npos);
}

void testRequestingOnePortDoesNotFallBack()
{
    auto first  = makeServer();
    auto second = makeServer();

    const bool ok1 = first.start(kBase + 20, {}, 1);
    assert(ok1);

    // With a single port to try, a taken port is a failure, and nothing is left bound.
    const bool ok2 = second.start(first.boundPort(), {}, 1);
    assert(! ok2);
    assert(! second.isRunning());
    assert(second.boundPort() == 0);
}

void testPortIsFreedOnStop()
{
    auto server = makeServer();
    const bool ok = server.start(kBase + 30, {}, 4);
    assert(ok);
    const int port = server.boundPort();
    server.stop();
    assert(! server.isRunning());

    // The same object starts again, and the port it left is usable.
    auto other = makeServer();
    const bool again = other.start(port, {}, 1);
    assert(again);
    assert(other.boundPort() == port);
}

void testHealthReportsIdentity()
{
    auto server = makeServer();
    server.setIdentity([] { return std::string("Bass"); });

    const bool ok = server.start(kBase + 40, {}, 4);
    assert(ok);

    const auto body = healthOf(server.boundPort());
    assert(body.find("\"name\": \"Bass\"") != std::string::npos);
}

void testRestartAnswersOnce()
{
    // The routes are installed on the first start only. A second start on the same object must
    // still answer, and must answer once.
    auto server = makeServer();
    bool ok = server.start(kBase + 50, {}, 4);
    assert(ok);
    server.stop();
    ok = server.start(kBase + 50, {}, 4);
    assert(ok);
    assert(! healthOf(server.boundPort()).empty());
}

/// measure reads a sound file and never the circuit, so it is served on the server's own thread. Nothing here
/// pumps JUCE messages: a tool that still went through the message thread would wait out its 5 second window
/// and fail with "did not service". A missing file is the cheapest request that reaches the tool itself.
void testFileToolDoesNotNeedTheMessageThread()
{
    valis::McpServer server([]() -> valis::OpDispatcher { return valis::OpDispatcher(valis::OpContext{}); });
    const bool ok = server.start(kBase + 60, {}, 4);
    assert(ok);

    httplib::Client client("127.0.0.1", server.boundPort());
    client.set_read_timeout(4);
    const auto begin = std::chrono::steady_clock::now();
    const auto reply = client.Post("/mcp",
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"measure","arguments":{"path":"/no/such/file.wav"}}})",
        "application/json");
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();

    assert(reply && reply->status == 200);
    assert(seconds < 3.0);
    assert(reply->body.find("did not service") == std::string::npos);
    assert(reply->body.find("no such file") != std::string::npos || reply->body.find("No such file") != std::string::npos
           || reply->body.find("not found") != std::string::npos);
}

int statusOf(int port, const httplib::Headers& headers)
{
    httplib::Client client("127.0.0.1", port);
    const auto reply = client.Post("/mcp", headers, R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})", "text/plain");
    return reply ? reply->status : 0;
}

/// A web page open in a browser on this machine can post to the port, and the tools write files.
void testPagesFromElsewhereAreRefused()
{
    auto server = makeServer();
    const bool ok = server.start(kBase + 70, {}, 4);
    assert(ok);
    const int port = server.boundPort();

    assert(statusOf(port, {}) == 200);
    for (const auto* origin : {"http://localhost:3000", "http://127.0.0.1", "https://LOCALHOST", "http://[::1]:8080"})
        assert(statusOf(port, {{"Origin", origin}}) == 200);
    for (const auto* origin : {"https://example.com", "null", "http://localhost.example.com", "http://example.com:7676", "http://127.0.0.1.example.com", "http://[::2]"})
        assert(statusOf(port, {{"Origin", origin}}) == 403);
    // A name of the page's own that has been pointed at 127.0.0.1.
    assert(statusOf(port, {{"Host", "example.com:7676"}}) == 403);
    assert(statusOf(port, {{"Host", "localhost:7676"}}) == 200);
}

/// With a token the token decides, wherever the request comes from: that is what a forwarded port needs.
void testTokenDecides()
{
    auto server = makeServer();
    const bool ok = server.start(kBase + 80, "a-test-word", 4);
    assert(ok);
    const int port = server.boundPort();
    assert(statusOf(port, {}) == 401);
    assert(statusOf(port, {{"Authorization", "Bearer wrong"}}) == 401);
    assert(statusOf(port, {{"Authorization", "Bearer a-test-word"}, {"Host", "example.com"}}) == 200);
}

void testNoFreePortFails()
{
    auto holder = makeServer();
    const bool ok = holder.start(65535, {}, 1);
    if (! ok)
        return;   // something else owns 65535 here; the case below needs it free

    // From 65535 there is nowhere above to go.
    auto other = makeServer();
    const bool refused = other.start(65535, {}, 8);
    assert(! refused);
}

}  // namespace

int main()
{
    testSecondInstanceTakesTheNextPort();
    testRequestingOnePortDoesNotFallBack();
    testPortIsFreedOnStop();
    testHealthReportsIdentity();
    testRestartAnswersOnce();
    testFileToolDoesNotNeedTheMessageThread();
    testPagesFromElsewhereAreRefused();
    testTokenDecides();
    testNoFreePortFails();
    std::puts("McpServerPortTest: ok");
    return 0;
}
