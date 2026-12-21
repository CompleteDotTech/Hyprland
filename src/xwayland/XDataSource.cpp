#ifndef NO_XWAYLAND

#include "XWayland.hpp"
#include "../Compositor.hpp"
#include "../defines.hpp"
#include "XDataSource.hpp"

#include <fcntl.h>
using namespace Hyprutils::OS;
using namespace XWayland;

CXDataSource::CXDataSource(SXSelection& sel_) : m_selection(sel_) {
    xcb_get_property_cookie_t cookie = xcb_get_property(XWayland::xwayland()->m_wm->getConnection(),
                                                        1, // delete
                                                        m_selection.window, HYPRATOMS["_WL_SELECTION"], XCB_GET_PROPERTY_TYPE_ANY, 0, 4096);

    xcb_get_property_reply_t* reply = xcb_get_property_reply(XWayland::xwayland()->m_wm->getConnection(), cookie, nullptr);
    if (!reply)
        return;

    if (reply->type != XCB_ATOM_ATOM) {
        free(reply); // NOLINT(cppcoreguidelines-no-malloc)
        return;
    }

    auto value = sc<xcb_atom_t*>(xcb_get_property_value(reply));
    for (uint32_t i = 0; i < reply->value_len; i++) {
        if (value[i] == HYPRATOMS["UTF8_STRING"])
            m_mimeTypes.emplace_back("text/plain;charset=utf-8");
        else if (value[i] == HYPRATOMS["TEXT"])
            m_mimeTypes.emplace_back("text/plain");
        else if (value[i] != HYPRATOMS["TARGETS"] && value[i] != HYPRATOMS["TIMESTAMP"]) {

            auto type = XWayland::xwayland()->m_wm->mimeFromAtom(value[i]);

            if (type == "INVALID")
                continue;

            m_mimeTypes.push_back(type);
        } else
            continue;

        m_mimeAtoms.push_back(value[i]);
    }

    free(reply); // NOLINT(cppcoreguidelines-no-malloc)
}

std::vector<std::string> CXDataSource::mimes() {
    return m_mimeTypes;
}

void CXDataSource::send(const std::string& mime, CFileDescriptor fd) {
    xcb_atom_t mimeAtom = 0;

    if (mime == "text/plain")
        mimeAtom = HYPRATOMS["TEXT"];
    else if (mime == "text/plain;charset=utf-8")
        mimeAtom = HYPRATOMS["UTF8_STRING"];
    else {
        for (size_t i = 0; i < m_mimeTypes.size(); ++i) {
            if (m_mimeTypes[i] == mime) {
                mimeAtom = m_mimeAtoms[i];
                break;
            }
        }
    }

    if (!mimeAtom) {
        LOG(Log::ERR, "[XDataSource] mime atom not found");
        return;
    }

    LOG(Log::DEBUG, "[XDataSource] send with mime {} to fd {}", mime, fd.get());

    const int FLAGS = fcntl(fd.get(), F_GETFL);
    if (FLAGS < 0 || fcntl(fd.get(), F_SETFL, FLAGS | O_NONBLOCK) < 0 || fcntl(fd.get(), F_SETFD, FD_CLOEXEC) < 0)
        return;

    auto transfer            = makeUnique<SXTransfer>(m_selection);
    transfer->wlFD           = std::move(fd);
    transfer->ownerWindow    = m_selection.owner;
    transfer->incomingWindow = xcb_generate_id(XWayland::xwayland()->m_wm->getConnection());
    const uint32_t MASK      = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(XWayland::xwayland()->m_wm->getConnection(), XCB_COPY_FROM_PARENT, transfer->incomingWindow, XWayland::xwayland()->m_wm->m_screen->root, 0, 0, 10, 10, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, XWayland::xwayland()->m_wm->m_screen->root_visual, XCB_CW_EVENT_MASK, &MASK);

    if (!transfer->watch(Core::compositor()->m_wlEventLoop))
        return;

    xcb_atom_t selection_atom = HYPRATOMS["CLIPBOARD"];
    if (&m_selection == &XWayland::xwayland()->m_wm->m_primarySelection)
        selection_atom = HYPRATOMS["PRIMARY"];
    else if (&m_selection == &XWayland::xwayland()->m_wm->m_dndSelection)
        selection_atom = HYPRATOMS["XdndSelection"];

    xcb_convert_selection(XWayland::xwayland()->m_wm->getConnection(), transfer->incomingWindow, selection_atom, mimeAtom, HYPRATOMS["_WL_SELECTION"], XCB_TIME_CURRENT_TIME);

    xcb_flush(XWayland::xwayland()->m_wm->getConnection());

    m_selection.transfers.emplace_back(std::move(transfer));
}

void CXDataSource::accepted(const std::string& mime) {
    LOG(Log::DEBUG, "[XDataSource] accepted is a stub");
}

void CXDataSource::cancelled() {
    // An offer can outlive its XWM. Only cancel requests for this live source.
    if (!XWayland::xwayland() || !XWayland::xwayland()->m_wm)
        return;

    auto& wm = *XWayland::xwayland()->m_wm;
    for (auto* sel : {&wm.m_clipboard, &wm.m_primarySelection, &wm.m_dndSelection}) {
        if (sel->dataSource.get() == this)
            sel->cancelPendingIncoming();
    }
}

void CXDataSource::error(uint32_t code, const std::string& msg) {
    LOG(Log::DEBUG, "[XDataSource] error is a stub: err {}: {}", code, msg);
}

eDataSourceType CXDataSource::type() {
    return DATA_SOURCE_TYPE_X11;
}

#endif
