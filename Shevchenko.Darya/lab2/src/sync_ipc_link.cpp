#include "sync_ipc_link.h"

bool SyncIpcLink::connect(ProcessSync& sync, char role, int timeoutMs) {
    m_sync = &sync;
    m_role = role;
    if (!m_sync->ok()) {
        setError("sync is not initialized");
        return false;
    }

    if (role == 'H') {
        if (!doCreateHost(timeoutMs)) return false;
        m_sync->postResourceReady();

        if (!m_sync->waitClientReady(timeoutMs)) {
            setError("client_ready semaphore timeout");
            return false;
        }
        if (!doFinishHost(timeoutMs)) return false;
        return true;
    }

    if (!m_sync->waitResourceReady(timeoutMs)) {
        setError("resource_ready semaphore timeout");
        return false;
    }
    if (!doOpenClient(timeoutMs)) return false;
    m_sync->postClientReady();
    return true;
}

WriteStatus SyncIpcLink::writeLine(const std::string& line) {
    if (!m_sync) return WriteStatus::Error;

    if (!m_sync->acquireSlot(m_role, kSyncTimeoutMs)) {
        setError("send slot semaphore timeout");
        return WriteStatus::Busy;
    }

    WriteStatus st = doWrite(line);
    if (st != WriteStatus::Ok) {
        m_sync->releaseSlot(m_role);
        return st;
    }
    return WriteStatus::Ok;
}

ReadStatus SyncIpcLink::readLine(std::string& out) {
    ReadStatus st = doRead(out);
    if (st == ReadStatus::Line && m_sync) {
        const char peer = (m_role == 'H') ? 'C' : 'H';
        m_sync->releaseSlot(peer);
    }
    return st;
}
