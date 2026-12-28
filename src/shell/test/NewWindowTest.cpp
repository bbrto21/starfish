/*
 * Copyright (c) 2026-present Samsung Electronics Co., Ltd
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
 *  USA
 */

// Pages ask the embedder for new windows, and the embedder adopts the
// window the engine created into a container it makes with any Create
// function (WebContainer::AdoptNewWindow).
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps

#include "ShellConfig.h"

#include "gtest/gtest.h"

#include "LWEWebView.h"
#include "Window.h"

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace StarfishShell {

// Defined in WebContainerTest.cpp.
LWE::WebContainer::WebContainerArguments getWebContainerArgs();
LWE::WebContainer::RendererGLConfiguration getRendererConfig(Window* window);

namespace {

    const char* kDirectory = "/tmp/starfish_new_window/";

    // Serves the files of kDirectory over HTTP on the loopback interface.
    // Pages loaded from it share an origin, which file: pages never do, so
    // an opener can reach into the windows it opened.
    class LoopbackServer {
    public:
        LoopbackServer()
        {
            m_socket = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_in address = {};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            socklen_t length = sizeof(address);
            if (bind(m_socket, reinterpret_cast<sockaddr*>(&address), length) ||
                listen(m_socket, 16) ||
                getsockname(m_socket, reinterpret_cast<sockaddr*>(&address),
                            &length)) {
                return;
            }
            m_port = ntohs(address.sin_port);
            m_thread = std::thread([this] { serve(); });
        }

        ~LoopbackServer()
        {
            // Wakes the accept() of serve() with an error.
            shutdown(m_socket, SHUT_RDWR);
            if (m_thread.joinable()) {
                m_thread.join();
            }
            close(m_socket);
        }

        int port() const
        {
            return m_port;
        }

        // The Referer header of the last request for `path`, empty when it
        // had none.
        std::string referer(const std::string& path)
        {
            std::lock_guard<std::mutex> lock(m_lock);
            for (const auto& entry : m_referers) {
                if (entry.first == path) {
                    return entry.second;
                }
            }
            return "";
        }

        // Whether the page itself was asked for, not only its header.
        bool isAskedFor(const std::string& path)
        {
            std::lock_guard<std::mutex> lock(m_lock);
            return std::find(m_pages.begin(), m_pages.end(), path) !=
                   m_pages.end();
        }

    private:
        void remember(const std::string& path, const std::string& request)
        {
            std::string referer;
            size_t start = request.find("\r\nReferer: ");
            if (start != std::string::npos) {
                start += strlen("\r\nReferer: ");
                referer =
                    request.substr(start, request.find("\r\n", start) - start);
            }
            std::lock_guard<std::mutex> lock(m_lock);
            if (request.compare(0, 4, "GET ") == 0) {
                m_pages.push_back(path);
            }
            for (auto& entry : m_referers) {
                if (entry.first == path) {
                    entry.second = referer;
                    return;
                }
            }
            m_referers.emplace_back(path, referer);
        }

        void serve()
        {
            for (;;) {
                int client = accept(m_socket, nullptr, nullptr);
                if (client < 0) {
                    return;
                }
                char buffer[4096];
                ssize_t length = recv(client, buffer, sizeof(buffer), 0);
                // The window of the request was closed before it was sent.
                if (length <= 0) {
                    close(client);
                    continue;
                }
                // "GET /<path>[?<query>] HTTP/1.1"
                std::string request(buffer, length);
                size_t start = request.find(' ');
                size_t end = request.find_first_of(" ?", start + 1);
                std::string path =
                    start != std::string::npos && end != std::string::npos
                        ? request.substr(start + 1, end - start - 1)
                        : "/";
                remember(path, request);
                // A response that is still under way a while later.
                if (path.find("slow") != std::string::npos) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(700));
                }
                // A connection lost before the page arrived.
                if (path.find("broken") != std::string::npos &&
                    request.compare(0, 4, "GET ") == 0) {
                    close(client);
                    continue;
                }
                // "/redirect?<url>" answers with a redirection to <url>.
                if (path == "/redirect") {
                    size_t query = end + 1;
                    std::string response =
                        "HTTP/1.1 302 Found\r\nLocation: " +
                        request.substr(query,
                                       request.find(' ', query) - query) +
                        "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    send(client, response.data(), response.size(),
                         MSG_NOSIGNAL);
                    close(client);
                    continue;
                }
                std::ifstream file(std::string(kDirectory) + path);
                std::string body((std::istreambuf_iterator<char>(file)),
                                 std::istreambuf_iterator<char>());
                std::string response =
                    std::string("HTTP/1.1 ") +
                    (file ? "200 OK" : "404 Not Found") +
                    "\r\nContent-Type: text/html\r\nCache-Control: no-store"
                    "\r\nContent-Length: " +
                    std::to_string(body.size()) +
                    "\r\nConnection: close\r\n\r\n" + body;
                size_t sent = 0;
                // The page starts to arrive, and ends a while later.
                if (path.find("trickle") != std::string::npos) {
                    sent = response.size() - body.size() / 2;
                    send(client, response.data(), sent, MSG_NOSIGNAL);
                    std::this_thread::sleep_for(std::chrono::milliseconds(700));
                }
                send(client, response.data() + sent, response.size() - sent,
                     MSG_NOSIGNAL);
                close(client);
            }
        }

        int m_socket = -1;
        int m_port = 0;
        std::thread m_thread;
        std::mutex m_lock;
        std::vector<std::pair<std::string, std::string>> m_referers;
        std::vector<std::string> m_pages;
    };

    void write(const std::string& path, const std::string& html)
    {
        std::ofstream(std::string(kDirectory) + path) << html;
    }

    // What the handler was asked. The request is valid only during the
    // handler, so the test keeps a copy.
    struct Request {
        std::string url;
        std::string name;
        bool popup = false;
        bool noopener = false;
        bool hasLeft = false, hasTop = false, hasWidth = false,
             hasHeight = false;
        int left = 0, top = 0, width = 0, height = 0;

        explicit Request(const LWE::WindowOpenRequest& request)
            : url(request.GetURL())
            , name(request.GetTargetName())
            , popup(request.IsPopup())
            , noopener(request.IsNoOpener())
        {
            hasLeft = request.GetLeft(left);
            hasTop = request.GetTop(top);
            hasWidth = request.GetWidth(width);
            hasHeight = request.GetHeight(height);
        }
    };

    // What the new window handler of a test does with a request.
    enum class Answer {
        Refuse,     // returns false
        AdoptNow,   // adopts inside the handler, then returns true
        AdoptLater, // returns true; the test adopts or discards later
    };

} // namespace

// One GL opener on a loopback HTTP origin, in the default (single thread)
// mode, where the new window handler runs on the thread that called into
// the engine.
class NewWindowTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        mkdir(kDirectory, 0700);
        LWE::LWE::Initialize(kDirectory);
        m_window = Window::create();
        m_window->setInitHint(HINT_VISIBLE, 0);
        m_window->init("Starfish", 800, 600);
        m_server.reset(new LoopbackServer());
        ASSERT_NE(0, m_server->port());
        m_opener = create();
        ASSERT_TRUE(m_opener);
    }

    void TearDown() override
    {
        for (LWE::WebContainer::NewWindowID id : m_pending) {
            LWE::WebContainer::DiscardNewWindow(id);
        }
        m_pending.clear();
        // Popups first: the opener holds the group they belong to.
        while (!m_containers.empty()) {
            destroy(m_containers.back());
        }
        spin(0.1);
        delete m_window;
        m_window = nullptr;
        LWE::LWE::Finalize();
        m_server.reset();
        m_otherServer.reset();
    }

    LWE::WebContainer* create(const LWE::WebContainer::WebContainerArguments&
                                  args = getWebContainerArgs())
    {
        LWE::WebContainer* container =
            LWE::WebContainer::CreateGL(args, getRendererConfig(m_window));
        if (container) {
            m_containers.push_back(container);
        }
        return container;
    }

    void destroy(LWE::WebContainer* container)
    {
        auto it =
            std::find(m_containers.begin(), m_containers.end(), container);
        ASSERT_NE(m_containers.end(), it);
        m_containers.erase(it);
        if (container == m_opener) {
            m_opener = nullptr;
        }
        container->Destroy();
    }

    // The container a window was adopted into is destroyed when its page
    // calls window.close(), as an embedder usually does.
    void destroyOnClose(LWE::WebContainer* container)
    {
        container->RegisterOnCloseWindowHandler(
            [this](LWE::WebContainer* closing) { destroy(closing); });
    }

    // Answers every request of the opener with `answer`. With AdoptNow,
    // `setUp` runs on each adopted container inside create, before its
    // first load.
    void answer(Answer answer,
                std::function<void(LWE::WebContainer*)> setUp = nullptr)
    {
        m_opener->RegisterOnNewWindowHandler(
            [this, answer, setUp](LWE::WebContainer* opener,
                                  const LWE::WindowOpenRequest& request,
                                  LWE::WebContainer::NewWindowID id) {
                EXPECT_EQ(m_opener, opener);
                m_requests.emplace_back(request);
                m_ids.push_back(id);
                switch (answer) {
                case Answer::Refuse:
                    return false;
                case Answer::AdoptNow:
                    EXPECT_TRUE(adopt(id, setUp));
                    return true;
                case Answer::AdoptLater:
                    m_pending.push_back(id);
                    return true;
                }
                return false;
            });
        // Handler registration may be queued like the other handlers.
        spin(0.1);
    }

    // Adopts `id` into a new GL container; `setUp` runs on it before its
    // first load. The container is destroyed when its page closes it.
    bool adopt(LWE::WebContainer::NewWindowID id,
               std::function<void(LWE::WebContainer*)> setUp = nullptr,
               const LWE::WebContainer::WebContainerArguments& args =
                   getWebContainerArgs())
    {
        LWE::WebContainer* created = nullptr;
        bool adopted = LWE::WebContainer::AdoptNewWindow(id, [&] {
            created = create(args);
            ASSERT_TRUE(created);
            destroyOnClose(created);
            if (setUp) {
                setUp(created);
            }
        });
        m_pending.erase(std::remove(m_pending.begin(), m_pending.end(), id),
                        m_pending.end());
        if (adopted) {
            m_adopted.push_back(created);
        }
        return adopted;
    }

    std::string http(const std::string& path)
    {
        return "http://127.0.0.1:" + std::to_string(m_server->port()) + "/" +
               path;
    }

    // The same files as http(), served from another origin.
    std::string otherOrigin(const std::string& path)
    {
        if (!m_otherServer) {
            m_otherServer.reset(new LoopbackServer());
        }
        return "http://127.0.0.1:" + std::to_string(m_otherServer->port()) +
               "/" + path;
    }

    // Loads `path`, served with `html`, into the opener and waits for it.
    void serveOpener(const std::string& html)
    {
        write("opener.html", html);
        m_opener->LoadURL(http("opener.html"));
        ASSERT_TRUE(spinUntil(m_opener,
                              "document.readyState == 'complete' "
                              "&& location.pathname == "
                              "'/opener.html'"));
    }

    std::string eval(const std::string& script)
    {
        return m_opener->EvaluateJavaScript(script);
    }

    void spin(double seconds = 0.5)
    {
        m_window->appLoop()->start(seconds);
    }

    // Runs the loop until `condition` holds in `container`'s page.
    bool spinUntil(LWE::WebContainer* container, const std::string& condition,
                   double seconds = 10)
    {
        auto end = std::chrono::steady_clock::now() +
                   std::chrono::duration<double>(seconds);
        for (;;) {
            if (container->EvaluateJavaScript(
                    "(function() { try { return String(!!(" + condition +
                    ")); } catch (e) { return 'false'; } })()") == "true") {
                return true;
            }
            if (std::chrono::steady_clock::now() >= end) {
                return false;
            }
            spin(0.02);
        }
    }

    Window* m_window = nullptr;
    std::unique_ptr<LoopbackServer> m_server;
    std::unique_ptr<LoopbackServer> m_otherServer;
    LWE::WebContainer* m_opener = nullptr;
    // Every container alive, the opener first.
    std::vector<LWE::WebContainer*> m_containers;
    // Containers that adopted a window, in order.
    std::vector<LWE::WebContainer*> m_adopted;
    std::vector<Request> m_requests;
    std::vector<LWE::WebContainer::NewWindowID> m_ids;
    // Windows the handler left for later that are not adopted or
    // discarded yet.
    std::vector<LWE::WebContainer::NewWindowID> m_pending;
};

// --- Refusing ---

// Without a handler the user agent creates no navigable: window.open()
// returns null, and a link or form whose target names no window navigates
// the container itself (the rules for choosing a navigable allow the
// current one).
TEST_F(NewWindowTest, WithoutHandlerOpenReturnsNull)
{
    write("child.html", "<p>child</p>");
    serveOpener("<a target=_blank href=child.html>a</a>");
    EXPECT_EQ("null", eval("String(window.open('child.html', 'c'))"));
    EXPECT_EQ("null", eval("String(window.open())"));
    spin();
    EXPECT_EQ(1u, m_containers.size());
    EXPECT_EQ(http("opener.html"), m_opener->GetURL());

    eval("document.querySelector('a').click()");
    EXPECT_TRUE(spinUntil(m_opener, "location.pathname == '/child.html'"));
}

