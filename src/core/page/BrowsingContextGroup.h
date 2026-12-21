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

#ifndef __StarfishBrowsingContextGroup__
#define __StarfishBrowsingContextGroup__

namespace Starfish {

class ScriptEngineInstance;
class WebView;

// The views whose scripts can reach each other: a view and the windows it
// opened without noopener. They run on one script engine, which the group
// keeps until its last view leaves.
// https://html.spec.whatwg.org/multipage/document-sequences.html#browsing-context-group
class BrowsingContextGroup : public gc {
public:
    explicit BrowsingContextGroup(ScriptEngineInstance* engine)
        : m_engine(engine)
    {
    }

    ScriptEngineInstance* engine()
    {
        return m_engine;
    }

    GCVector<WebView*>& views()
    {
        return m_views;
    }

private:
    ScriptEngineInstance* m_engine;
    GCVector<WebView*> m_views;
};

} // namespace Starfish

#endif
