#pragma once
#include "ipc_link.h"
#include "process_sync.h"

class SyncIpcLink : public IpcLink {
public:
    ~SyncIpcLink() override = default;

    bool connect(ProcessSync& sync, char role, int timeoutMs) override;
    WriteStatus writeLine(const std::string& line) override;
    ReadStatus readLine(std::string& out) override;

    std::string lastError() const override { return m_error; }

protected:
    virtual bool doCreateHost(int timeoutMs) = 0;
    virtual bool doOpenClient(int timeoutMs) = 0;
    virtual bool doFinishHost(int timeoutMs) { (void)timeoutMs; return true; }
    virtual WriteStatus doWrite(const std::string& line) = 0;
    virtual ReadStatus doRead(std::string& out) = 0;

    void setError(const std::string& e) { m_error = e; }
    char roleChar() const { return m_role; }

private:
    ProcessSync* m_sync = nullptr;
    char m_role = 0;
    std::string m_error;
};
