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

#include "StarfishConfig.h"
#include "core/page/NewWindow.h"

#include "Starfish.h"
#include "core/extra/Console.h"
#include "core/modules/message_loop/MessageLoop.h"
#include "core/modules/renderer/Renderer.h"
#include "core/page/BrowsingContext.h"
#include "core/page/WebView.h"
#include "core/page/Window.h"

namespace Starfish {

NewWindowRegistry* NewWindowRegistry::from(Starfish* starfish)
{
    if (!starfish->newWindowRegistry()) {
        starfish->setNewWindowRegistry(new NewWindowRegistry());
    }
    return starfish->newWindowRegistry().value();
}

Optional<NewWindowRegistry::Entry*> NewWindowRegistry::find(uintptr_t id)
{
    for (Entry* entry : m_entries) {
        if (entry->id == id) {
            return entry;
        }
    }
    return {};
}

Optional<NewWindowRegistry::Entry*> NewWindowRegistry::find(WebView* view)
{
    for (Entry* entry : m_entries) {
        if (entry->view && entry->view.value() == view) {
            return entry;
        }
    }
    return {};
}

void NewWindowRegistry::erase(Entry* entry)
{
    auto it = std::find(m_entries.begin(), m_entries.end(), entry);
    if (it != m_entries.end()) {
        m_entries.erase(it);
    }
}

size_t NewWindowRegistry::waitingWindowCount(WebView* opener)
{
    size_t count = 0;
    for (Entry* entry : m_entries) {
        if (entry->opener == opener && !entry->adopter) {
            count++;
        }
    }
    return count;
}

Optional<WebView*> NewWindowRegistry::open(Window* creator,
                                           NewWindowRequest* request,
                                           Optional<ResourceURL*> url,
                                           ReferrerURL* referrer)
{
    WebView* opener = creator->webView();
    if (opener->isBeingDestroyed() ||
        !opener->containsPublicWebViewHandler(OnNewWindow)) {
        return {};
    }
    if (waitingWindowCount(opener) >= maxWaitingWindowsPerOpener) {
        opener->console()->warn(String::createASCIIString(
            "window.open() was blocked: too many windows are waiting to be "
            "shown"));
        return {};
    }

    // The id outlives the entry, so that the embedder's late call for a
    // window that is gone can never name a later window.
    static uintptr_t s_lastID = 0;

    Entry* entry = new Entry();
    entry->id = ++s_lastID;
    entry->opener = opener;
    entry->creator = creator;
    entry->request = request;
    entry->url = url;
    entry->referrer = referrer;
    entry->adopter = 0;
    entry->isOpening = true;
    entry->isAdoptionFinished = false;
    entry->isClosing = false;
    entry->isCloseRequested = false;
    entry->isScriptURLOfOpener =
        url && url->isJavascriptURL() && !request->features.noopener;
    m_entries.push_back(entry);

    HandlerParam param = { request, entry->id, false };
    opener->callPublicWebViewHandler(OnNewWindow, &param, true);

    // The embedder may have discarded the window, or destroyed the opener.
    if (std::find(m_entries.begin(), m_entries.end(), entry) ==
        m_entries.end()) {
        return {};
    }
    if (!entry->view) {
        if (!param.isAccepted) {
            erase(entry);
            return {};
        }
        if (request->features.noopener) {
            // No script can reach a window opened with noopener before
            // its first load, which waits for a container. Its view, and
            // the script engine a view on its own comes with, are made
            // when the container is.
            entry->creator = nullptr;
            entry->isOpening = false;
            return {};
        }
        // Until a container adopts the window it has nothing to draw on,
        // so it looks like the opener to its scripts and renders nothing.
        Renderer* renderer = Renderer::create(
            opener->starfish(), opener->renderer()->rendererType(),
            opener->renderer()->width(), opener->renderer()->height());
        createView(entry, renderer, opener->screenInfo());
        entry->view.value()->setAwaitsContainer(true);
    }
    entry->isOpening = false;
    if (entry->isAdoptionFinished) {
        startFirstLoad(entry);
    }
    return entry->view;
}

void NewWindowRegistry::createView(Entry* entry, Renderer* renderer,
                                   const ScreenInfo& info)
{
    WebView* opener = entry->opener;
    WebView* view = WebView::create(
        opener->starfish(), opener->locale().data(),
        opener->timezoneID()->toUTF8NonGCString().data(), renderer,
        opener->defaultFontSize(), opener->defaultFontName(), info,
        opener->customUserAgentString(), opener->builtinPolyfillPathString());
    view->openAsNewWindow(opener, entry->request->features.noopener
                                      ? Optional<Window*>()
                                      : entry->creator);
    if (entry->url && !entry->isScriptURLOfOpener) {
        view->setCanPassInitialWindowOn();
    }
    view->setIsPopup(entry->request->features.popup);
    if (!entry->request->target->equalsIgnoreCase("_blank")) {
        view->mainBrowsingContext()->setName(entry->request->target);
    }
    entry->view = view;
    entry->creator = nullptr;
}

Optional<WebView*> NewWindowRegistry::adopt(uintptr_t id, uintptr_t adopter,
                                            StarfishRendererType type,
                                            uint32_t width, uint32_t height,
                                            const ScreenInfo& info)
{
    if (!isWaiting(id)) {
        return {};
    }
    Entry* entry = find(id).value();
    // Windows of one engine hand each other what they drew on (canvases,
    // GL contexts), and the renderer is part of all of it, so the container
    // has to render the way the opener does.
    if (entry->opener->renderer()->rendererType() != type) {
        STARFISH_LOG_ERROR(
            "A new window can only be adopted by a container "
            "that renders like its opener");
        return {};
    }
    if (entry->view) {
        Renderer* renderer = entry->view.value()->renderer();
        renderer->setDevicePixelRatio(info.devicePixelRatio);
        renderer->resizeTo(width, height);
    } else {
        createView(
            entry,
            Renderer::create(entry->opener->starfish(), type, width, height),
            info);
    }
    entry->adopter = adopter;
    return entry->view;
}

bool NewWindowRegistry::isWaiting(uintptr_t id)
{
    Optional<Entry*> entry = find(id);
    return entry && !entry.value()->adopter && !entry.value()->isClosing;
}

Optional<WebView*> NewWindowRegistry::adoptedView(uintptr_t id,
                                                  uintptr_t adopter)
{
    Optional<Entry*> entry = find(id);
    if (!entry || entry.value()->adopter != adopter ||
        entry.value()->isAdoptionFinished) {
        return {};
    }
    return entry.value()->view;
}

void NewWindowRegistry::finishAdoption(uintptr_t id)
{
    Optional<Entry*> entry = find(id);
    if (!entry || !entry.value()->adopter ||
        entry.value()->isAdoptionFinished) {
        return;
    }
    entry.value()->isAdoptionFinished = true;
    if (!entry.value()->isOpening) {
        startFirstLoad(entry.value());
    }
}

void NewWindowRegistry::startFirstLoad(Entry* entry)
{
    erase(entry);
    WebView* view = entry->view.value();
    if (view->awaitsContainer()) {
        // The embedder is done setting the container up, so the window
        // can draw into it from here.
        view->setAwaitsContainer(false);
        view->setNeedsFullRepainting();
    }
    if (entry->isScriptURLOfOpener) {
        view->runScriptURLAsFirstLoad(entry->url.value());
    } else {
        view->startFirstLoad(entry->url, entry->referrer);
    }
    // The embedder registered its handlers by now.
    if (entry->isCloseRequested && view->hasCloseHandler()) {
        view->setIsClosing();
        view->askEmbedderToClose();
    }
}

void NewWindowRegistry::discard(uintptr_t id)
{
    Optional<Entry*> entry = find(id);
    if (!entry || entry.value()->adopter) {
        return;
    }
    if (entry.value()->view) {
        destroyLater(entry.value());
    } else {
        erase(entry.value());
    }
}

bool NewWindowRegistry::close(WebView* view)
{
    Optional<Entry*> entry = find(view);
    if (!entry) {
        return false;
    }
    if (entry.value()->adopter) {
        // The embedder is still setting the container up, and may not
        // have said yet what closes it. It is asked once it is done.
        entry.value()->isCloseRequested = true;
        if (view->hasCloseHandler()) {
            view->setIsClosing();
        }
        return true;
    }
    destroyLater(entry.value());
    return true;
}

void NewWindowRegistry::destroyLater(Entry* entry)
{
    if (entry->isClosing) {
        return;
    }
    // A script of the window, or one using it, can be what asked for this.
    // The window reports closed at once and goes away when that script is
    // done. The opener's loop outlives the window: the opener takes its
    // waiting windows with it.
    entry->isClosing = true;
    entry->view.value()->setIsClosing();
    entry->opener->messageLoop()->addIdler(
        nullptr,
        [](size_t, void* data) {
            Entry* entry = static_cast<Entry*>(data);
            if (entry->view) {
                entry->view.value()
                    ->mainBrowsingContext()
                    ->fireBeforeUnloadEvents();
            }
            // The handlers can have the opener destroyed, and the window
            // goes with it.
            if (entry->view) {
                entry->view.value()->destroy();
            }
        },
        entry);
}

void NewWindowRegistry::holdNavigation(WebView* view, ResourceURL* url,
                                       ReferrerURL* referrer)
{
    Optional<Entry*> entry = find(view);
    if (entry) {
        entry.value()->url = url;
        entry.value()->isScriptURLOfOpener = false;
        entry.value()->referrer = referrer;
    }
}

void NewWindowRegistry::willDestroy(WebView* view)
{
    GCVector<Entry*> waitingWindows;
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        Entry* entry = *it;
        if (entry->view && entry->view.value() == view) {
            // A task that still holds the entry must find no window.
            entry->view = nullptr;
            it = m_entries.erase(it);
            continue;
        }
        if (entry->opener == view && !entry->adopter) {
            // Nothing can show a window whose opener's embedder is gone.
            if (entry->view) {
                waitingWindows.push_back(entry);
            }
            it = m_entries.erase(it);
            continue;
        }
        ++it;
    }
    for (Entry* entry : waitingWindows) {
        WebView* waitingWindow = entry->view.value();
        entry->view = nullptr;
        waitingWindow->destroy();
    }
}

} // namespace Starfish