// Targets that name a window the page already has need no handler.
TEST_F(NewWindowTest, WithoutHandlerLinksFindTheWindowTheirTargetNames)
{
    write("child.html", "<p>child</p>");
    struct {
        const char* from; // the window the link is in
        const char* target;
        const char* navigated;
    } cases[] = {
        { "window", "kid", "frames[0]" },
        { "window", "_top", "window" },
        { "window", "nobody", "window" },
        { "window", "_blank", "window" },
        { "frames[0]", "_top", "window" },
        { "frames[0]", "_parent", "window" },
        { "frames[0]", "kid", "frames[0]" },
        { "frames[0]", "nobody", "frames[0]" },
    };
    for (const char* tag : { "a", "area" }) {
        for (const auto& each : cases) {
            SCOPED_TRACE(std::string(tag) + " in " + each.from + " target " +
                         each.target);
            std::string link =
                std::string("<") + tag +
                " id=link href=child.html target=" + each.target + "></" + tag +
                ">";
            write("frame.html", link);
            serveOpener("<iframe name=kid src=frame.html></iframe>" + link);
            eval(std::string(each.from) +
                 ".document.getElementById('link').click()");
            EXPECT_TRUE(spinUntil(m_opener,
                                  std::string(each.navigated) +
                                      ".location.pathname == '/child.html'",
                                  3));
            EXPECT_EQ(std::string(each.navigated) == "window" ? "/child.html"
                                                              : "/opener.html",
                      eval("location.pathname"));
            m_opener->LoadURL("about:blank");
            ASSERT_TRUE(spinUntil(m_opener, "location.protocol == 'about:'"));
        }
    }
    EXPECT_EQ(1u, m_containers.size());
}

TEST_F(NewWindowTest, RefusingHandlerMakesOpenReturnNull)
{
    answer(Answer::Refuse);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("null", eval("String(window.open('child.html'))"));
    ASSERT_EQ(1u, m_requests.size());
    EXPECT_EQ(http("child.html"), m_requests[0].url);
    spin();
    EXPECT_EQ(1u, m_containers.size());
    EXPECT_EQ(http("opener.html"), m_opener->GetURL());
}

// A URL that does not parse throws before any window is asked for.
TEST_F(NewWindowTest, InvalidURLThrowsWithoutAsking)
{
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("SyntaxError", eval("try { window.open('http://a:99999') } "
                                  "catch (e) { e.name }"));
    EXPECT_EQ(0u, m_requests.size());
}

// --- The request ---

TEST_F(NewWindowTest, RequestCarriesTargetAndFeatures)
{
    answer(Answer::Refuse);
    serveOpener("<p>opener</p>");
    eval(
        "window.open('child.html', 'c1', "
        "'popup,left=10,top=20,width=300,height=200')");
    eval("window.open()");
    eval("window.open('', '', 'width=abc,height=-200')");
    ASSERT_EQ(3u, m_requests.size());

    const Request& full = m_requests[0];
    EXPECT_EQ(http("child.html"), full.url);
    EXPECT_EQ("c1", full.name);
    EXPECT_TRUE(full.popup);
    EXPECT_FALSE(full.noopener);
    EXPECT_TRUE(full.hasLeft);
    EXPECT_EQ(10, full.left);
    EXPECT_TRUE(full.hasTop);
    EXPECT_EQ(20, full.top);
    EXPECT_TRUE(full.hasWidth);
    EXPECT_EQ(300, full.width);
    EXPECT_TRUE(full.hasHeight);
    EXPECT_EQ(200, full.height);

    const Request& bare = m_requests[1];
    EXPECT_EQ("", bare.url);
    EXPECT_EQ("_blank", bare.name);
    EXPECT_FALSE(bare.popup);
    EXPECT_FALSE(bare.hasLeft);
    EXPECT_FALSE(bare.hasTop);
    EXPECT_FALSE(bare.hasWidth);
    EXPECT_FALSE(bare.hasHeight);

    // An invalid size is none, a negative one the smallest there is.
    EXPECT_FALSE(m_requests[2].hasWidth);
    EXPECT_TRUE(m_requests[2].hasHeight);
    EXPECT_EQ(1, m_requests[2].height);
}

// noopener and noreferrer are removed from the features before the popup
// check, so on their own they ask for no popup; window.open() returns null
// for them even though a window opens.
TEST_F(NewWindowTest, NoopenerOpensAWindowButReturnsNull)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("null",
              eval("String(window.open('child.html', '', 'noopener'))"));
    ASSERT_EQ(1u, m_requests.size());
    EXPECT_TRUE(m_requests[0].noopener);
    EXPECT_FALSE(m_requests[0].popup);
    ASSERT_EQ(1u, m_adopted.size());
    EXPECT_TRUE(spinUntil(m_adopted[0], "window.ready"));
    EXPECT_EQ("null", m_adopted[0]->EvaluateJavaScript("String(opener)"));
}

// <a target=_blank> implies noopener unless rel=opener says otherwise.
TEST_F(NewWindowTest, BlankTargetLinksAndFormsAskTheHandler)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener(
        "<a target=_blank href=child.html>a</a>"
        "<a target=_blank rel=opener href=child.html>b</a>"
        "<form target=named action=child.html></form>");
    eval("document.querySelectorAll('a')[0].click()");
    eval("document.querySelectorAll('a')[1].click()");
    eval("document.forms[0].submit()");
    spin();
    ASSERT_EQ(3u, m_requests.size());
    EXPECT_EQ(http("child.html"), m_requests[0].url);
    EXPECT_EQ("_blank", m_requests[0].name);
    EXPECT_TRUE(m_requests[0].noopener);
    EXPECT_FALSE(m_requests[1].noopener);
    EXPECT_EQ("named", m_requests[2].name);
    ASSERT_EQ(3u, m_adopted.size());
    for (LWE::WebContainer* adopted : m_adopted) {
        EXPECT_TRUE(spinUntil(adopted, "window.ready"));
    }
    EXPECT_EQ("null", m_adopted[0]->EvaluateJavaScript("String(opener)"));
    EXPECT_EQ("true",
              m_adopted[1]->EvaluateJavaScript("String(opener !== null)"));
    EXPECT_EQ(http("opener.html"), m_opener->GetURL());
}

// --- Adopting inside the handler ---

// The embedder adopts at once, as on an embedder whose UI runs on the
// engine's thread: window.open() returns with a container attached.
TEST_F(NewWindowTest, AdoptInsideHandler)
{
    write("child.html",
          "<title>child</title>"
          "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("[object Window]",
              eval("window.w = window.open('child.html'); String(w)"));
    ASSERT_EQ(1u, m_adopted.size());
    EXPECT_EQ("false", eval("String(w.closed)"));
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_EQ("child", eval("w.document.title"));
    EXPECT_EQ("true", eval("String(w.opener === window)"));
    EXPECT_EQ(http("child.html"), m_adopted[0]->GetURL());
    EXPECT_EQ("true",
              m_adopted[0]->EvaluateJavaScript("String(opener !== null)"));
}

// --- Adopting later ---

// The first load waits for adoption, so what create gives the container
// (handlers, JavaScript interfaces, settings) applies to it from the start.
TEST_F(NewWindowTest, FirstLoadStartsWhenCreateReturns)
{
    write("child.html",
          "<script>window.ready = true;"
          "window.ua = navigator.userAgent;"
          "window.echoed = window.embedder ? embedder.echo('first') : '';"
          "</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("[object Window]",
              eval("window.w = window.open('child.html'); String(w)"));
    ASSERT_EQ(1u, m_pending.size());

    // Pending: an empty initial document the opener can already reach,
    // and no load of child.html.
    spin(1);
    EXPECT_EQ("false", eval("String(w.closed)"));
    EXPECT_EQ("about:blank", eval("w.location.href"));
    EXPECT_EQ("undefined", eval("String(w.ready)"));

    std::vector<std::string> started;
    std::vector<std::string> echoed;
    ASSERT_TRUE(adopt(m_pending[0], [&](LWE::WebContainer* created) {
        created->RegisterOnPageStartedHandler(
            [&started](LWE::WebContainer*, const std::string& url) {
                started.push_back(url);
            });
        created->AddJavaScriptInterface("embedder", "echo",
                                        [&echoed](const std::string& value) {
                                            echoed.push_back(value);
                                            return value;
                                        });
        created->SetUserAgentString("NewWindowTest/1.0");
    }));
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    ASSERT_FALSE(started.empty());
    EXPECT_EQ(http("child.html"), started[0]);
    EXPECT_EQ("first", eval("w.echoed"));
    ASSERT_EQ(1u, echoed.size());
    EXPECT_EQ("NewWindowTest/1.0", eval("w.ua"));
}

// A URL given to open() or location of another window is relative to the
// document of the script that calls, and that document is the referrer. The
// other window, an empty one here, could not even resolve it.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps
TEST_F(NewWindowTest, URLForAnotherWindowIsRelativeToCaller)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    for (const char* navigation :
         { "w.open('child.html', '_self')", "w.location = 'child.html'",
           "w.location.href = 'child.html'", "w.location.assign('child.html')",
           "w.location.replace('child.html')",
           "w.document.location = 'child.html'" }) {
        SCOPED_TRACE(navigation);
        eval(std::string("window.w = window.open('about:blank');") +
             navigation);
        ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
        EXPECT_EQ(http("child.html"), eval("w.location.href"));
        EXPECT_EQ(http("opener.html"), eval("w.document.referrer"));
    }
    EXPECT_EQ("SyntaxError", eval("try { w.location = 'http://a:99999' } "
                                  "catch (e) { e.name }"));
    // A function of the other window is the one that navigates it, but the
    // script that was entered is still the caller's.
    write("go.html",
          "<script>var ready = true;"
          "var go = how => eval(how);</script>");
    for (const char* navigation :
         { "location = 'child.html?go'", "location.href = 'child.html?go'",
           "location.assign('child.html?go')",
           "location.replace('child.html?go')" }) {
        SCOPED_TRACE(navigation);
        eval("window.w = window.open('go.html')");
        ASSERT_TRUE(spinUntil(m_opener, "w.go"));
        eval(std::string("w.go(\"") + navigation + "\")");
        ASSERT_TRUE(spinUntil(m_opener, "w.ready && !w.go"));
        EXPECT_EQ(http("child.html?go"), eval("w.location.href"));
        EXPECT_EQ(http("go.html"), eval("w.document.referrer"));
    }
}

// A javascript: URL runs in the initial document, once the script that opened
// the window is done, and a string it results in becomes the page.
// https://html.spec.whatwg.org/multipage/browsing-the-web.html#navigate-to-a-javascript:-url
TEST_F(NewWindowTest, ScriptURLRunsInInitialDocument)
{
    serveOpener("<p>opener</p>");
    for (Answer when : { Answer::AdoptNow, Answer::AdoptLater }) {
        answer(when);
        eval("window.ran = undefined");
        EXPECT_EQ("undefined",
                  eval("window.w = window.open("
                       "'javascript:opener.ran = this.mark; void(0)');"
                       "w.mark = 'kept'; String(window.ran)"));
        eval(
            "window.v = window.open('javascript:"
            "%22<title>made</title><p id=made>%22 + 1 + %22</p>%22')");
        if (when == Answer::AdoptLater) {
            spin();
            EXPECT_EQ("undefined", eval("String(window.ran)"));
            ASSERT_EQ(2u, m_pending.size());
            ASSERT_TRUE(adopt(m_pending[0]));
            ASSERT_TRUE(adopt(m_pending[0]));
        }
        ASSERT_TRUE(spinUntil(m_opener, "window.ran"));
        EXPECT_EQ("kept", eval("window.ran"));
        EXPECT_EQ("kept", eval("w.mark"));
        ASSERT_TRUE(spinUntil(m_opener, "v.document.getElementById('made')"));
        EXPECT_EQ("made", eval("v.document.title"));
        EXPECT_EQ("about:blank", eval("v.location.href"));
    }
}

// create can make the container with other arguments; the adopted window
// takes their size, and keeps the opener's locale and time zone.
TEST_F(NewWindowTest, AdoptedWindowTakesSizeAndKeepsOpenersLocale)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_pending.size());

    LWE::WebContainer::WebContainerArguments args = getWebContainerArgs();
    args.width = 400;
    args.height = 300;
    args.locale = "en-US";
    args.timezoneID = "UTC";
    ASSERT_TRUE(adopt(m_pending[0], nullptr, args));
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_EQ("400", eval("String(w.innerWidth)"));
    EXPECT_EQ("300", eval("String(w.innerHeight)"));
    EXPECT_EQ(eval("navigator.language"), eval("w.navigator.language"));
    EXPECT_EQ(eval("String(new Date(0).getTimezoneOffset())"),
              eval("String(new w.Date(0).getTimezoneOffset())"));
}

// create that makes no container adopts nothing; the window stays pending
// and a later call can still adopt it.
TEST_F(NewWindowTest, CreateWithoutContainerLeavesWindowPending)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_pending.size());
    LWE::WebContainer::NewWindowID id = m_pending[0];

    bool ran = false;
    EXPECT_FALSE(LWE::WebContainer::AdoptNewWindow(id, [&] { ran = true; }));
    EXPECT_TRUE(ran);
    spin();
    EXPECT_EQ("false", eval("String(w.closed)"));
    EXPECT_EQ("undefined", eval("String(w.ready)"));

    EXPECT_TRUE(adopt(id));
    EXPECT_TRUE(spinUntil(m_opener, "w.ready"));
}

// --- A pending window goes away ---

class NewWindowGoneTest : public NewWindowTest {
protected:
    // Opens a pending window held by the opener as `w`.
    LWE::WebContainer::NewWindowID openPending()
    {
        eval("window.w = window.open('child.html')");
        EXPECT_EQ(1u, m_pending.size());
        return m_pending.empty() ? 0 : m_pending[0];
    }

    // The window cannot be adopted any more, and create does not run.
    void expectGone(LWE::WebContainer::NewWindowID id)
    {
        bool ran = false;
        EXPECT_FALSE(
            LWE::WebContainer::AdoptNewWindow(id, [&] { ran = true; }));
        EXPECT_FALSE(ran);
        m_pending.erase(std::remove(m_pending.begin(), m_pending.end(), id),
                        m_pending.end());
    }

    void SetUp() override
    {
        NewWindowTest::SetUp();
        write("child.html", "<script>window.ready = true;</script>");
        answer(Answer::AdoptLater);
        serveOpener("<p>opener</p>");
    }
};

TEST_F(NewWindowGoneTest, Discarded)
{
    LWE::WebContainer::NewWindowID id = openPending();
    LWE::WebContainer::DiscardNewWindow(id);
    EXPECT_EQ("true", eval("String(w.closed)"));
    spin();
    EXPECT_EQ("true", eval("String(w.closed)"));
    expectGone(id);
}

