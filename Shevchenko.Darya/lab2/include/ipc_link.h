#pragma once
#include <memory>
#include <string>

class ProcessSync;

enum class WriteStatus { Ok, Busy, Closed, Error };
enum class ReadStatus  { Line, Nothing, Closed, Error };

class IpcLink {
public:
    virtual ~IpcLink() = default;

    virtual bool connect(ProcessSync& sync, char role, int timeoutMs) = 0;
    virtual void close() = 0;

    virtual WriteStatus writeLine(const std::string& line) = 0;
    virtual ReadStatus  readLine(std::string& out) = 0;

    virtual int pollFd() const = 0;
    virtual std::string lastError() const = 0;
};

std::unique_ptr<IpcLink> makeLink();
