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

#ifndef __StarfishBeforeUnloadEvent__
#define __StarfishBeforeUnloadEvent__

#include "core/dom/Event.h"

namespace Starfish {

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#the-beforeunloadevent-interface
class BeforeUnloadEvent : public Event {
public:
    BeforeUnloadEvent(ExecutionContext* executionContext)
        : Event(executionContext)
    {
    }
    BeforeUnloadEvent(ExecutionContext* executionContext, String* type)
        : Event(executionContext, type, EventInit(false, true))
    {
    }

    virtual void init(ScriptBindingInstance* instance,
                      void* domObjectPointer) override;
    DECLARE_BINDING_TYPE(BeforeUnloadEvent);

    // A string, unlike the legacy boolean of the same name in Event.
    String* returnValue() const
    {
        return m_returnValue;
    }
    void setReturnValue(String* value)
    {
        m_returnValue = value;
    }

private:
    String* m_returnValue = String::emptyString;
};

} // namespace Starfish

#endif