TEST_F(NewWindowGoneTest, ClosedByScript)
{
    LWE::WebContainer::NewWindowID id = openPending();
    eval("w.close()");
    // closed is true as soon as close() returns.
    EXPECT_EQ("true", eval("String(w.closed)"));
    spin();
    expectGone(id);
}

TEST_F(NewWindowGoneTest, ClosedByItsOwnScript)
{
    LWE::WebContainer::NewWindowID id = openPending();
    // A script-opened window may close itself, also while pending.
    eval("w.eval('window.close()')");
    spin();
    EXPECT_EQ("true", eval("String(w.closed)"));
    expectGone(id);
}

TEST_F(NewWindowGoneTest, OpenerDestroyed)
{
    LWE::WebContainer::NewWindowID id = openPending();
    destroy(m_opener);
    spin();
    expectGone(id);
}

TEST_F(NewWindowGoneTest, OpenerNavigatedAway)
{
    LWE::WebContainer::NewWindowID id = openPending();
    write("next.html", "<p>next</p>");
    // The window outlives the document that opened it; only its opener
    // relation to the next document is gone.
    m_opener->LoadURL(http("next.html"));
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/next.html'"));
    EXPECT_TRUE(adopt(id));
    ASSERT_EQ(1u, m_adopted.size());
    EXPECT_TRUE(spinUntil(m_adopted[0], "window.ready"));
}

// Ids are never reused: a gone window's id does not reach a later window.
TEST_F(NewWindowGoneTest, IdsAreNotReused)
{
    LWE::WebContainer::NewWindowID first = openPending();
    LWE::WebContainer::DiscardNewWindow(first);
    m_pending.clear();
    spin();
    LWE::WebContainer::NewWindowID second = openPending();
    EXPECT_NE(first, second);
    expectGone(first);
    EXPECT_EQ("false", eval("String(w.closed)"));
    EXPECT_TRUE(adopt(second));
}

// --- Limit on pending windows ---

// The count of pending windows per opener is bounded; past the bound
// window.open() returns null. The bound itself is not part of the API.
TEST_F(NewWindowTest, PendingWindowsAreBounded)
{
    // Pending windows cost about 0.5 MB each; this many must be refused
    // well before memory runs short.
    const int kAttempts = 100;
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    int opened = 0;
    for (int i = 0; i < kAttempts; i++) {
        if (eval("String(window.open('') !== null)") != "true") {
            break;
        }
        opened++;
    }
    EXPECT_GE(opened, 1);
    EXPECT_LT(opened, kAttempts);
    EXPECT_EQ(static_cast<size_t>(opened), m_pending.size());

    // Adopting one frees a place.
    ASSERT_TRUE(adopt(m_pending[0]));
    EXPECT_EQ("true", eval("String(window.open('') !== null)"));
}

// --- Opening without a URL ---

// With no URL, or about:blank, the new window keeps its initial
// about:blank document: there is no navigation that could replace what
// the opener writes into it, before or after adoption.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps
class NewWindowWithoutURLTest : public NewWindowTest {
protected:
    // Opens a window with `open`, writes into it, and adopts it inside
    // the handler or after it returned, as `when` says.
    void openWriteAndAdopt(Answer when, const std::string& open)
    {
        answer(when);
        serveOpener("<p>opener</p>");
        eval("window.w = " + open +
             ";"
             "w.document.title = 'written';"
             "w.document.body.innerHTML = '<p id=mark>mark</p>'");
        EXPECT_EQ("written", eval("w.document.title"));
        if (when == Answer::AdoptLater) {
            spin();
            ASSERT_EQ(1u, m_pending.size());
            ASSERT_TRUE(adopt(m_pending[0]));
        }
        ASSERT_EQ(1u, m_adopted.size());
        spin(1);
        EXPECT_EQ("false", eval("String(w.closed)"));
        EXPECT_EQ("about:blank", eval("w.location.href"));
        EXPECT_EQ("written", eval("w.document.title"));
        EXPECT_EQ("mark",
                  eval("w.document.getElementById('mark').textContent"));
        EXPECT_EQ("written", m_adopted[0]->GetTitle());
    }
};

TEST_F(NewWindowWithoutURLTest, NoURLAdoptedInsideHandler)
{
    openWriteAndAdopt(Answer::AdoptNow, "window.open()");
}

TEST_F(NewWindowWithoutURLTest, NoURLAdoptedLater)
{
    openWriteAndAdopt(Answer::AdoptLater, "window.open()");
}

TEST_F(NewWindowWithoutURLTest, AboutBlankAdoptedInsideHandler)
{
    openWriteAndAdopt(Answer::AdoptNow, "window.open('about:blank')");
}

TEST_F(NewWindowWithoutURLTest, AboutBlankAdoptedLater)
{
    openWriteAndAdopt(Answer::AdoptLater, "window.open('about:blank')");
}

// --- Closed windows ---

// A closed window has no navigable left, but script may still hold its
// WindowProxy, Document and functions.
class ClosedWindowTest : public NewWindowTest {
protected:
    // How the window is closed.
    enum class Close {
        ByOpener,   // the opener calls w.close()
        BySelf,     // the window's own script calls window.close()
        ByEmbedder, // the embedder destroys the container on its own
    };

    // Opens child.html as `w`, holds pieces of it, and closes it as `how`
    // says. The adopted container is destroyed by then.
    void openAndClose(Close how)
    {
        write("child.html",
              "<title>child</title><p>child</p>"
              "<form action='next.html'></form><a href='next.html'>a</a>"
              "<script>window.ready = true;"
              "window.navigateOpener = () => { opener.location.href = "
              "'next.html'; };</script>");
        write("next.html", "<p>next</p>");
        answer(Answer::AdoptNow);
        serveOpener("<p>opener</p>");
        eval("window.w = window.open('child.html')");
        ASSERT_EQ(1u, m_adopted.size());
        ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
        eval(
            "window.d = w.document; window.l = w.location;"
            "window.f = w.Object; window.g = w.setTimeout;"
            "window.n = w.navigateOpener; window.a = d.querySelector('a')");

        switch (how) {
        case Close::ByOpener:
            eval("w.close()");
            break;
        case Close::BySelf:
            eval("w.eval('window.close()')");
            break;
        case Close::ByEmbedder:
            destroy(m_adopted[0]);
            break;
        }
        spin();
        ASSERT_EQ(1u, m_containers.size());
        ASSERT_EQ("true", eval("String(w.closed)"));
    }

    void expectSafeToTouch()
    {
        const char* touches[] = {
            "w.document.body.appendChild(w.document.createElement('p'))",
            "d.body.innerHTML = '<p>x</p>'; d.body.offsetWidth",
            "d.body.getBoundingClientRect()",
            "d.querySelector('p').scrollIntoView()",
            "w.getComputedStyle(d.body).color",
            "d.title = 'x'; d.title",
            "w.location.href",
            "w.postMessage('x', '*')",
            "w.close()",
            "w.open('child.html')",
            "w.frames.length + w.length",
            "w.localStorage && w.localStorage.length",
            "new f()",
            "g.call(w, () => {}, 0)",
            "w.requestAnimationFrame(() => {})",
            "new w.XMLHttpRequest().open('GET', 'next.html')",
        };
        for (const char* touch : touches) {
            SCOPED_TRACE(touch);
            eval(std::string("try { ") + touch + " } catch (e) {}");
            spin(0.05);
            EXPECT_EQ("alive", eval("'alive'"));
        }
        spin();
        EXPECT_EQ(1u, m_containers.size());
        EXPECT_EQ("true", eval("String(w.closed)"));
    }

    // Nothing a closed window still holds may navigate the window that
    // held it or open a window.
    // https://html.spec.whatwg.org/multipage/browsing-the-web.html#navigate
    void expectCannotNavigateItsOpener()
    {
        // Each navigation below is wrapped in try; make sure what it uses
        // exists, so that a TypeError cannot pass for a refused navigation.
        ASSERT_EQ("true",
                  eval("String(a.localName == 'a' && "
                       "d.forms.length == 1 && typeof n == 'function')"));
        size_t requests = m_requests.size();
        eval("window.mark = 1");
        const char* navigations[] = {
            "l.reload()",
            "l.href = 'next.html'",
            "l.replace('next.html')",
            "l.assign('next.html')",
            "d.forms[0].submit()",
            "a.click()",
            "a.target = '_blank'; a.click()",
            "d.forms[0].target = '_blank'; d.forms[0].submit()",
            "n()",
            "w.open('next.html', '_self')",
        };
        for (const char* navigation : navigations) {
            SCOPED_TRACE(navigation);
            eval(std::string("try { ") + navigation + " } catch (e) {}");
            spin();
            EXPECT_EQ(http("opener.html"), m_opener->GetURL());
            EXPECT_EQ("1", eval("String(window.mark)"));
        }
        EXPECT_EQ(requests, m_requests.size());
        EXPECT_EQ(1u, m_containers.size());
    }
};

TEST_F(ClosedWindowTest, ClosedByOpenerIsSafeToTouch)
{
    ASSERT_NO_FATAL_FAILURE(openAndClose(Close::ByOpener));
    expectSafeToTouch();
}

TEST_F(ClosedWindowTest, ClosedBySelfIsSafeToTouch)
{
    ASSERT_NO_FATAL_FAILURE(openAndClose(Close::BySelf));
    expectSafeToTouch();
}

TEST_F(ClosedWindowTest, DestroyedByEmbedderIsSafeToTouch)
{
    ASSERT_NO_FATAL_FAILURE(openAndClose(Close::ByEmbedder));
    expectSafeToTouch();
}

TEST_F(ClosedWindowTest, ClosedByOpenerCannotNavigateItsOpener)
{
    ASSERT_NO_FATAL_FAILURE(openAndClose(Close::ByOpener));
    expectCannotNavigateItsOpener();
}

TEST_F(ClosedWindowTest, ClosedBySelfCannotNavigateItsOpener)
{
    ASSERT_NO_FATAL_FAILURE(openAndClose(Close::BySelf));
    expectCannotNavigateItsOpener();
}

TEST_F(ClosedWindowTest, DestroyedByEmbedderCannotNavigateItsOpener)
{
    ASSERT_NO_FATAL_FAILURE(openAndClose(Close::ByEmbedder));
    expectCannotNavigateItsOpener();
}

// A pending window that was never adopted is just as safe to touch.
TEST_F(NewWindowTest, DiscardedWindowIsSafeToTouch)
{
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open(); window.d = w.document;"
        "d.body.innerHTML = '<p>x</p>'");
    ASSERT_EQ(1u, m_pending.size());
    LWE::WebContainer::DiscardNewWindow(m_pending[0]);
    m_pending.clear();
    spin();
    ASSERT_EQ("true", eval("String(w.closed)"));
    eval(
        "try { d.body.appendChild(d.createElement('p')); d.body.offsetWidth;"
        " w.location.href = 'x.html'; w.open('x.html'); } catch (e) {}");
    spin();
    EXPECT_EQ("alive", eval("'alive'"));
    EXPECT_EQ(http("opener.html"), m_opener->GetURL());
    EXPECT_EQ(1u, m_containers.size());
}

// --- Embedder functions of closed windows ---

// A function the embedder exposed to a window must not reach the
// embedder once the container that exposed it is gone: its callback may
// capture state freed with that container.
TEST_F(NewWindowTest, ClosedWindowCannotCallTheEmbedder)
{
    int calls = 0;
    write("child.html",
          "<script>window.ready = true;"
          "window.callEmbedder = () => embedder.echo('own');"
          "</script>");
    answer(Answer::AdoptNow, [&calls](LWE::WebContainer* created) {
        created->AddJavaScriptInterface("embedder", "echo",
                                        [&calls](const std::string& value) {
                                            calls++;
                                            return value;
                                        });
    });
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_EQ("open", eval("w.embedder.echo('open')"));
    EXPECT_EQ(1, calls);

    eval(
        "window.echo = w.embedder.echo; window.call = w.callEmbedder;"
        "w.close()");
    spin();
    ASSERT_EQ(1u, m_containers.size());
    eval("try { w.embedder.echo('closed') } catch (e) {}");
    eval("try { echo('closed') } catch (e) {}");
    eval("try { call() } catch (e) {}");
    EXPECT_EQ(1, calls);
}

// Windows the page opened and closed are collected once script drops
// them, also while it still holds another closed window, and also when the
// embedder exposed functions to them. A destroyed container whose exposed
// functions still pointed at it kept every later window alive in a chain
// behind the one held. The chain shows only in release builds, where
// freed memory is reused at once.
TEST_F(NewWindowTest, ClosedWindowsWithEmbedderFunctionsAreCollected)
{
    write("child.html",
          "<body><script>for (let i = 0; i < 50; i++) "
          "document.body.appendChild(document.createElement('div'));"
          "window.ready = true;</script></body>");
    answer(Answer::AdoptNow, [](LWE::WebContainer* created) {
        created->AddJavaScriptInterface(
            "embedder", "echo", [](const std::string& value) { return value; });
    });
    serveOpener("<p>opener</p>");
    // Test builds expose forceGC(); a hidden view may never go idle, which
    // is when the engine collects on its own.
    ASSERT_EQ("function", eval("typeof forceGC"))
        << "needs a debug build or ENABLE_TEST=1";

    auto openAndClose = [&](const std::string& keep) {
        eval("window.w = window.open('child.html')");
        ASSERT_TRUE(spinUntil(m_opener, "w.ready && w.embedder"));
        eval(keep + "; w.close(); w = null");
        for (int t = 0; t < 50 && m_containers.size() > 1; t++) {
            spin(0.02);
        }
        ASSERT_EQ(1u, m_containers.size());
    };

    // The page keeps the first window it closes, and only that one.
    ASSERT_NO_FATAL_FAILURE(openAndClose("window.first = w"));
    eval("window.weak = []");
    for (int i = 0; i < 10; i++) {
        SCOPED_TRACE(i);
        ASSERT_NO_FATAL_FAILURE(
            openAndClose("weak.push(new WeakRef(w.document))"));
    }
    spin();
    eval("forceGC()");
    spin();
    eval("forceGC()");
    // The indices of the windows still alive.
    EXPECT_EQ("", eval("weak.flatMap((r, i) => r.deref() ? [i] : []).join()"));
    EXPECT_EQ("true", eval("String(first.closed)"));
}

