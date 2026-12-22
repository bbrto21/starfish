/*
 * Copyright (c) 2016-present Samsung Electronics Co., Ltd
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

#ifndef __StarfishLocation__
#define __StarfishLocation__

#include "binding/ScriptWrappable.h"
#include "binding/DocumentHoldable.h"

namespace Starfish {

class Starfish;
class DocumentURL;

class Location : public ScriptWrappable, public DocumentHoldable {
    friend class HTMLFormElement;

public:
    Location(Document* document);

    DECLARE_SCRIPT_BINDING_REQUIRED_FUNCTIONS(Location)

    ResourceURL* url();
    String* href();
    String* origin();
    String* host();
    String* hostname();
    String* port();
    String* protocol();
    String* pathname();
    String* search();
    String* hash();

    enum class NavigationSource { Other, AnchorClick };

    // The URL is resolved against the document whose script was entered, and
    // the document of the function that calls is the referrer. They differ
    // when a script calls a function of another window.
    void setHref(Document* entry, Document* incumbent, String* url);
    void assign(Document* entry, Document* incumbent, String* url);
    void replace(Document* entry, Document* incumbent, String* url);

    void assign(String* url, ReferrerURL* referrerURL,
                NavigationSource source = NavigationSource::Other);
    void reload(bool force = true);

    void setHost(String* newHost);
    void setHostname(String* newHostname);
    void setPort(String* newPort);
    void setProtocol(String* newProtocol);
    void setPathname(String* newPath, bool needRemovingDots = true);
    void setSearch(String* search,
                   NavigationSource source = NavigationSource::Other);
    void setHash(String* search);

    void dispose()
    {
    }

    void setLocation(String* newURL, ReferrerURL* referrerURL,
                     NavigationSource source = NavigationSource::Other);

    // The object other origins get in place of scriptObject(), created on first
    // use by CrossOriginObject. All of them share it, as the Location has one
    // identity for every realm that cannot access it.
    Optional<ScriptObject> crossOriginProxy;

    // Navigates this document's navigable for an initiator that already
    // checked that it may request url.
    void navigate(ResourceURL* url, ReferrerURL* referrerURL, bool force,
                  NavigationSource source = NavigationSource::Other);

private:
    ResourceURL* resolve(Document* entry, Document* incumbent, String* url);
    void assign(ResourceURL* url, bool force = false,
                NavigationSource source = NavigationSource::Other);
    void assign(ResourceURL* url, ReferrerURL* referrerURL, bool force = false,
                NavigationSource source = NavigationSource::Other);

    // HTML "navigate" algorithm: a URL with a non-empty fragment that is
    // otherwise identical to the current document URL is a same-document
    // fragment navigation -- scroll + hashchange, never a reload. Returns
    // true (and performs the fragment navigation) when `url` qualifies;
    // otherwise leaves the document untouched and returns false so the
    // caller falls through to a normal navigation.
    bool tryFragmentNavigate(ResourceURL* url);
    // Whether the navigation has to wait: the first load of a window a
    // script opened belongs to the container that adopts it.
    bool holdNavigation(ResourceURL* url, ReferrerURL* referrerURL);
};
} // namespace Starfish

#endif
