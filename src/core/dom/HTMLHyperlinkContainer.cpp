/*
 * Copyright (c) 2018-present Samsung Electronics Co., Ltd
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
#include "Starfish.h"
#include "core/dom/Document.h"
#include "core/dom/DOMException.h"
#include "core/dom/HTMLHyperlinkContainer.h"
#include "core/page/Location.h"
#include "core/page/WebView.h"
#include "core/page/Window.h"

namespace Starfish {
String* HTMLHyperlinkContainer::href()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        return (new ResourceURL(hrefAttr.getValue()->trim(),
                                document()->baseURL()->urlString()))
            ->urlString();
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setHref(String* href)
{
    setAttribute(starfish()->staticStrings()->m_href, href);
}

String* HTMLHyperlinkContainer::host()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        return (new ResourceURL(hrefAttr.getValue()->trim(),
                                document()->baseURL()->urlString()))
            ->host();
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setHost(String* host)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->urlString());
    resourceURL = resourceURL->setHost(host);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::hostname()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        return (new ResourceURL(hrefAttr.getValue()->trim(),
                                document()->baseURL()->urlString()))
            ->hostname();
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setHostname(String* hostname)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->urlString());
    resourceURL = resourceURL->setHostname(hostname);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::pathname()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        return (new ResourceURL(hrefAttr.getValue()->trim(),
                                document()->baseURL()->urlString()))
            ->pathname();
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setPathname(String* path)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->urlString());
    resourceURL = resourceURL->setPathname(path);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::port()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        return (new ResourceURL(hrefAttr.getValue()->trim(),
                                document()->baseURL()->urlString()))
            ->port();
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setPort(String* port)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->urlString());
    resourceURL = resourceURL->setPort(port);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::protocol()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        return (new ResourceURL(hrefAttr.getValue()->trim(),
                                document()->baseURL()->urlString()))
            ->protocol();
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setProtocol(String* protocol)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->baseURI());
    resourceURL = resourceURL->setProtocol(protocol);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::origin()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        ResourceURL* url = new ResourceURL(hrefAttr.getValue()->trim(),
                                           document()->baseURL()->urlString());
        return url->origin();
    }
    return String::emptyString;
}

String* HTMLHyperlinkContainer::target()
{
    return getAttributeOrEmpty(starfish()->staticStrings()->m_target);
}

void HTMLHyperlinkContainer::setTarget(String* target)
{
    setAttribute(starfish()->staticStrings()->m_target, target);
}

String* HTMLHyperlinkContainer::username()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        ResourceURL* url = new ResourceURL(hrefAttr.getValue()->trim(),
                                           document()->baseURL()->urlString());
        if (!url->hostname()->isEmpty()) {
            return url->username();
        }
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setUsername(String* username)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->baseURI());
    resourceURL = resourceURL->setUsername(username);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::password()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        ResourceURL* url = new ResourceURL(hrefAttr.getValue()->trim(),
                                           document()->baseURL()->urlString());
        if (!url->hostname()->isEmpty()) {
            return url->password();
        }
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setPassword(String* password)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->baseURI());
    resourceURL = resourceURL->setPassword(password);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::search()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        ResourceURL* url = new ResourceURL(hrefAttr.getValue()->trim(),
                                           document()->baseURL()->urlString());
        if (!url->hostname()->isEmpty()) {
            return url->search();
        }
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setSearch(String* hash)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->baseURI());
    resourceURL = resourceURL->setSearch(hash);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

String* HTMLHyperlinkContainer::hash()
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (hrefAttr.hasValue()) {
        ResourceURL* url = new ResourceURL(hrefAttr.getValue()->trim(),
                                           document()->baseURL()->urlString());
        if (!url->hostname()->isEmpty()) {
            return url->hash();
        }
    }
    return String::emptyString;
}

void HTMLHyperlinkContainer::setHash(String* hash)
{
    Optional<String*> hrefAttr =
        getAttribute(starfish()->staticStrings()->m_href);
    if (!hrefAttr.hasValue()) {
        return;
    }
    ResourceURL* resourceURL = new ResourceURL(
        hrefAttr.getValue()->trim(), document()->baseURL()->baseURI());
    resourceURL = resourceURL->setHash(hash);
    setAttribute(starfish()->staticStrings()->m_href, resourceURL->href());
}

bool HTMLHyperlinkContainer::hasRelKeyword(const char* keyword)
{
    GCVector<StringView> keywords;
    StringUtils::tokenize(
        getAttributeOrEmpty(starfish()->staticStrings()->m_rel), " \t\n\f\r", 5,
        keywords);
    for (const auto& each : keywords) {
        if (each.equalsIgnoreCase(keyword, strlen(keyword))) {
            return true;
        }
    }
    return false;
}

// https://html.spec.whatwg.org/multipage/links.html#following-hyperlinks-2
bool HTMLHyperlinkContainer::followIntoTarget(ResourceURL* url,
                                              ReferrerURL* referrerURL)
{
    String* target = document()->targetFor(
        getAttributeOrEmpty(starfish()->staticStrings()->m_target));
    if (target->isEmpty() || target->equalsIgnoreCase("_self") ||
        !url->isValid()) {
        return false;
    }

    // https://html.spec.whatwg.org/multipage/links.html#get-an-element's-noopener
    bool noopener =
        hasRelKeyword("noopener") || hasRelKeyword("noreferrer") ||
        (!hasRelKeyword("opener") && target->equalsIgnoreCase("_blank"));
    return window()->navigateTarget(target, noopener, url, referrerURL) ==
           Window::TargetNavigation::Handled;
}

void HTMLHyperlinkContainer::followHyperlink(String* href)
{
    // https://html.spec.whatwg.org/multipage/links.html#cannot-navigate
    if (!document()->isFullyActive() ||
        (!isHTMLAnchorElement() && !isConnected())) {
        return;
    }
    GET_EFFECTIVE_REFERRERPOLICY();
    // https://html.spec.whatwg.org/multipage/links.html#link-type-noreferrer
    ReferrerURL* rUrl =
        hasRelKeyword("noreferrer")
            ? new ReferrerURL(String::emptyString)
            : new ReferrerURL(document()->documentURI(), policy);
    String* hrefStr = href->trim();
    const auto source = Location::NavigationSource::AnchorClick;
    if (hrefStr->length()) {
        if (hrefStr->startsWith("#")) {
            window()->location()->setHash(hrefStr);
        } else if (hrefStr->startsWith("javascript:", false)) {
            String* ret2 = toBrowserString(
                window()->scriptBindingInstance(),
                evaluateString(window()->scriptBindingInstance(),
                               hrefStr->substring(11, hrefStr->length() - 11)));
            if (!ret2->equalsIgnoreCase("undefined")) {
                try {
                    GCVector<String*> value0;
                    value0.push_back(ret2);
                    document()->write(document(), value0);
                } catch (DOMException* e) {
                    // TODO: should throw the exception into onError
                    // event handler
                    STARFISH_RELEASE_ASSERT_SHOULD_NOT_BE_HERE();
                }
            }
        } else if (!followIntoTarget(
                       new ResourceURL(hrefStr,
                                       document()->baseURL()->urlString()),
                       rUrl)) {
            window()->location()->setLocation(hrefStr, rUrl, source);
        }
    } else {
        window()->location()->setLocation(
            document()->documentURI()->urlString(), rUrl, source);
    }
}
} // namespace Starfish