// --- Errors of another origin's window ---

// A script may navigate a window of another origin. An error it gets for
// that must be its own: through the constructor of an object of the other
// window it could run code there.
TEST_F(NewWindowTest, InvalidURLErrorBelongsToTheCaller)
{
    write("child.html", "<p>child</p>");
    serveOpener("<iframe src='" + otherOrigin("child.html") + "'></iframe>");
    ASSERT_TRUE(spinUntil(m_opener,
                          "(() => { try { return !frames[0].document } "
                          "catch (e) { return true } })()"));
    for (const char* navigate :
         { "frames[0].location = 'http://a%zz/'",
           "frames[0].location.href = 'http://a%zz/'",
           "frames[0].location.replace('http://a%zz/')" }) {
        SCOPED_TRACE(navigate);
        EXPECT_EQ("SyntaxError,true,true",
                  eval(std::string("try { ") + navigate +
                       "; 'no error' } catch (e) { [e.name, "
                       "e instanceof DOMException, "
                       "e.constructor.constructor === Function].join() }"));
    }
}

// --- What a window of another origin shows ---

// foreignObjects() names what `target` gives the page that belongs to the
// realm of another page. It also runs code through the constructor of
// everything it gets: a task later, that code would have the rights of the
// realm it came from.
static const char kForeignObjects[] = R"js(<script>
    function foreignObjects(target) {
        const found = [];
        const run = "Promise.resolve().then(() => { injected = true })";
        const look = (name, value) => {
            if (value === null || !/object|function/.test(typeof value)) {
                return;
            }
            if (!(value instanceof Object)) {
                found.push(name);
            }
            try { value.constructor.constructor(run)(); } catch (e) {}
        };
        const attempt = (name, action) => {
            try { action(); } catch (e) { look(name + ' error', e); }
        };
        const describe = (object, name, keys) => keys.forEach((key) => {
            attempt(name + key, () => {
                const d = Object.getOwnPropertyDescriptor(object, key);
                look(name + key + ' descriptor', d);
                look(name + key + ' value', d.value);
                look(name + key + ' getter', d.get);
                look(name + key + ' setter', d.set);
            });
        });
        describe(target, 'window.', ['close', 'closed', 'opener',
                                     'postMessage', 'location', 'eval']);
        describe(target.location, 'location.', ['href', 'replace', 'assign']);
        attempt('read', () => target.document.body);
        attempt('write', () => { target.opener = {}; });
        attempt('location read', () => target.location.href);
        attempt('post', () => target.postMessage(() => {}, '*'));
        attempt('post origin', () => target.postMessage(1, '::invalid::'));
        attempt('navigate', () => { target.location = 'http://a%zz/'; });
        return found.join();
    }
</script>)js";

TEST_F(NewWindowTest, ForeignObjectsAreFoundInASameOriginFrame)
{
    serveOpener(std::string(kForeignObjects) + "<iframe></iframe>");
    EXPECT_NE("", eval("foreignObjects(frames[0])"));
    spin(0.1);
    EXPECT_EQ("true", eval("String(frames[0].injected)"));
}

// An opener, its popup and the popup's frame, which the opener reaches
// through it. A page cannot pass its own object off as `opener` either.
TEST_F(NewWindowTest, CrossOriginWindowsShareNoObjects)
{
    write("inner.html", "<p>inner</p>");
    write("child.html",
          std::string(kForeignObjects) +
              "<script>window.creator = opener; opener = { planted: 1 };"
              "onload = () => { window.ready = true; };</script>"
              "<iframe src='inner.html'></iframe>");
    answer(Answer::AdoptNow);
    serveOpener(kForeignObjects);
    eval("window.w = window.open('" + otherOrigin("child.html") + "')");
    ASSERT_EQ(1u, m_adopted.size());
    LWE::WebContainer* popup = m_adopted[0];
    ASSERT_TRUE(spinUntil(popup, "window.ready"));

    EXPECT_EQ("true", eval("String(w.opener === window)"));
    EXPECT_EQ("", eval("foreignObjects(w)"));
    EXPECT_EQ("", eval("foreignObjects(w[0])"));
    spin(0.1);
    EXPECT_EQ("undefined,undefined",
              popup->EvaluateJavaScript(
                  "[typeof injected, typeof frames[0].injected].join()"));

    eval("delete window.injected");
    EXPECT_EQ("", popup->EvaluateJavaScript("foreignObjects(creator)"));
    spin(0.1);
    EXPECT_EQ("undefined", eval("typeof injected"));

    eval("w.close()");
    EXPECT_EQ("true", eval("String(w.closed)"));
    EXPECT_EQ("", eval("foreignObjects(w)"));
}

// --- Closing another window ---

// close() acts only for a caller that is familiar with the window: a window
// that left for another origin cannot close the one that opened it.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#dom-window-close
TEST_F(NewWindowTest, CrossOriginWindowCannotCloseItsOpener)
{
    write("child.html",
          "<script>try { opener.close(); } catch (e) {}"
          "window.done = true;</script>");
    bool closeAsked = false;
    m_opener->RegisterOnCloseWindowHandler(
        [&](LWE::WebContainer*) { closeAsked = true; });
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('" + otherOrigin("child.html") + "')");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.done"));
    spin();
    EXPECT_FALSE(closeAsked);
    EXPECT_EQ("false", eval("String(window.closed)"));
}

TEST_F(NewWindowTest, SameOriginWindowCanCloseItsOpener)
{
    write("child.html", "<script>opener.close(); window.done = true;</script>");
    bool closeAsked = false;
    m_opener->RegisterOnCloseWindowHandler(
        [&](LWE::WebContainer*) { closeAsked = true; });
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.done"));
    spin();
    EXPECT_TRUE(closeAsked);
}

// The opener stays familiar with a window it opened, whatever origin that
// window went to.
TEST_F(NewWindowTest, OpenerCanCloseItsCrossOriginWindow)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('" + otherOrigin("child.html") + "')");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.ready"));
    eval("w.close()");
    EXPECT_EQ("true", eval("String(w.closed)"));
    spin();
    EXPECT_EQ(1u, m_containers.size());
}

// --- Sandboxed frames ---

// A sandboxed frame opens no window unless its sandbox allows popups.
// https://html.spec.whatwg.org/multipage/document-sequences.html#the-rules-for-choosing-a-navigable
TEST_F(NewWindowTest, SandboxedFrameOpensNoWindow)
{
    write("child.html", "<p>child</p>");
    answer(Answer::Refuse);
    const char* frame =
        "<script>parent.postMessage(String(window.open('about:blank')), '*');"
        "</script><a target=_blank href='about:blank'>a</a>"
        "<script>document.querySelector('a').click();"
        "parent.postMessage('clicked', '*');</script>";
    serveOpener(std::string("<script>window.messages = [];"
                            "onmessage = (e) => messages.push(e.data);</script>"
                            "<iframe sandbox='allow-scripts' srcdoc=\"") +
                frame + "\"></iframe>");
    ASSERT_TRUE(spinUntil(m_opener, "messages.length == 2"));
    spin();
    EXPECT_EQ("null,clicked", eval("messages.join()"));
    EXPECT_EQ(0u, m_requests.size());

    serveOpener(
        std::string("<script>window.messages = [];"
                    "onmessage = (e) => messages.push(e.data);</script>"
                    "<iframe sandbox='allow-scripts allow-popups' srcdoc=\"") +
        frame + "\"></iframe>");
    ASSERT_TRUE(spinUntil(m_opener, "messages.length == 2"));
    spin();
    EXPECT_EQ(2u, m_requests.size());
}

// --- Targets that name the window itself ---

// _top, _parent and the window's own name choose the window the link is
// in, so the link is followed exactly as one without a target.
TEST_F(NewWindowTest, LinkTargetingItsOwnWindowIsFollowedAsWithoutTarget)
{
    answer(Answer::AdoptNow);
    serveOpener(
        "<a id=plain href='opener.html'>a</a>"
        "<a id=top target=_top href='opener.html'>a</a>"
        "<a id=parent target=_parent href='opener.html'>a</a>"
        "<a id=named target=me href='opener.html'>a</a>");
    auto reloadsOnClick = [&](const std::string& id) {
        EXPECT_TRUE(spinUntil(m_opener, "document.getElementById('" + id +
                                            "') && document.readyState == "
                                            "'complete'"));
        eval(
            "window.name = 'me'; window.mark = 1;"
            "document.getElementById('" +
            id + "').click()");
        spin();
        return eval("String(window.mark)") != "1";
    };
    bool plain = reloadsOnClick("plain");
    EXPECT_EQ(plain, reloadsOnClick("top"));
    EXPECT_EQ(plain, reloadsOnClick("parent"));
    EXPECT_EQ(plain, reloadsOnClick("named"));
    EXPECT_EQ(0u, m_requests.size());
}

// --- The window's name ---

// A top-level window that no window opened loses its name when it leaves
// for another origin: the next site must not read what the last one stored.
// https://html.spec.whatwg.org/multipage/browsing-the-web.html#navigate
TEST_F(NewWindowTest, WindowNameIsClearedAcrossOrigins)
{
    write("next.html", "<p>next</p>");
    serveOpener("<p>opener</p>");
    eval("window.name = 'secret'");
    m_opener->LoadURL(http("next.html"));
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/next.html'"));
    EXPECT_EQ("secret", eval("window.name"));

    m_opener->LoadURL(otherOrigin("opener.html"));
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/opener.html'"));
    EXPECT_EQ("", eval("window.name"));
}

// What counts is the origin the response came from, not the one that was
// asked first.
TEST_F(NewWindowTest, WindowNameFollowsRedirections)
{
    write("next.html", "<p>next</p>");
    serveOpener("<p>opener</p>");
    eval("window.name = 'secret'");
    // Another origin that sends the window back.
    std::string roundTrip = otherOrigin("redirect?") + http("next.html");
    m_opener->LoadURL(roundTrip);
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/next.html'"));
    ASSERT_EQ(http("next.html"), eval("location.href"));
    EXPECT_EQ("secret", eval("window.name"));

    m_opener->LoadURL(http("redirect?") + otherOrigin("opener.html"));
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/opener.html'"));
    ASSERT_EQ(otherOrigin("opener.html"), eval("location.href"));
    EXPECT_EQ("", eval("window.name"));
}

// A window that has an opener keeps its name, so that the opener still
// finds it by that name.
TEST_F(NewWindowTest, OpenedWindowKeepsItsNameAcrossOrigins)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html', 'kid')");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    m_adopted[0]->LoadURL(otherOrigin("child.html"));
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.ready && location.port != '" +
                                            std::to_string(m_server->port()) +
                                            "'"));
    EXPECT_EQ("kid", m_adopted[0]->EvaluateJavaScript("window.name"));
    EXPECT_EQ("true", eval("String(window.open('', 'kid') === w)"));
    EXPECT_EQ(1u, m_requests.size());
}

// --- A closing window and its name ---

// A window that is closing is as good as gone: its name chooses a new
// window, not the one about to disappear.
TEST_F(NewWindowTest, NameOfAClosingWindowOpensANewWindow)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("true,false,false",
              eval("window.w = window.open('', 'kid'); w.close();"
                   "window.w2 = window.open('child.html', 'kid');"
                   "[w.closed, w2 === w, w2.closed].join()"));
    EXPECT_EQ(2u, m_requests.size());
    EXPECT_TRUE(spinUntil(m_opener, "w2.ready"));
}

// --- An embedder that keeps the container ---

// The embedder may answer window.close() by showing another page instead of
// destroying the container.
TEST_F(NewWindowTest, CloseHandlerCanLoadAnotherPage)
{
    write("home.html", "<p>home</p>");
    int asked = 0;
    m_opener->RegisterOnCloseWindowHandler(
        [this, &asked](LWE::WebContainer* container) {
            asked++;
            container->LoadURL(http("home.html"));
        });
    serveOpener("<p>opener</p>");
    eval("window.close()");
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/home.html'"));
    EXPECT_EQ("false", eval("String(window.closed)"));
    EXPECT_EQ(1, asked);
}

// Nothing closes the window of an embedder without a close handler, so its
// page never sees it closed.
TEST_F(NewWindowTest, CloseWithoutHandlerLeavesTheWindowOpen)
{
    write("child.html", "<script>window.ready = true;</script>");
    write("next.html", "<p>next</p>");
    m_opener->RegisterOnNewWindowHandler(
        [this](LWE::WebContainer*, const LWE::WindowOpenRequest&,
               LWE::WebContainer::NewWindowID id) {
            return LWE::WebContainer::AdoptNewWindow(
                id, [this] { m_adopted.push_back(create()); });
        });
    spin(0.1);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("false", eval("window.close(); String(window.closed)"));
    EXPECT_EQ("false", eval("window.w = window.open('child.html', 'kid');"
                            "w.close(); String(w.closed)"));
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_EQ("false", eval("w.close(); String(w.closed)"));
    // Its name still chooses it, and it can still navigate.
    EXPECT_EQ("true", eval("String(window.open('next.html', 'kid') === w)"));
    EXPECT_TRUE(spinUntil(m_opener, "w.location.pathname == '/next.html'"));
    EXPECT_EQ("false", eval("String(w.closed)"));
    EXPECT_EQ("false", eval("String(window.closed)"));
    EXPECT_EQ(2u, m_containers.size());
}

// An embedder that was asked to close the window and does nothing leaves it
// closing: its page sees it closed and navigates nowhere, until the embedder
// loads something.
TEST_F(NewWindowTest, WindowWhoseCloseWasIgnoredStaysClosing)
{
    write("next.html", "<p>next</p>");
    int asked = 0;
    m_opener->RegisterOnCloseWindowHandler(
        [&asked](LWE::WebContainer*) { asked++; });
    serveOpener("<a href=next.html>a</a>");
    eval("window.close()");
    spin();
    EXPECT_EQ(1, asked);
    for (const char* leave :
         { "location.href = 'next.html'", "location.href = 'about:blank'",
           "document.querySelector('a').click()", "history.back()",
           "location.reload()" }) {
        SCOPED_TRACE(leave);
        eval(std::string("window.mark = 1;") + leave);
        spin(0.3);
        EXPECT_EQ("/opener.html,1,true",
                  eval("[location.pathname, window.mark, window.closed]"
                       ".join()"));
    }
    eval("window.close()");
    spin();
    EXPECT_EQ(1, asked);

    m_opener->LoadURL(http("next.html"));
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/next.html'"));
    EXPECT_EQ("false", eval("String(window.closed)"));
}

// --- Destroyed by a page that is about to leave ---

// A beforeunload handler that calls the embedder can end with the container
// destroyed. What was about to happen to the window is then off.
TEST_F(NewWindowTest, DestroyedInBeforeUnloadOfANavigation)
{
    for (const char* page : { "next.html", "about:blank" }) {
        SCOPED_TRACE(page);
        if (!m_opener) {
            m_opener = create();
        }
        m_opener->AddJavaScriptInterface("embedder", "exit",
                                         [this](const std::string&) {
                                             destroy(m_opener);
                                             return std::string();
                                         });
        write("next.html", "<p>next</p>");
        serveOpener(
            "<iframe srcdoc='<p>frame</p>'></iframe>"
            "<script>onbeforeunload = () => { embedder.exit(''); };</script>");
        m_opener->LoadURL(page[0] == 'n' ? http(page) : page);
        spin();
        EXPECT_FALSE(m_opener);
    }
}

TEST_F(NewWindowTest, DestroyedInBeforeUnloadOfClose)
{
    int asked = 0;
    m_opener->RegisterOnCloseWindowHandler(
        [&asked](LWE::WebContainer*) { asked++; });
    m_opener->AddJavaScriptInterface("embedder", "exit",
                                     [this](const std::string&) {
                                         destroy(m_opener);
                                         return std::string();
                                     });
    serveOpener(
        "<script>onbeforeunload = () => { embedder.exit(''); };</script>");
    eval("window.close()");
    spin();
    EXPECT_FALSE(m_opener);
    EXPECT_EQ(0, asked);
}

// Lets the pages of the opener destroy its container: embedder.exit('').
#define ALLOW_EXIT()                                                          \
    m_opener->AddJavaScriptInterface("embedder", "exit",                      \
                                     [this](const std::string&) {             \
                                         if (m_opener) {                      \
                                             destroy(m_opener);               \
                                         }                                    \
                                         return std::string();                \
                                     })

TEST_F(NewWindowTest, DestroyedInUnloadOfANavigation)
{
    write("next.html", "<p>next</p>");
    for (const char* event : { "pagehide", "unload" }) {
        for (const char* page : { "next.html", "about:blank" }) {
            for (const char* target : { "window", "frames[0]" }) {
                SCOPED_TRACE(std::string(event) + " " + page + " " + target);
                if (!m_opener) {
                    m_opener = create();
                }
                ALLOW_EXIT();
                serveOpener(
                    std::string("<iframe srcdoc='<p>1</p>'></iframe>"
                                "<iframe srcdoc='<p>2</p>'></iframe>"
                                "<script>onload = () => { ") +
                    target + ".addEventListener('" + event +
                    "', () => { embedder.exit(''); }); };</script>");
                m_opener->LoadURL(page[0] == 'n' ? http(page) : page);
                for (int i = 0; i < 100 && m_opener; i++) {
                    spin(0.02);
                }
                spin(0.2);
                EXPECT_FALSE(m_opener);
            }
        }
    }
}

TEST_F(NewWindowTest, DestroyedInUnloadOfAFrame)
{
    write("next.html", "<p>next</p>");
    for (const char* event : { "beforeunload", "pagehide", "unload" }) {
        for (const char* leave :
             { "f.src = 'next.html'", "f.srcdoc = '<p>next</p>'",
               "frames[0].location = 'next.html'", "f.remove()",
               "document.body.textContent = ''" }) {
            if (event[0] == 'b' && strstr(leave, "f.src") != leave &&
                strstr(leave, "frames") != leave) {
                // Removing a frame does not ask its page.
                continue;
            }
            SCOPED_TRACE(std::string(event) + " " + leave);
            if (!m_opener) {
                m_opener = create();
            }
            ALLOW_EXIT();
            write("frame.html", "<p>frame</p>");
            serveOpener("<div><iframe src=frame.html></iframe></div>");
            eval(std::string("f = document.querySelector('iframe');"
                             "frames[0].addEventListener('") +
                 event +
                 "', () => { embedder.exit(''); });"
                 "setTimeout(() => { " +
                 leave + "; }, 0)");
            for (int i = 0; i < 100 && m_opener; i++) {
                spin(0.02);
            }
            spin(0.2);
            EXPECT_FALSE(m_opener);
        }
    }
}

// A window no container adopted yet goes away with its opener, also when its
// own page has the opener destroyed.
TEST_F(NewWindowTest, OpenerDestroyedInUnloadOfAWaitingWindow)
{
    for (const char* event : { "beforeunload", "pagehide", "unload" }) {
        SCOPED_TRACE(event);
        if (!m_opener) {
            m_opener = create();
        }
        ALLOW_EXIT();
        answer(Answer::AdoptLater);
        serveOpener("<p>opener</p>");
        eval(std::string("w = window.open(); w.addEventListener('") + event +
             "', () => { embedder.exit(''); }); w.close()");
        for (int i = 0; i < 100 && m_opener; i++) {
            spin(0.02);
        }
        spin(0.2);
        EXPECT_FALSE(m_opener);
        m_pending.clear();
    }
}

// The script that had the container destroyed goes on.
TEST_F(NewWindowTest, ScriptGoesOnAfterItsContainerIsDestroyed)
{
    ALLOW_EXIT();
    serveOpener("<p>opener</p>");
    eval(
        "setTimeout(() => { embedder.exit(''); setTimeout(() => {}, 0); }, "
        "0)");
    spin();
    EXPECT_FALSE(m_opener);
}

// The page an embedder destroys can ask the embedder to destroy it.
TEST_F(NewWindowTest, DestroyedAgainInUnloadOfDestroy)
{
    for (const char* event : { "pagehide", "unload" }) {
        SCOPED_TRACE(event);
        if (!m_opener) {
            m_opener = create();
        }
        LWE::WebContainer* container = m_opener;
        int exits = 0;
        container->AddJavaScriptInterface("embedder", "exit",
                                          [&](const std::string&) {
                                              exits++;
                                              container->Destroy();
                                              return std::string();
                                          });
        serveOpener(std::string("<script>addEventListener('") + event +
                    "', () => { embedder.exit(''); });</script>");
        destroy(container);
        spin(0.2);
        EXPECT_EQ(1, exits);
    }
}

// --- The opener goes away ---

// Destroying the opener destroys its waiting windows first, which runs
// handlers of what they had under way, and those can be scripts of the
// opener. A window they ask for then has no opener to belong to.
TEST_F(NewWindowTest, OpenerBeingDestroyedOpensNoWindow)
{
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open(); window.x = new w.XMLHttpRequest();"
        "x.onabort = x.onerror = x.onloadend = x.onreadystatechange = "
        "() => { window.open(); };"
        "x.open('GET', 'opener.html'); x.send()");
    size_t asked = m_ids.size();
    ASSERT_GE(asked, 1u);
    destroy(m_opener);
    EXPECT_EQ(asked, m_ids.size());
    spin();
    for (LWE::WebContainer::NewWindowID id : m_ids) {
        bool ran = false;
        EXPECT_FALSE(
            LWE::WebContainer::AdoptNewWindow(id, [&] { ran = true; }));
        EXPECT_FALSE(ran);
    }
    m_pending.clear();
}

// The handler may destroy the opener. The window it was asked for goes
// with it.
TEST_F(NewWindowTest, OpenerDestroyedInsideHandlerOpensNoWindow)
{
    write("child.html", "<script>window.ready = true;</script>");
    m_opener->RegisterOnNewWindowHandler(
        [this](LWE::WebContainer*, const LWE::WindowOpenRequest&,
               LWE::WebContainer::NewWindowID id) {
            m_ids.push_back(id);
            destroy(m_opener);
            return true;
        });
    spin(0.1);
    serveOpener(
        "<script>setTimeout(() => { window.opened = "
        "window.open('child.html'); window.after = 1; }, 300);"
        "</script>");
    for (int i = 0; i < 100 && m_opener; i++) {
        spin(0.02);
    }
    ASSERT_FALSE(m_opener);
    spin();
    ASSERT_EQ(1u, m_ids.size());
    bool ran = false;
    EXPECT_FALSE(
        LWE::WebContainer::AdoptNewWindow(m_ids[0], [&] { ran = true; }));
    EXPECT_FALSE(ran);
}

// A window that is destroyed leaves its documents to the windows that
// share its engine. What those documents had under way must not reach a
// view that is gone.
TEST_F(NewWindowTest, WindowDestroyedWithLoadsUnderWay)
{
    write("child.html", "<body><script>window.ready = true;</script></body>");
    write("slow.html", "<p>slow</p>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    eval(
        "w.eval(`"
        "const x = new XMLHttpRequest(); x.open('GET', 'slow.html');"
        "x.onload = x.onerror = () => { document.title = 'x'; }; x.send();"
        "fetch('slow.html?f').then(() => { document.title = 'f'; });"
        "document.body.innerHTML = '<img src=slow.png><iframe "
        "src=slow.html?i></iframe><link rel=stylesheet href=slow.css>';"
        "const s = document.createElement('script'); s.src = 'slow.js';"
        "document.body.appendChild(s);"
        "`)");
    spin(0.2);
    destroy(m_adopted[0]);
    // Longer than the server holds a slow response back.
    spin(1.5);
    EXPECT_EQ("alive", eval("'alive'"));
    EXPECT_EQ("true", eval("String(w.closed)"));
}

// --- Adopting ---

// Adopting inside the handler accepts the window, whatever the handler
// returns afterwards: its container exists by then.
TEST_F(NewWindowTest, AdoptInsideHandlerWinsOverRefusing)
{
    write("child.html", "<script>window.ready = true;</script>");
    m_opener->RegisterOnNewWindowHandler(
        [this](LWE::WebContainer*, const LWE::WindowOpenRequest&,
               LWE::WebContainer::NewWindowID id) {
            EXPECT_TRUE(adopt(id));
            return false;
        });
    spin(0.1);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("[object Window]",
              eval("window.w = window.open('child.html'); String(w)"));
    ASSERT_EQ(1u, m_adopted.size());
    EXPECT_TRUE(spinUntil(m_opener, "w.ready"));
}

// create may adopt another window before it makes its own container.
TEST_F(NewWindowTest, AdoptInsideCreateOfAnotherAdoption)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval(
        "window.a = window.open('child.html');"
        "window.b = window.open('child.html')");
    ASSERT_EQ(2u, m_pending.size());
    LWE::WebContainer::NewWindowID first = m_pending[0];
    LWE::WebContainer::NewWindowID second = m_pending[1];
    bool innerAdopted = false;
    LWE::WebContainer* outer = nullptr;
    EXPECT_TRUE(LWE::WebContainer::AdoptNewWindow(first, [&] {
        innerAdopted = adopt(second);
        outer = create();
    }));
    m_pending.clear();
    EXPECT_TRUE(innerAdopted);
    ASSERT_TRUE(outer);
    EXPECT_TRUE(spinUntil(m_opener, "a.ready && b.ready"));
    EXPECT_EQ(http("child.html"), outer->GetURL());
}

// Only the container that took the window reports it adopted: a create
// that came too late made an ordinary container.
TEST_F(NewWindowTest, CreateThatLostTheWindowDoesNotAdopt)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_pending.size());
    LWE::WebContainer::NewWindowID id = m_pending[0];
    bool innerAdopted = false;
    LWE::WebContainer* late = nullptr;
    EXPECT_FALSE(LWE::WebContainer::AdoptNewWindow(id, [&] {
        // Stands for another thread that adopts the window first.
        innerAdopted = adopt(id);
        late = create();
    }));
    EXPECT_TRUE(innerAdopted);
    ASSERT_TRUE(late);
    EXPECT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_NE(http("child.html"), late->GetURL());
}

// A script may close the window while its container is being set up,
// before the embedder said what closes it. The embedder is asked once it
// is done.
TEST_F(NewWindowTest, WindowClosedWhileItIsAdopted)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_pending.size());
    EXPECT_TRUE(LWE::WebContainer::AdoptNewWindow(m_pending[0], [&] {
        LWE::WebContainer* created = create();
        ASSERT_TRUE(created);
        eval("w.close()");
        destroyOnClose(created);
    }));
    m_pending.clear();
    for (int i = 0; i < 100 && m_containers.size() > 1; i++) {
        spin(0.02);
    }
    EXPECT_EQ(1u, m_containers.size());
    EXPECT_EQ("true", eval("String(w.closed)"));
}

// --- What `create` may do ---

// The new container starts with the opener's web security mode, and `create`
// can give it another one before the first load.
TEST_F(NewWindowTest, WindowTakesTheOpenersWebSecurityMode)
{
    write("child.html", "<script>window.secure = isSecureContext;</script>");
    LWE::Settings settings = m_opener->GetSettings();
    settings.SetWebSecurityMode(LWE::WebSecurityMode::Disable);
    m_opener->SetSettings(settings);
    for (const char* features : { "", "noopener" }) {
        for (bool enable : { false, true }) {
            SCOPED_TRACE(std::string(features) + (enable ? " enable" : ""));
            LWE::WebSecurityMode inherited = LWE::WebSecurityMode::Enable;
            answer(Answer::AdoptNow, [&](LWE::WebContainer* container) {
                LWE::Settings own = container->GetSettings();
                inherited = own.GetWebSecurityMode();
                if (enable) {
                    own.SetWebSecurityMode(LWE::WebSecurityMode::Enable);
                    container->SetSettings(own);
                }
            });
            serveOpener("<p>opener</p>");
            eval("window.open('" + http("child.html") + "', '', '" + features +
                 "')");
            ASSERT_FALSE(m_adopted.empty());
            LWE::WebContainer* popup = m_adopted.back();
            EXPECT_EQ(LWE::WebSecurityMode::Disable, inherited);
            ASSERT_TRUE(spinUntil(popup, "'secure' in window"));
            EXPECT_EQ(enable ? LWE::WebSecurityMode::Enable
                             : LWE::WebSecurityMode::Disable,
                      popup->GetSettings().GetWebSecurityMode());
            m_opener->RegisterOnNewWindowHandler(nullptr);
        }
    }
}

// Only the first container `create` makes takes the window.
TEST_F(NewWindowTest, SecondContainerOfCreateIsAnOrdinaryOne)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_pending.size());
    LWE::WebContainer* first = nullptr;
    LWE::WebContainer* second = nullptr;
    EXPECT_TRUE(LWE::WebContainer::AdoptNewWindow(m_pending[0], [&] {
        first = create();
        second = create();
    }));
    m_pending.clear();
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_EQ("true", first->EvaluateJavaScript("String(!!opener)"));
    EXPECT_EQ("true", first->EvaluateJavaScript("String(!!window.ready)"));
    second->LoadURL(http("child.html"));
    ASSERT_TRUE(spinUntil(second, "window.ready"));
    EXPECT_EQ("false", second->EvaluateJavaScript("String(!!opener)"));
}

// What `create` loads replaces the document the opener holds, and what the
// page asked for.
TEST_F(NewWindowTest, LoadInsideCreateReplacesTheWindowsDocument)
{
    write("child.html", "<script>window.ready = 'child';</script>");
    write("other.html", "<script>window.ready = 'other';</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open('child.html');"
        "w.document.body.textContent = 'filled'");
    ASSERT_EQ(1u, m_pending.size());
    EXPECT_TRUE(adopt(m_pending[0], [this](LWE::WebContainer* container) {
        container->LoadURL(http("other.html"));
    }));
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    spin();
    EXPECT_EQ("other", eval("w.ready"));
    EXPECT_EQ("other", m_adopted[0]->EvaluateJavaScript("window.ready"));
}

// --- noopener ---

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#window-open-steps
// "If noopener is true and target is not an ASCII case-insensitive match
// for "_self", "_parent", or "_top", then return null."
TEST_F(NewWindowTest, NoopenerOnTheCurrentWindowReturnsIt)
{
    answer(Answer::Refuse);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("true", eval("String(window.open('', '_self', 'noopener') "
                           "=== window)"));
    EXPECT_EQ("true", eval("String(window.open('', '_top', 'noopener') "
                           "=== window)"));
    EXPECT_EQ("true", eval("String(window.open('', '_parent', 'noopener') "
                           "=== window)"));
    EXPECT_EQ(0u, m_requests.size());
}

// The window features have no rel: that is an attribute of links.
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#concept-window-open-features-tokenize
TEST_F(NewWindowTest, RelIsNotAWindowFeature)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("[object Window]",
              eval("window.a = window.open('child.html', '', "
                   "'rel=noopener'); String(a)"));
    EXPECT_EQ("[object Window]",
              eval("window.b = window.open('child.html', '', "
                   "'rel=noreferrer'); String(b)"));
    ASSERT_EQ(2u, m_requests.size());
    EXPECT_FALSE(m_requests[0].noopener);
    EXPECT_FALSE(m_requests[1].noopener);
    ASSERT_TRUE(spinUntil(m_opener, "a.ready && b.ready"));
    EXPECT_EQ(http("opener.html"), eval("b.document.referrer"));
}

// A window opened with noopener that is adopted later loads its URL on
// its own: it has no opener, and no window can find it by the name it
// keeps.
TEST_F(NewWindowTest, NoopenerWindowAdoptedLater)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    EXPECT_EQ("null", eval("String(window.open('child.html', 'named', "
                           "'noopener'))"));
    ASSERT_EQ(1u, m_pending.size());
    spin();
    ASSERT_TRUE(adopt(m_pending[0]));
    ASSERT_EQ(1u, m_adopted.size());
    EXPECT_TRUE(spinUntil(m_adopted[0], "window.ready"));
    EXPECT_EQ(http("child.html"), m_adopted[0]->GetURL());
    EXPECT_EQ("null", m_adopted[0]->EvaluateJavaScript("String(opener)"));
    EXPECT_EQ("named", m_adopted[0]->EvaluateJavaScript("name"));
    EXPECT_EQ(http("opener.html"),
              m_adopted[0]->EvaluateJavaScript("document.referrer"));

    // The name finds no window of the opener's, so it asks for another.
    eval("window.open('child.html', 'named')");
    EXPECT_EQ(2u, m_requests.size());
}

// Such a window waits like any other: it can be discarded, it outlives a
// navigation of its opener, and it goes with its opener's container.
TEST_F(NewWindowTest, NoopenerWindowWaitsLikeAnyOther)
{
    write("child.html", "<script>window.ready = true;</script>");
    write("next.html", "<p>next</p>");
    answer(Answer::AdoptLater);
    serveOpener("<p>opener</p>");
    eval(
        "window.open('child.html', '', 'noopener');"
        "window.open('child.html', '', 'noopener');"
        "window.open('child.html', '', 'noopener')");
    ASSERT_EQ(3u, m_pending.size());
    LWE::WebContainer::NewWindowID discarded = m_pending[0];
    LWE::WebContainer::NewWindowID kept = m_pending[1];
    LWE::WebContainer::NewWindowID left = m_pending[2];

    LWE::WebContainer::DiscardNewWindow(discarded);
    bool ran = false;
    EXPECT_FALSE(
        LWE::WebContainer::AdoptNewWindow(discarded, [&] { ran = true; }));
    EXPECT_FALSE(ran);

    m_opener->LoadURL(http("next.html"));
    ASSERT_TRUE(spinUntil(m_opener, "location.pathname == '/next.html'"));
    ASSERT_TRUE(adopt(kept));
    ASSERT_EQ(1u, m_adopted.size());
    EXPECT_TRUE(spinUntil(m_adopted[0], "window.ready"));
    EXPECT_EQ("null", m_adopted[0]->EvaluateJavaScript("String(opener)"));

    destroy(m_opener);
    EXPECT_FALSE(LWE::WebContainer::AdoptNewWindow(left, [&] { ran = true; }));
    EXPECT_FALSE(ran);
    m_pending.clear();
    EXPECT_EQ("true", m_adopted[0]->EvaluateJavaScript("String(ready)"));
}

// --- The referrer ---

// The first load of a new window is requested with the referrer the
// policy of the opener's document allows.
TEST_F(NewWindowTest, ReferrerFollowsTheOpenersPolicy)
{
    write("child.html", "<script>window.ready = true;</script>");
    write("quiet.html", "<script>window.ready = true;</script>");
    write("strict.html",
          "<meta name=referrer content=no-referrer><p>strict</p>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open('child.html');"
        "window.q = window.open('quiet.html', '', 'noreferrer')");
    ASSERT_EQ(2u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    ASSERT_TRUE(spinUntil(m_adopted[1], "window.ready"));
    EXPECT_EQ(http("opener.html"), m_server->referer("/child.html"));
    EXPECT_EQ("", m_server->referer("/quiet.html"));

    m_opener->LoadURL(http("strict.html"));
    ASSERT_TRUE(spinUntil(m_opener,
                          "document.readyState == 'complete' && "
                          "location.pathname == '/strict.html'"));
    eval("window.w = window.open('child.html')");
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    EXPECT_EQ("", m_server->referer("/child.html"));
}

TEST_F(NewWindowTest, FormInAnotherWindowFollowsTheReferrerPolicy)
{
    const std::string form = "<form target=_blank action=child.html></form>";
    write("child.html", "<script>window.ready = true;</script>");
    write("strict.html", "<meta name=referrer content=no-referrer>" + form);
    answer(Answer::AdoptNow);
    serveOpener(form);
    eval("document.forms[0].submit()");
    spin();
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.ready"));
    EXPECT_EQ(http("opener.html"), m_server->referer("/child.html"));

    m_opener->LoadURL(http("strict.html"));
    ASSERT_TRUE(spinUntil(m_opener,
                          "document.readyState == 'complete' && "
                          "location.pathname == '/strict.html'"));
    eval("document.forms[0].submit()");
    spin();
    ASSERT_EQ(2u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[1], "window.ready"));
    EXPECT_EQ("", m_server->referer("/child.html"));
}

// A link that stays in its own window goes another way than one that finds
// a window by its target.
TEST_F(NewWindowTest, NoreferrerLinkInItsOwnWindowSendsNoReferrer)
{
    write("next.html", "<p>next</p>");
    for (const char* target : { "", "_self", "_top", "own" }) {
        for (bool noreferrer : { false, true }) {
            SCOPED_TRACE(std::string(target) + (noreferrer ? " no" : ""));
            serveOpener(std::string("<a href=next.html target='") + target +
                        (noreferrer ? "' rel='noopener NoReferrer'" : "'") +
                        ">next</a>");
            eval(
                "window.name = 'own';"
                "document.querySelector('a').click()");
            ASSERT_TRUE(
                spinUntil(m_opener, "location.pathname == '/next.html'"));
            EXPECT_EQ(noreferrer ? "" : http("opener.html"),
                      m_server->referer("/next.html"));
            EXPECT_EQ(noreferrer ? "" : http("opener.html"),
                      eval("document.referrer"));
        }
    }
}

// A link that only changes the query is a link like any other.
TEST_F(NewWindowTest, QueryLinkKeepsItsRelAndTarget)
{
    for (bool noreferrer : { false, true }) {
        SCOPED_TRACE(noreferrer);
        serveOpener(std::string("<a href='?next'") +
                    (noreferrer ? " rel=noreferrer" : "") + ">next</a>");
        eval("document.querySelector('a').click()");
        ASSERT_TRUE(spinUntil(
            m_opener,
            "location.search == '?next' && document.readyState == 'complete'"));
        EXPECT_EQ(noreferrer ? "" : http("opener.html"),
                  m_server->referer("/opener.html"));
        EXPECT_EQ(noreferrer ? "" : http("opener.html"),
                  eval("document.referrer"));
        // serveOpener() waits for the path this page has too.
        m_opener->LoadURL("about:blank");
        ASSERT_TRUE(spinUntil(m_opener, "location.protocol == 'about:'"));
    }
    answer(Answer::Refuse);
    serveOpener("<a href='?next' target=_blank>next</a>");
    eval("document.querySelector('a').click()");
    spin();
    ASSERT_EQ(1u, m_requests.size());
    EXPECT_EQ(http("opener.html?next"), m_requests[0].url);
    EXPECT_EQ("", eval("location.search"));
}

// An <area> is followed as an <a> is.
TEST_F(NewWindowTest, AreaKeepsItsRelAndTarget)
{
    write("next.html", "<p>next</p>");
    for (const char* href : { "next.html", "?next" }) {
        for (bool noreferrer : { false, true }) {
            SCOPED_TRACE(std::string(href) + (noreferrer ? " no" : ""));
            serveOpener(std::string("<map><area href='") + href + "'" +
                        (noreferrer ? " rel=noreferrer" : "") + "></map>");
            eval("document.querySelector('area').click()");
            ASSERT_TRUE(spinUntil(
                m_opener, std::string("location.href.endsWith('") + href +
                              "') && document.readyState == 'complete'"));
            EXPECT_EQ(noreferrer ? "" : http("opener.html"),
                      eval("document.referrer"));
            m_opener->LoadURL("about:blank");
            ASSERT_TRUE(spinUntil(m_opener, "location.protocol == 'about:'"));
        }
    }

    answer(Answer::Refuse);
    serveOpener(
        "<map><area target=_blank href=next.html>"
        "<area target=_blank rel=opener href=next.html></map>");
    eval("document.querySelectorAll('area').forEach((area) => area.click())");
    spin();
    ASSERT_EQ(2u, m_requests.size());
    EXPECT_EQ(http("next.html"), m_requests[0].url);
    EXPECT_EQ("_blank", m_requests[0].name);
    EXPECT_TRUE(m_requests[0].noopener);
    EXPECT_FALSE(m_requests[1].noopener);
    EXPECT_EQ("/opener.html", eval("location.pathname"));
}

// An input with a scheme needs no base URL, which these pages cannot give.
TEST_F(NewWindowTest, URLWithSchemeIsValidWithoutABase)
{
    m_opener->LoadData("<p>data</p>");
    ASSERT_TRUE(spinUntil(m_opener, "location.protocol == 'data:'"));
    EXPECT_EQ("done", eval("try { location.href = 'tel:123'; 'done' } "
                           "catch (e) { e.name }"));
    m_opener->LoadData("<p>data</p>");
    ASSERT_TRUE(spinUntil(m_opener, "location.protocol == 'data:'"));
    EXPECT_EQ("SyntaxError", eval("try { location.href = 'next.html'; 'done' } "
                                  "catch (e) { e.name }"));
}

// --- The initial document and the first load ---

// The document a window is created with is not parsed, so nothing fires
// load or pageshow at its Window.
// https://html.spec.whatwg.org/multipage/document-sequences.html#creating-browsing-contexts
TEST_F(NewWindowTest, InitialDocumentFiresNoLoadAtItsWindow)
{
    write("slow.html", "<p>slow</p>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.events = [];"
        "window.watch = (w) => { for (const type of ['load', 'pageshow']) "
        "w.addEventListener(type, () => events.push("
        "type + ' ' + w.location.href)); return w; };"
        "window.empty = watch(window.open());"
        "window.blank = watch(window.open('about:blank'));"
        "window.loading = watch(window.open('slow.html'));");
    ASSERT_EQ(3u, m_adopted.size());
    spin();
    EXPECT_EQ("", eval("events.join()"));
    EXPECT_EQ("about:blank", eval("loading.location.href"));
}

// What a script writes into the initial document is parsed, and that
// fires load.
TEST_F(NewWindowTest, DocumentWrittenIntoANewWindowFiresLoad)
{
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.loads = 0; window.w = window.open();");
    // The initial document is complete by now.
    spin();
    eval(
        "w.document.open(); w.onload = () => { loads++; };"
        "w.document.write('<p id=written>written</p>'); w.document.close();");
    ASSERT_TRUE(spinUntil(m_opener, "loads"));
    spin();
    EXPECT_EQ("1", eval("String(loads)"));
    EXPECT_EQ("written", eval("w.document.getElementById('written').id"));
}

// The first page of a window opened with a URL gets the Window of the
// initial document, when both are of one origin: what the opener stored
// and the listeners it added are there for the page.
// https://html.spec.whatwg.org/multipage/document-lifecycle.html#initialise-the-document-object
TEST_F(NewWindowTest, FirstLoadKeepsTheWindowOfTheInitialDocument)
{
    write("child.html",
          "<script>window.seen = [typeof planted, typeof onload, "
          "window.initial === document].join();</script><p>child</p>");
    serveOpener("<p>opener</p>");
    for (Answer when : { Answer::AdoptNow, Answer::AdoptLater }) {
        SCOPED_TRACE(static_cast<int>(when));
        answer(when);
        eval(
            "window.loads = []; window.w = window.open('child.html');"
            "w.planted = 'kept'; w.initial = w.document;"
            "w.onload = () => loads.push('load ' + w.location.pathname);"
            "w.addEventListener('pageshow', "
            "() => loads.push('pageshow'));"
            "window.initialArray = w.Array; window.initial = w.document;");
        if (when == Answer::AdoptLater) {
            spin();
            EXPECT_EQ("", eval("loads.join()"));
            ASSERT_EQ(1u, m_pending.size());
            ASSERT_TRUE(adopt(m_pending[0]));
        }
        ASSERT_TRUE(spinUntil(m_opener, "loads.length == 2"));
        spin();
        EXPECT_EQ("load /child.html,pageshow", eval("loads.join()"));
        EXPECT_EQ("string,function,false", eval("w.seen"));
        EXPECT_EQ("kept", eval("w.planted"));
        EXPECT_EQ("function", eval("typeof w.onload"));
        EXPECT_EQ("true", eval("String(w.Array === initialArray)"));
        EXPECT_EQ("false", eval("String(w.document === initial)"));
        EXPECT_EQ("true", eval("String(w.document.defaultView === w.window)"));
        // What the new document had before it was given this realm.
        EXPECT_EQ("true", eval("String(w.performance.timing instanceof "
                               "w.PerformanceResourceTiming)"));
        // The page that follows is another navigation.
        eval("w.location.href = 'child.html?next'");
        ASSERT_TRUE(spinUntil(m_opener,
                              "w.location.search == '?next' && "
                              "w.document.readyState == 'complete'"));
        EXPECT_EQ("undefined,object,false", eval("w.seen"));
        EXPECT_EQ("undefined", eval("typeof w.planted"));
        EXPECT_EQ("false", eval("String(w.Array === initialArray)"));
    }
}

// What counts is the origin the response came from.
TEST_F(NewWindowTest, FirstLoadRedirectedBackToTheOpenersOriginKeepsTheWindow)
{
    write("child.html", "<script>window.seen = typeof planted;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('" + otherOrigin("redirect?") +
         http("child.html") + "'); w.planted = 'kept';");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.seen"));
    ASSERT_EQ(http("child.html"), eval("w.location.href"));
    EXPECT_EQ("string", eval("w.seen"));
}

// A page of another origin never gets the Window its opener could write
// to, whether the opener asked for that origin or a redirection led there.
TEST_F(NewWindowTest, FirstLoadFromAnotherOriginGetsANewWindow)
{
    write("child.html",
          "<script>window.seen = [typeof planted, typeof onload, "
          "typeof leak].join(); window.secret = 'secret';</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    const std::string urls[] = { otherOrigin("child.html"),
                                 http("redirect?") +
                                     otherOrigin("child.html") };
    for (size_t i = 0; i < 2; i++) {
        SCOPED_TRACE(urls[i]);
        eval("window.loads = 0; window.w = window.open('" + urls[i] +
             "'); w.planted = 'kept'; w.onload = () => { loads++; };"
             "w.addEventListener('pageshow', () => { loads++; });"
             "w.eval('window.leak = () => typeof secret');"
             "window.leak = w.leak;");
        ASSERT_EQ(i + 1, m_adopted.size());
        LWE::WebContainer* popup = m_adopted[i];
        ASSERT_TRUE(spinUntil(popup,
                              "window.seen && "
                              "document.readyState == 'complete'"));
        spin();
        EXPECT_EQ(otherOrigin("child.html"),
                  popup->EvaluateJavaScript("location.href"));
        EXPECT_EQ("undefined,object,undefined",
                  popup->EvaluateJavaScript("window.seen"));
        EXPECT_EQ("0", eval("String(loads)"));
        EXPECT_EQ("undefined", eval("leak()"));
        EXPECT_EQ("SecurityError",
                  eval("try { w.planted; 'read' } catch (e) { e.name }"));
    }
}

// A window opened to show about:blank is a document its opener works
// with, as browsers have it: the page it is navigated to later starts with
// a Window of its own.
TEST_F(NewWindowTest, WindowOpenedEmptyGetsANewWindowWhenItNavigates)
{
    write("child.html", "<script>window.seen = typeof planted;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    const char* opens[] = { "window.open()", "window.open('about:blank')" };
    for (size_t i = 0; i < 2; i++) {
        SCOPED_TRACE(opens[i]);
        eval(std::string("window.w = ") + opens[i] +
             "; w.planted = 'kept'; w.location.href = 'child.html';");
        ASSERT_EQ(i + 1, m_adopted.size());
        ASSERT_TRUE(spinUntil(m_adopted[i], "window.seen"));
        EXPECT_EQ("undefined", eval("w.seen"));
        EXPECT_EQ("undefined", eval("typeof w.planted"));
    }
}

// Until its first page arrives the window shows the initial document,
// whichever URL it is sent to meanwhile.
TEST_F(NewWindowTest, WindowSentElsewhereBeforeItsFirstPageKeepsItsWindow)
{
    write("slow.html", "<script>window.seen = 'slow';</script>");
    write("child.html", "<script>window.seen = typeof planted;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open('slow.html'); w.planted = 'kept';"
        "w.location.href = 'child.html';");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.seen"));
    EXPECT_EQ("/child.html", eval("w.location.pathname"));
    EXPECT_EQ("string", eval("w.seen"));
}

// document.open() makes the initial document an ordinary one: the page
// that replaces it starts with a Window of its own.
// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#document-open-steps
TEST_F(NewWindowTest, OpenedInitialDocumentDoesNotPassItsWindowOn)
{
    write("slow.html", "<script>window.seen = typeof planted;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open('slow.html'); w.document.open();"
        "w.document.write('<p>written</p>'); w.document.close();"
        "w.planted = 'kept';");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.seen"));
    EXPECT_EQ("undefined", eval("w.seen"));
}

// A page that is still arriving has the origin its response came from: a
// redirection leaves no time in which a window of the first origin can put
// something into the page, or read what its opener stored there.
TEST_F(NewWindowTest, RedirectedPageHasItsOriginBeforeItsBodyArrives)
{
    write("trickle.html", "<script>window.seen = typeof planted;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval("window.w = window.open('" + http("redirect?") +
         otherOrigin("trickle.html") +
         "'); window.initial = w.document; window.planted = 0;"
         "setInterval(() => { try { if (w.document !== initial) {"
         "w.planted = 1; planted++; } } catch (e) { window.error = e.name; } "
         "}, 10);");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.seen"));
    EXPECT_EQ("undefined", m_adopted[0]->EvaluateJavaScript("window.seen"));
    EXPECT_EQ("0", eval("String(planted)"));
    EXPECT_EQ("SecurityError", eval("error"));
}

TEST_F(NewWindowTest, PageRedirectedBackIsClosedToTheOriginThatRedirected)
{
    write("trickle.html", "<script>window.seen = typeof planted;</script>");
    // Finds the window by its name and tries to reach into it.
    write("frame.html",
          "<script>onmessage = () => { const w = open('', 'popup');"
          "setInterval(() => { try { w.planted = 1; "
          "parent.postMessage('in ' + w.stored, '*'); } catch (e) {} }, 10); "
          "};</script>");
    answer(Answer::AdoptNow);
    serveOpener("<iframe src='" + otherOrigin("frame.html") + "'></iframe>");
    ASSERT_TRUE(spinUntil(m_opener, "document.readyState == 'complete'"));
    eval(
        "window.leaks = []; onmessage = (e) => leaks.push(e.data);"
        "window.refusals = 0; window.w = window.open('" +
        otherOrigin("redirect?") + http("trickle.html") +
        "', 'popup'); w.stored = 'secret'; frames[0].postMessage('', '*');"
        "setInterval(() => { try { w.stored; } catch (e) { refusals++; } "
        "}, 10);");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.seen"));
    EXPECT_EQ("undefined", eval("w.seen"));
    EXPECT_EQ("secret", eval("w.stored"));
    EXPECT_EQ("", eval("leaks.join()"));
    EXPECT_EQ("0", eval("String(refusals)"));
}

// A script can take the name of an embedder's interface before the
// interface is there, and again before the first page arrives.
TEST_F(NewWindowTest, ScriptTakesTheNameOfAnEmbedderInterface)
{
    write("slow.html", "<script>window.seen = typeof embedder;</script>");
    answer(Answer::AdoptNow, [](LWE::WebContainer* created) {
        created->AddJavaScriptInterface(
            "embedder", "echo", [](const std::string& value) { return value; });
    });
    serveOpener("<p>opener</p>");
    for (const char* value : { "5", "'text'", "null" }) {
        SCOPED_TRACE(value);
        std::string take = std::string("w.embedder = ") + value + "; ";
        eval("window.w = window.open('slow.html'); " + take);
        ASSERT_TRUE(spinUntil(m_opener, "w.embedder.echo('a') == 'a'"));
        ASSERT_EQ("about:blank", eval("w.location.href"));
        eval("delete w.embedder; " + take);
        ASSERT_TRUE(spinUntil(m_opener, "w.seen"));
    }
}

// The page shown for a network error has an opaque origin, so it does not
// get the Window, and the opener is not told that its page loaded.
// https://html.spec.whatwg.org/multipage/document-lifecycle.html#read-ua-inline
TEST_F(NewWindowTest, FailedFirstLoadFiresNoLoadAtTheOpenersListeners)
{
    write("broken.html", "<p>never sent</p>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.loads = 0; window.w = window.open('broken.html');"
        "w.onload = () => { loads++; }; window.initial = w.document;");
    ASSERT_TRUE(spinUntil(m_opener,
                          "w.document !== initial && "
                          "w.document.readyState == 'complete'"));
    spin();
    EXPECT_EQ("0", eval("String(loads)"));
}

// A document a script made with the initial one is not the document the
// window shows.
TEST_F(NewWindowTest, WritingIntoAnotherDocumentKeepsTheInitialOne)
{
    write("child.html", "<script>window.seen = typeof planted;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.loads = []; window.w = window.open('child.html');"
        "w.planted = 'kept';"
        "w.onload = () => loads.push(w.location.pathname);"
        "w.document.implementation.createHTMLDocument('').write('text');");
    ASSERT_TRUE(spinUntil(m_opener, "loads.length"));
    spin();
    EXPECT_EQ("/child.html", eval("loads.join()"));
    EXPECT_EQ("string", eval("w.seen"));
}

// The listeners the first page takes over are still removed by the signal
// they were added with.
TEST_F(NewWindowTest, SignalRemovesAListenerTheFirstPageTookOver)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.calls = 0; window.controller = new AbortController();"
        "window.w = window.open('child.html');"
        "window.count = () => { calls++; };"
        "w.addEventListener('ping', count, { signal: controller.signal });");
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    eval(
        "w.dispatchEvent(new Event('ping')); controller.abort();"
        "w.dispatchEvent(new Event('ping'));");
    EXPECT_EQ("1", eval("String(calls)"));
    // Nothing is left that would take the next one for a duplicate.
    eval(
        "w.addEventListener('ping', count);"
        "w.dispatchEvent(new Event('ping'));");
    EXPECT_EQ("2", eval("String(calls)"));

    // The page that follows got none of it: the signal must not remove an
    // equal listener that was added there without one.
    eval(
        "window.controller = new AbortController();"
        "w.addEventListener('pong', count, { signal: controller.signal });"
        "w.location.href = 'child.html?next';");
    ASSERT_TRUE(spinUntil(m_opener, "w.location.search == '?next' && w.ready"));
    eval(
        "calls = 0; w.addEventListener('pong', count); controller.abort();"
        "w.dispatchEvent(new Event('pong'));");
    EXPECT_EQ("1", eval("String(calls)"));
}

// The initial document shares its realm with the page that replaced it, but
// it is not fully active any more, so its scripts do not run.
// https://html.spec.whatwg.org/multipage/webappapis.html#concept-n-noscript
TEST_F(NewWindowTest, ScriptOfTheReplacedInitialDocumentDoesNotRun)
{
    write("child.html", "<script>var state = 'page';</script>");
    write("script.js", "state += ' external';");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open('child.html');"
        "window.initial = w.document; window.add = (change) => {"
        "const script = initial.createElement('script'); change(script);"
        "initial.body.appendChild(script); };"
        "add((script) => { script.text = 'var early = 1'; });");
    EXPECT_EQ("1", eval("String(w.early)"));
    ASSERT_TRUE(spinUntil(m_opener, "w.state"));
    eval(
        "add((script) => { script.text = 'state += \" inline\"'; });"
        "add((script) => { script.src = '" +
        http("script.js") + "'; });");
    spin();
    EXPECT_EQ("page", eval("w.state"));
}

// The engine the opener leaves behind still runs the realm the first page
// takes over, so what belongs to the engine has to stay.
TEST_F(NewWindowTest, FirstPageKeepsRegisteredSymbolsAfterTheOpenerIsGone)
{
    write("slow.html",
          "<script>window.seen = typeof planted + ' ' + "
          "typeof window[Symbol.for('key')];</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    eval(
        "window.w = window.open('slow.html'); w.planted = 1;"
        "w[w.Symbol.for('key')] = 1;");
    ASSERT_EQ(1u, m_adopted.size());
    for (int i = 0; i < 200 && !m_server->isAskedFor("/slow.html"); i++) {
        spin(0.02);
    }
    ASSERT_TRUE(m_server->isAskedFor("/slow.html"));
    destroy(m_opener);
    ASSERT_TRUE(spinUntil(m_adopted[0], "window.seen"));
    EXPECT_EQ("number number", m_adopted[0]->EvaluateJavaScript("window.seen"));
}

// --- What a window keeps alive ---

// Test builds expose forceGC(); see
// ClosedWindowsWithEmbedderFunctionsAreCollected.
class NewWindowMemoryTest : public NewWindowTest {
protected:
    void collect(LWE::WebContainer* container)
    {
        for (int i = 0; i < 3; i++) {
            spin(0.2);
            container->EvaluateJavaScript("forceGC()");
        }
    }
};

// A window does not keep the page of an opener that was closed.
TEST_F(NewWindowMemoryTest, WindowDoesNotKeepItsDestroyedOpener)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener(
        "<body><script>for (let i = 0; i < 50; i++) "
        "document.body.appendChild(document.createElement('div'));"
        "</script></body>");
    ASSERT_EQ("function", eval("typeof forceGC"))
        << "needs a debug build or ENABLE_TEST=1";
    eval("window.w = window.open('child.html')");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    LWE::WebContainer* popup = m_adopted[0];
    popup->EvaluateJavaScript("window.weak = new WeakRef(opener.document); 0");
    ASSERT_EQ("true", popup->EvaluateJavaScript("String(!!weak.deref())"));

    destroy(m_opener);
    collect(popup);
    EXPECT_EQ("false", popup->EvaluateJavaScript("String(!!weak.deref())"));
}

// Pages an opener leaves while its window stays open are collected.
TEST_F(NewWindowMemoryTest, WindowDoesNotKeepPagesItsOpenerLeft)
{
    write("child.html",
          "<script>window.ready = true; window.weak = [];"
          "</script>");
    for (int i = 0; i < 6; i++) {
        write("page" + std::to_string(i) + ".html",
              "<body><script>for (let i = 0; i < 50; i++) "
              "document.body.appendChild(document.createElement('div'));"
              "window.page = " +
                  std::to_string(i) + ";</script></body>");
    }
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    ASSERT_EQ("function", eval("typeof forceGC"))
        << "needs a debug build or ENABLE_TEST=1";
    eval("window.open('child.html')");
    ASSERT_EQ(1u, m_adopted.size());
    LWE::WebContainer* popup = m_adopted[0];
    ASSERT_TRUE(spinUntil(popup, "window.ready"));

    for (int i = 0; i < 6; i++) {
        SCOPED_TRACE(i);
        m_opener->LoadURL(http("page" + std::to_string(i) + ".html"));
        ASSERT_TRUE(
            spinUntil(m_opener, "window.page === " + std::to_string(i)));
        ASSERT_EQ("true", popup->EvaluateJavaScript(
                              "weak.push(new WeakRef(opener.document));"
                              "String(opener.page === " +
                              std::to_string(i) + ")"));
    }
    collect(popup);
    // The last page is the one the opener shows.
    EXPECT_EQ("5", popup->EvaluateJavaScript(
                       "weak.flatMap((r, i) => r.deref() ? [i] : []).join()"));
}

// The initial document is gone once the first page took over its Window.
TEST_F(NewWindowMemoryTest, InitialDocumentIsCollectedAfterTheFirstLoad)
{
    write("child.html", "<script>window.ready = true;</script>");
    answer(Answer::AdoptNow);
    serveOpener("<p>opener</p>");
    ASSERT_EQ("function", eval("typeof forceGC"))
        << "needs a debug build or ENABLE_TEST=1";
    eval(
        "window.w = window.open('child.html'); w.planted = 'kept';"
        "window.weak = new WeakRef(w.document); 0");
    ASSERT_EQ(1u, m_adopted.size());
    ASSERT_TRUE(spinUntil(m_opener, "w.ready"));
    ASSERT_EQ("kept", eval("w.planted"));
    collect(m_opener);
    EXPECT_EQ("false", eval("String(!!weak.deref())"));
}

// --- Thread mode ---

#if defined(__linux__) && !defined(STARFISH_HEADLESS)
namespace {

    // Runs in a process of its own: thread mode is fixed for the lifetime
    // of a process. The new window handler runs on the engine's thread;
    // `adoptFrom` says where the embedder adopts.
    enum class AdoptFrom { Handler, EmbedderThread, OtherThread };

    void openAndAdoptInThreadMode(AdoptFrom adoptFrom)
    {
        // A deadlock ends the process, which fails the test.
        alarm(60);
        mkdir(kDirectory, 0700);
        LWE::LWE::Initialize(kDirectory,
                             LWE::InitializeOption::PreferSeparateThread);
        ASSERT_TRUE(LWE::LWE::IsUsingSeparateThread());
        LoopbackServer server;
        ASSERT_NE(0, server.port());
        std::string origin =
            "http://127.0.0.1:" + std::to_string(server.port()) + "/";
        write("opener.html", "<p>opener</p>");
        write("child.html", "<script>window.ready = true;</script>");

        // Both windows are set up before the engine thread touches EGL.
        Window* windows[2];
        for (Window*& window : windows) {
            window = Window::create();
            window->setInitHint(HINT_VISIBLE, 0);
            window->init("Starfish", 800, 600);
        }
        LWE::WebContainer* opener = LWE::WebContainer::CreateGL(
            getWebContainerArgs(), getRendererConfig(windows[0]));
        ASSERT_TRUE(opener);

        const std::thread::id embedderThread = std::this_thread::get_id();
        std::mutex mutex;
        std::vector<LWE::WebContainer::NewWindowID> ids;
        std::atomic<LWE::WebContainer*> popup{ nullptr };
        auto createPopup = [&] {
            popup = LWE::WebContainer::CreateGL(getWebContainerArgs(),
                                                getRendererConfig(windows[1]));
        };
        opener->RegisterOnNewWindowHandler(
            [&](LWE::WebContainer*, const LWE::WindowOpenRequest&,
                LWE::WebContainer::NewWindowID id) {
                EXPECT_NE(embedderThread, std::this_thread::get_id());
                if (adoptFrom == AdoptFrom::Handler) {
                    EXPECT_TRUE(
                        LWE::WebContainer::AdoptNewWindow(id, createPopup));
                } else {
                    std::lock_guard<std::mutex> lock(mutex);
                    ids.push_back(id);
                }
                return true;
            });
        opener->LoadURL(origin + "opener.html");

        auto spinUntil = [&](const std::string& condition) {
            for (int i = 0; i < 500; i++) {
                if (opener->EvaluateJavaScript(
                        "(function() { try { return String(!!(" + condition +
                        ")); } catch (e) { return 'false'; } })()") == "true") {
                    return true;
                }
                windows[0]->appLoop()->start(0.02);
            }
            return false;
        };
        ASSERT_TRUE(
            spinUntil("location.pathname == '/opener.html' && "
                      "document.readyState == 'complete'"));
        EXPECT_EQ("[object Window]",
                  opener->EvaluateJavaScript(
                      "window.w = window.open('child.html'); String(w)"));

        if (adoptFrom != AdoptFrom::Handler) {
            LWE::WebContainer::NewWindowID id;
            {
                std::lock_guard<std::mutex> lock(mutex);
                ASSERT_EQ(1u, ids.size());
                id = ids[0];
            }
            bool adopted = false;
            if (adoptFrom == AdoptFrom::EmbedderThread) {
                adopted = LWE::WebContainer::AdoptNewWindow(id, createPopup);
            } else {
                // A container made on another thread than `create` runs on
                // does not take the window.
                LWE::WebContainer* stray = nullptr;
                EXPECT_FALSE(LWE::WebContainer::AdoptNewWindow(id, [&] {
                    std::thread maker([&] {
                        stray = LWE::WebContainer::CreateGL(
                            getWebContainerArgs(),
                            getRendererConfig(windows[1]));
                    });
                    maker.join();
                }));
                ASSERT_TRUE(stray);
                stray->Destroy();
                std::thread other([&] {
                    adopted =
                        LWE::WebContainer::AdoptNewWindow(id, createPopup);
                });
                other.join();
            }
            EXPECT_TRUE(adopted);
        }
        ASSERT_TRUE(popup.load());
        EXPECT_TRUE(spinUntil("w.ready"));
        EXPECT_EQ("true",
                  popup.load()->EvaluateJavaScript("String(opener !== null)"));

        popup.load()->Destroy();
        opener->Destroy();
        for (Window* window : windows) {
            delete window;
        }
        LWE::LWE::Finalize();
        alarm(0);
    }

    // A window still pending when the embedder thread discards it, or
    // when the opener goes, cannot be adopted later from any thread.
    void pendingWindowGoesInThreadMode(bool discard)
    {
        alarm(60);
        mkdir(kDirectory, 0700);
        LWE::LWE::Initialize(kDirectory,
                             LWE::InitializeOption::PreferSeparateThread);
        Window* window = Window::create();
        window->setInitHint(HINT_VISIBLE, 0);
        window->init("Starfish", 800, 600);
        LWE::WebContainer* opener = LWE::WebContainer::CreateGL(
            getWebContainerArgs(), getRendererConfig(window));
        ASSERT_TRUE(opener);
        std::mutex mutex;
        std::vector<LWE::WebContainer::NewWindowID> ids;
        opener->RegisterOnNewWindowHandler(
            [&](LWE::WebContainer*, const LWE::WindowOpenRequest&,
                LWE::WebContainer::NewWindowID id) {
                std::lock_guard<std::mutex> lock(mutex);
                ids.push_back(id);
                return true;
            });
        opener->LoadData("<p>opener</p>");
        window->appLoop()->start(1);
        opener->EvaluateJavaScript("window.w = window.open()");
        LWE::WebContainer::NewWindowID id;
        {
            std::lock_guard<std::mutex> lock(mutex);
            ASSERT_EQ(1u, ids.size());
            id = ids[0];
        }

        if (discard) {
            LWE::WebContainer::DiscardNewWindow(id);
            EXPECT_EQ("true", opener->EvaluateJavaScript("String(w.closed)"));
        } else {
            opener->Destroy();
            opener = nullptr;
        }
        window->appLoop()->start(0.5);
        bool ran = false;
        bool adopted = true;
        std::thread other([&] {
            adopted =
                LWE::WebContainer::AdoptNewWindow(id, [&] { ran = true; });
        });
        other.join();
        EXPECT_FALSE(adopted);
        EXPECT_FALSE(ran);

        if (opener) {
            opener->Destroy();
        }
        delete window;
        LWE::LWE::Finalize();
        alarm(0);
    }

    // The page has the embedder destroy its container on the engine thread,
    // while a navigation the embedder thread asked for unloads it, or while
    // the embedder thread waits for its own Destroy().
    void destroyInUnloadInThreadMode(bool navigate)
    {
        alarm(60);
        mkdir(kDirectory, 0700);
        LWE::LWE::Initialize(kDirectory,
                             LWE::InitializeOption::PreferSeparateThread);
        Window* window = Window::create();
        window->setInitHint(HINT_VISIBLE, 0);
        window->init("Starfish", 800, 600);
        LWE::WebContainer* container = LWE::WebContainer::CreateGL(
            getWebContainerArgs(), getRendererConfig(window));
        ASSERT_TRUE(container);
        std::atomic<int> exits{ 0 };
        container->AddJavaScriptInterface("embedder", "exit",
                                          [&](const std::string&) {
                                              exits++;
                                              container->Destroy();
                                              return std::string();
                                          });
        container->LoadData(
            "<script>onunload = () => { embedder.exit(''); };</script>");
        window->appLoop()->start(1);
        if (navigate) {
            container->LoadURL("about:blank");
        } else {
            container->Destroy();
        }
        window->appLoop()->start(0.5);
        EXPECT_EQ(1, exits.load());
        delete window;
        LWE::LWE::Finalize();
        alarm(0);
    }

} // namespace

#define EXPECT_PASSES_IN_OWN_PROCESS(statement)              \
    do {                                                     \
        GTEST_FLAG_SET(death_test_style, "threadsafe");      \
        EXPECT_EXIT(                                         \
            {                                                \
                statement;                                   \
                exit(::testing::Test::HasFailure() ? 1 : 0); \
            },                                               \
            ::testing::ExitedWithCode(0), "");               \
    } while (0)

TEST(NewWindowThreadModeDeathTest, AdoptInsideHandler)
{
    EXPECT_PASSES_IN_OWN_PROCESS(openAndAdoptInThreadMode(AdoptFrom::Handler));
}

// The embedder's UI thread adopts after the handler returned, as the
// DALi Ubuntu backend does; the engine thread must not wait for it.
TEST(NewWindowThreadModeDeathTest, AdoptLaterFromEmbedderThread)
{
    EXPECT_PASSES_IN_OWN_PROCESS(
        openAndAdoptInThreadMode(AdoptFrom::EmbedderThread));
}

TEST(NewWindowThreadModeDeathTest, AdoptLaterFromAnotherThread)
{
    EXPECT_PASSES_IN_OWN_PROCESS(
        openAndAdoptInThreadMode(AdoptFrom::OtherThread));
}

TEST(NewWindowThreadModeDeathTest, DiscardedWindowCannotBeAdopted)
{
    EXPECT_PASSES_IN_OWN_PROCESS(pendingWindowGoesInThreadMode(true));
}

TEST(NewWindowThreadModeDeathTest, OpenerDestroyedWhilePending)
{
    EXPECT_PASSES_IN_OWN_PROCESS(pendingWindowGoesInThreadMode(false));
}

TEST(NewWindowThreadModeDeathTest, DestroyedInUnloadOfANavigation)
{
    EXPECT_PASSES_IN_OWN_PROCESS(destroyInUnloadInThreadMode(true));
}

TEST(NewWindowThreadModeDeathTest, DestroyedAgainInUnloadOfDestroy)
{
    EXPECT_PASSES_IN_OWN_PROCESS(destroyInUnloadInThreadMode(false));
}
#endif

} // namespace StarfishShell
